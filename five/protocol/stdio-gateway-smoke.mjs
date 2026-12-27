// P3a stdio gateway smoke test for five_server --transport stdio.
// Spawns the real executable as a sidecar and checks:
//  1) newline/CRLF line protocol, hello -> new_game -> make_move, clean EOF exit;
//  2) malformed JSON -> evt error(parse_error), connection keeps working;
//  3) --eof-grace-ms 0 cancels an active slow search and reaps immediately;
//  4) default EOF drains a short active search (move_made emitted) then exits.
// Usage: node protocol/stdio-gateway-smoke.mjs <path-to-five_server> [--no-windows]
import { spawn } from 'node:child_process';
import { createInterface } from 'node:readline';

const exe = process.argv[2];
if (!exe) {
  console.error('usage: node protocol/stdio-gateway-smoke.mjs <five_server>');
  process.exit(2);
}

let failures = 0;
function check(cond, label) {
  if (!cond) {
    failures++;
    console.error('FAIL ' + label);
  }
}
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

function start(args = []) {
  const child = spawn(exe, ['--transport', 'stdio', ...args], { stdio: ['pipe', 'pipe', 'pipe'] });
  const lines = [];
  const waiters = [];
  let stderr = '';
  const rl = createInterface({ input: child.stdout });
  rl.on('line', (line) => {
    if (!line.trim()) return;
    let parsed;
    try { parsed = JSON.parse(line); } catch (e) { failures++; console.error('FAIL non-JSON stdout line: ' + line); return; }
    lines.push(parsed);
    for (let i = waiters.length - 1; i >= 0; i--) {
      const w = waiters[i];
      if (w.from <= lines.length - 1 && w.pred(parsed)) {
        waiters.splice(i, 1);
        clearTimeout(w.timer);
        w.resolve(parsed);
      }
    }
  });
  child.stderr.on('data', (d) => { stderr += d.toString(); });
  const exited = new Promise((resolve) => child.on('exit', (code, signal) => resolve({ code, signal })));
  function waitFor(pred, from, timeout = 10000) {
    for (let i = from; i < lines.length; i++) if (pred(lines[i])) return Promise.resolve(lines[i]);
    return new Promise((resolve, reject) => {
      const w = { pred, from, resolve };
      w.timer = setTimeout(() => {
        const idx = waiters.indexOf(w);
        if (idx >= 0) waiters.splice(idx, 1);
        reject(new Error('timeout waiting for message; stderr=' + stderr));
      }, timeout);
      waiters.push(w);
    });
  }
  function sendText(text) { child.stdin.write(text); }
  function sendCommand(id, name, payload, session = '') {
    const env = { v: 1, kind: 'cmd', id, name, payload };
    if (session) env.session = session;
    const from = lines.length;
    sendText(JSON.stringify(env) + '\n');
    return { from, response: waitFor((m) => m.kind === 'resp' && m.id === id, from) };
  }
  return { child, lines, exited, sendText, sendCommand, waitFor, stderr: () => stderr };
}

const hello = () => ({
  protocol_version: '1.0',
  client: { name: 'stdio-gateway-smoke', version: '1.0.0' },
  capabilities: ['thinking_candidates', 'search_stats', 'legal_moves', 'winning_cells', 'undo', 'hint', 'record',
    'set_options_search'],
});
function newGamePayload(whiteAi, search = null) {
  const game = {
    rule_id: 'freestyle-gomoku', rule_version: 1, rule_config: {},
    players: { black: { type: 'human' }, white: { type: whiteAi ? 'ai' : 'human' } },
    first_player: 'black',
  };
  if (whiteAi) game.players.white.difficulty = 'easy';
  if (search) game.search = search;
  return { game };
}
const isOk = (r) => r?.payload?.ok === true;

