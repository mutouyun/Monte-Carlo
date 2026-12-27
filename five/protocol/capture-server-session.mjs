// Capture a deterministic live five_server protocol v1 session (stdio NDJSON)
// into fixtures/v1/server-session.ndjson. The captured lines are validated by
// validate-ndjson.mjs and by the canonical schema fixtures test.
// Usage (from five/): node protocol/capture-server-session.mjs [path-to-five_server.exe]
import { spawn } from 'node:child_process';
import { createInterface } from 'node:readline';
import { fileURLToPath } from 'node:url';
import { dirname, join, resolve } from 'node:path';
import { writeFileSync } from 'node:fs';

const here = dirname(fileURLToPath(import.meta.url));
const fiveRoot = resolve(here, '..');
const exe = process.argv[2] ?? join(fiveRoot, 'out', 'p2', 'bin', 'five_server.exe');
const outPath = join(here, 'fixtures', 'v1', 'server-session.ndjson');

const child = spawn(exe, ['--transport', 'stdio'], { stdio: ['pipe', 'pipe', 'pipe'] });
const lines = [];
const waiters = [];
let stderr = '';
child.stderr.on('data', (d) => { stderr += d.toString(); });
const rl = createInterface({ input: child.stdout });
rl.on('line', (line) => {
  if (!line.trim()) return;
  const parsed = JSON.parse(line);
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

function waitFor(pred, from = 0, timeout = 20000) {
  for (let i = Math.max(0, from); i < lines.length; i++) {
    if (pred(lines[i])) return Promise.resolve(lines[i]);
  }
  return new Promise((resolvePromise, reject) => {
    const w = { pred, from, resolve: resolvePromise };
    w.timer = setTimeout(() => {
      const idx = waiters.indexOf(w);
      if (idx >= 0) waiters.splice(idx, 1);
      reject(new Error('timeout waiting for protocol message; stderr=' + stderr));
    }, timeout);
    waiters.push(w);
  });
}

let nextId = 1;
function send(name, payload, { session, id } = {}) {
  const useId = id ?? nextId++;
  const envelope = { v: 1, kind: 'cmd', id: useId, name, payload };
  if (session) envelope.session = session;
  const from = lines.length;
  child.stdin.write(JSON.stringify(envelope) + '\n');
  return { id: useId, from, response: waitFor((m) => m.kind === 'resp' && m.id === useId, from) };
}
function event(name, from) {
  return waitFor((m) => m.kind === 'evt' && m.name === name, from);
}
const isOk = (resp) => resp?.payload?.ok === true;
async function command(name, payload, opts) {
  const { id, from, response } = send(name, payload, opts);
  const resp = await response;
  if (!isOk(resp)) throw new Error(`${name} failed: ${JSON.stringify(resp.payload?.error)}`);
  return { resp, id, from };
}

async function main() {
  await command('hello', {
    protocol_version: '1.0',
    client: { name: 'capture-server-session', version: '1.0.0' },
    capabilities: ['thinking_candidates', 'search_stats', 'legal_moves', 'winning_cells', 'undo', 'hint', 'record',
      'set_options_search', 'future_capability'],
  });
  const gameSearch = { max_simulations: 12, time_limit_ms: 5000, threads: 1, seed: '7' };
  const ng = await command('new_game', {
    game: {
      rule_id: 'freestyle-gomoku', rule_version: 1, rule_config: {},
      players: { black: { type: 'human' }, white: { type: 'ai', difficulty: 'easy' } },
      first_player: 'black', search: gameSearch,
    },
  });
  const session = ng.resp.payload.data.state.session;
  await command('make_move', { x: 7, y: 7, expected_version: 1 }, { session });
  // Fast AI move (12 simulations, fixed seed): completed.
  {
    const from = lines.length;
    const { resp } = await command('request_ai', { expected_version: 2 }, { session });
    await waitFor((m) => m.kind === 'evt' && m.name === 'search_finished' &&
      m.payload.request_id === resp.payload.data.request_id, from);
    await event('move_made', from);
    await event('state', from);
  }
  // Hint on human turn: no state change.
  {
    const from = lines.length;
    const { resp } = await command('request_hint',
      { search: { max_simulations: 15, time_limit_ms: 5000, threads: 1, seed: '9' } }, { session });
    await waitFor((m) => m.kind === 'evt' && m.name === 'search_finished' &&
      m.payload.request_id === resp.payload.data.request_id && m.payload.purpose === 'hint', from);
  }
  await command('make_move', { x: 8, y: 8, expected_version: 4 }, { session });
  // Slow AI search then explicit cancel: no move applied, state returns to ai_turn.
  {
    const { resp, from } = await command('request_ai',
      { expected_version: 5, search: { time_limit_ms: 4000, max_simulations: 5000000, max_depth: 64, threads: 1,
        seed: '55' } }, { session });
    const requestId = resp.payload.data.request_id;
    await waitFor((m) => m.kind === 'evt' && m.name === 'state' && m.payload.phase === 'ai_thinking', from);
    const cancel = await command('cancel', { request_id: requestId }, { session });
    if (cancel.resp.payload.data.cancelled !== true) throw new Error('cancel was not accepted');
  }
  // Another AI move, then record with per-move trace and identity fields.
  {
    const from = lines.length;
    const { resp } = await command('request_ai',
      { expected_version: 7, search: { max_simulations: 10, time_limit_ms: 5000, threads: 1, seed: '11' } },
      { session });
    await waitFor((m) => m.kind === 'evt' && m.name === 'search_finished' &&
      m.payload.request_id === resp.payload.data.request_id, from);
    await event('move_made', from);
    await event('state', from);
  }
  await command('get_record', {}, { session });
  // Default undo: human move + AI reply = 2 plies, response carries full state.
  await command('undo', { expected_version: 9 }, { session });
  // Default undo again: previous human move + AI reply.
  await command('undo', { expected_version: 10 }, { session });
  await command('set_options', { search: { max_simulations: 20, time_limit_ms: 5000, threads: 1, seed: '3' } },
    { session });
  await command('get_state', {}, { session });
  await command('get_legal_moves', {}, { session });
  await command('get_record', {}, { session });
  // Unknown command name: generic error response (G2 schema variant).
  {
    const from = lines.length;
    const unknown = send('fly', {});
    const resp = await unknown.response;
    if (resp.payload.ok !== false || resp.payload.error.code !== 'unsupported') {
      throw new Error('expected unsupported error for unknown command');
    }
    void from;
  }
  child.stdin.end();
  const code = await new Promise((resolveExit) => child.on('exit', resolveExit));
  if (code !== 0) throw new Error('five_server exited with ' + code + '; stderr=' + stderr);
  if (stderr) process.stderr.write(stderr);
  writeFileSync(outPath, lines.map((m) => JSON.stringify(m)).join('\n') + '\n');
  console.log(`captured ${lines.length} protocol lines -> ${outPath}`);
}

main().catch((e) => {
  try { child.kill(); } catch {}
  console.error('CAPTURE FAILED:', e.message);
  process.exit(1);
});