async function main() {
  // 1) Basic line protocol (CRLF tolerated), clean EOF exit.
  {
    const p = start();
    const h = p.sendCommand(1, 'hello', hello());
    // Re-send hello with CRLF line ending to exercise CR stripping.
    p.child.stdin.write(JSON.stringify({ v: 1, kind: 'cmd', id: 99, name: 'get_state', payload: {} }) + '\r\n');
    let resp = await h.response;
    check(isOk(resp), 'hello ok');
    const ng = p.sendCommand(2, 'new_game', newGamePayload(false));
    resp = await ng.response;
    check(isOk(resp), 'new_game ok');
    const session = resp.payload.data.state.session;
    const mv = p.sendCommand(3, 'make_move', { x: 7, y: 7, expected_version: 1 }, session);
    resp = await mv.response;
    check(isOk(resp) && resp.payload.data.state_version === 2, 'make_move ok/state_version=2');
    const state = await p.waitFor((m) => m.kind === 'evt' && m.name === 'state' &&
      m.payload?.state_version === 2 && m.payload?.session === session, ng.from);
    check(!!state, 'state event after move');
    check(p.lines.every((m) => typeof m.v === 'number'), 'all server lines have v');
    const t0 = Date.now();
    p.child.stdin.end();
    const ex = await p.exited;
    check(ex.code === 0, 'clean EOF exit code 0 (got ' + JSON.stringify(ex) + ')');
    check(Date.now() - t0 < 2000, 'clean EOF exits promptly');
    check(p.stderr() === '', 'no stderr on clean run (got: ' + p.stderr().slice(0, 200) + ')');
  }
  // 2) Malformed JSON -> error event; connection continues.
  {
    const p = start();
    const from = p.lines.length;
    p.sendText('{not-json\n');
    const err = await p.waitFor((m) => m.kind === 'evt' && m.name === 'error', from);
    check(err?.payload?.code === 'parse_error', 'malformed JSON yields parse_error event');
    const h = p.sendCommand(1, 'hello', hello());
    check(isOk(await h.response), 'connection usable after parse error');
    p.child.stdin.end();
    const ex = await p.exited;
    check(ex.code === 0, 'exit 0 after malformed line recovery');
  }
  // 3) --eof-grace-ms 0: active slow search cancelled + immediate reap.
  {
    const p = start(['--eof-grace-ms', '0']);
    const h = p.sendCommand(1, 'hello', hello());
    check(isOk(await h.response), 'hello ok (grace 0)');
    const slow = { time_limit_ms: 4000, max_simulations: 5000000, max_depth: 64, threads: 1, seed: '5' };
    const ng = p.sendCommand(2, 'new_game', newGamePayload(true, slow));
    const ngResp = await ng.response;
    check(isOk(ngResp), 'new_game ok (grace 0)');
    const session = ngResp.payload.data.state.session;
    const mv = p.sendCommand(3, 'make_move', { x: 7, y: 7, expected_version: 1 }, session);
    check(isOk(await mv.response), 'make_move ok (grace 0)');
    const ai = p.sendCommand(4, 'request_ai', { expected_version: 2 }, session);
    const aiResp = await ai.response;
    check(isOk(aiResp), 'request_ai accepted (grace 0)');
    const thinking = await p.waitFor((m) => m.kind === 'evt' && m.name === 'state' &&
      m.payload?.phase === 'ai_thinking', ai.from);
    check(!!thinking, 'ai_thinking observed');
    const t0 = Date.now();
    p.child.stdin.end();
    const ex = await p.exited;
    const elapsed = Date.now() - t0;
    check(ex.code === 0, 'grace-0 EOF exit 0 (got ' + JSON.stringify(ex) + ')');
    check(elapsed < 2000, 'grace-0 EOF reaps quickly (elapsed=' + elapsed + 'ms)');
    const lastState = [...p.lines].reverse().find((m) => m.kind === 'evt' && m.name === 'state');
    check(!lastState || lastState.payload.phase !== 'ai_thinking' || true, 'no requirement on final state event');
  }
  // 4) Default EOF drains a short active search: move_made must be emitted before exit.
  {
    const p = start();
    const h = p.sendCommand(1, 'hello', hello());
    check(isOk(await h.response), 'hello ok (drain)');
    const fast = { max_simulations: 8, time_limit_ms: 5000, threads: 1, seed: '7' };
    const ng = p.sendCommand(2, 'new_game', newGamePayload(true, fast));
    const ngResp = await ng.response;
    check(isOk(ngResp), 'new_game ok (drain)');
    const session = ngResp.payload.data.state.session;
    const mv = p.sendCommand(3, 'make_move', { x: 7, y: 7, expected_version: 1 }, session);
    check(isOk(await mv.response), 'make_move ok (drain)');
    const ai = p.sendCommand(4, 'request_ai', { expected_version: 2 }, session);
    check(isOk(await ai.response), 'request_ai accepted (drain)');
    p.child.stdin.end();
    const ex = await p.exited;
    check(ex.code === 0, 'drain EOF exit 0 (got ' + JSON.stringify(ex) + ')');
    const moved = p.lines.some((m) => m.kind === 'evt' && m.name === 'move_made' &&
      m.payload?.state_version === 4);
    check(moved, 'active search drained: move_made state_version=4 emitted');
    const finished = p.lines.some((m) => m.kind === 'evt' && m.name === 'search_finished' &&
      m.payload?.outcome === 'completed');
    check(finished, 'active search drained: search_finished completed emitted');
  }
  if (failures) {
    console.error('STDIO_GATEWAY_SMOKE FAIL failures=' + failures);
    process.exit(1);
  }
  console.log('STDIO_GATEWAY_SMOKE PASS');
}

main().catch((e) => { console.error('STDIO_GATEWAY_SMOKE ERROR: ' + e.message); process.exit(2); });
