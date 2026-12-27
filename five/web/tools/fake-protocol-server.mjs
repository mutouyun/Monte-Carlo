#!/usr/bin/env node
// Deterministic protocol-v1 fake sidecar for browser fault/edge-state E2E only.
// Speaks NDJSON on stdin/stdout like five_server --transport stdio. It is never
// used by npm run local and contains no game rules; payloads are derived from
// the canonical schema-valid fixtures under five/protocol/fixtures/v1.
//
// Scenes:
//   faults : version_conflict on the first make_move -> get_state reconciliation ->
//            AI outcome=error -> manual retry -> completed AI move.
//   draw   : new_game starts from the canonical full-board draw state (5x5 fixture).
//
// No stdout logging (stdout is the protocol channel). No secrets/tokens involved.

import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const HERE = path.dirname(fileURLToPath(import.meta.url));
const FIXTURE_FILE = path.resolve(HERE, '..', '..', 'protocol', 'fixtures', 'v1', 'valid-cases.json');

function parseScene(argv) {
  for (let i = 0; i < argv.length; i += 1) {
    if (argv[i] === '--scene' && argv[i + 1]) return argv[i + 1];
    if (argv[i].startsWith('--scene=')) return argv[i].slice('--scene='.length);
  }
  return 'faults';
}

const scene = parseScene(process.argv.slice(2));
if (scene !== 'faults' && scene !== 'draw' && scene !== 'perf') {
  process.stderr.write(`fake-protocol-server: unknown scene ${scene}\n`);
  process.exit(2);
}

const cases = JSON.parse(fs.readFileSync(FIXTURE_FILE, 'utf8'));
const fixture = new Map(cases.map((c) => [c.name, c.message]));
const clone = (value) => JSON.parse(JSON.stringify(value));
const helloData = clone(fixture.get('resp_hello').payload.data);
helloData.server = { name: 'five_fake', version: '0.4.0-test' };

const baseState = clone(fixture.get('resp_new_game').payload.data.state);

let session = 'sf0';
let gameCount = 0;
let current = null;
let conflictServed = false;
let conflictReconciled = false;
let errorSent = false;
let errorReconciled = false;
let aiRequestCount = 0;
let lastAiRequestId = 0;
let perfMoves = [];
let perfHuman = null;

function send(message) {
  process.stdout.write(JSON.stringify(message) + '\n');
}

function stateFor({ version, phase, moves = [], activeRequestId = null }) {
  const st = clone(baseState);
  const size = st.geometry.size;
  const cells = Array.from({ length: size * size }, () => null);
  st.session = session;
  st.state_version = version;
  st.phase = phase;
  st.active_request_id = activeRequestId;
  st.result = null;
  st.cells = cells;
  st.move_history = [];
  for (let i = 0; i < moves.length; i += 1) {
    const m = moves[i];
    cells[m.y * size + m.x] = m.color;
    const record = { ply: i + 1, color: m.color, x: m.x, y: m.y, source: m.source };
    if (typeof m.request_id === 'number') record.request_id = m.request_id;
    st.move_history.push(record);
  }
  const last = moves[moves.length - 1];
  st.last_move = last ? { x: last.x, y: last.y } : null;
  st.move_count = moves.length;
  st.side_to_move = moves.length % 2 === 0 ? 'black' : 'white';
  const occupied = new Set(moves.map((m) => `${m.x},${m.y}`));
  const legal = [];
  for (let y = 0; y < size; y += 1) {
    for (let x = 0; x < size; x += 1) {
      if (!occupied.has(`${x},${y}`)) legal.push({ x, y });
    }
  }
  st.legal_moves = legal;
  return st;
}

function respond(id, name, payload, withSession = true) {
  const envelope = { v: 1, kind: 'resp', id, name, payload };
  if (withSession) envelope.session = session;
  send(envelope);
}

function event(name, payload) {
  send({ v: 1, kind: 'evt', name, payload, session });
}

function sendState(st) {
  current = st;
  event('state', st);
}

function searchFinished({ requestId, version, outcome, best, candidates, stopReason = undefined, error = undefined }) {
  const payload = clone(fixture.get('evt_search_finished_completed').payload);
  payload.request_id = requestId;
  payload.purpose = 'ai_move';
  payload.state_version = version;
  payload.outcome = outcome;
  payload.best = best;
  payload.candidates = candidates;
  if (stopReason === undefined) delete payload.stop_reason;
  else payload.stop_reason = stopReason;
  if (error === undefined) delete payload.error;
  else payload.error = error;
  if (outcome !== 'completed') {
    delete payload.root_value;
    delete payload.pv;
  }
  payload.stats = {
    ...payload.stats,
    elapsed_ms: 420,
    simulations: 1200,
    nodes: 140,
    depth: 6,
    nps: 2857,
    threads_effective: 2,
  };
  event('search_finished', payload);
}

function thinking(requestId, version, elapsedMs, simulations) {
  const payload = clone(fixture.get('evt_thinking_ai_move').payload);
  payload.request_id = requestId;
  payload.purpose = 'ai_move';
  payload.state_version = version;
  payload.elapsed_ms = elapsedMs;
  payload.stats = {
    ...payload.stats,
    elapsed_ms: elapsedMs,
    simulations,
    nodes: 140,
    depth: 6,
    nps: Math.round((simulations * 1000) / Math.max(1, elapsedMs)),
    threads_effective: 2,
  };
  payload.candidates = [
    { x: 8, y: 8, visits: Math.max(1, Math.round(simulations * 0.4)), q: 0.58, prior: 0.2, score: 0.65 },
    { x: 6, y: 6, visits: Math.max(1, Math.round(simulations * 0.2)), q: 0.52, prior: 0.15, score: 0.55 },
  ];
  event('thinking', payload);
}

function initialFaultsState() {
  return stateFor({ version: 1, phase: 'human_turn', moves: [] });
}

function afterConflictState() {
  return stateFor({
    version: 2,
    phase: 'ai_turn',
    moves: [{ color: 'black', x: 7, y: 7, source: 'human' }],
  });
}

function afterAiErrorState() {
  return stateFor({
    version: 4,
    phase: 'ai_turn',
    moves: [{ color: 'black', x: 7, y: 7, source: 'human' }],
  });
}

function afterAiCompletedState(requestId) {
  return stateFor({
    version: 6,
    phase: 'human_turn',
    moves: [
      { color: 'black', x: 7, y: 7, source: 'human' },
      { color: 'white', x: 8, y: 8, source: 'ai', request_id: requestId },
    ],
  });
}

function handleCommand(msg) {
  const { id, name, payload } = msg;
  if (name === 'hello') {
    respond(id, 'hello', { ok: true, data: helloData }, false);
    return;
  }
  if (name === 'new_game') {
    gameCount += 1;
    if (scene === 'draw') {
      session = 'sfd1';
      const draw = clone(fixture.get('evt_state_draw_full_board_small').payload);
      draw.session = session;
      current = draw;
      respond(id, 'new_game', { ok: true, data: { state: draw } });
      return;
    }
    if (scene === 'perf') {
      session = 'sfp1';
      perfMoves = [];
      for (let i = 0; i < 200; i += 1) {
        perfMoves.push({ color: i % 2 === 0 ? 'black' : 'white', x: i % 15, y: Math.floor(i / 15), source: i % 2 === 0 ? 'human' : 'ai' });
      }
      perfHuman = null;
      current = stateFor({ version: 1, phase: 'human_turn', moves: perfMoves });
      respond(id, 'new_game', { ok: true, data: { state: current } });
      return;
    }
    session = `sf${gameCount}`;
    conflictServed = false;
    conflictReconciled = false;
    errorSent = false;
    errorReconciled = false;
    aiRequestCount = 0;
    lastAiRequestId = 0;
    current = initialFaultsState();
    respond(id, 'new_game', { ok: true, data: { state: current } });
    return;
  }
  if (name === 'get_state') {
    if (scene === 'faults') {
      if (conflictServed && !conflictReconciled) {
        conflictReconciled = true;
        current = afterConflictState();
      } else if (errorSent && !errorReconciled) {
        errorReconciled = true;
        current = afterAiErrorState();
      }
    }
    respond(id, 'get_state', { ok: true, data: { state: current } });
    return;
  }
  if (name === 'make_move') {
    if (scene === 'faults' && !conflictServed) {
      conflictServed = true;
      const err = clone(fixture.get('resp_error_version_conflict').payload);
      err.error.details = { current_state_version: 2 };
      err.error.state_version = 2;
      respond(id, 'make_move', err);
      return;
    }
    if (scene === 'perf') {
      const x = payload && Number.isInteger(payload.x) ? payload.x : 5;
      const y = payload && Number.isInteger(payload.y) ? payload.y : 13;
      perfHuman = { x, y };
      perfMoves = [...perfMoves, { color: 'black', x, y, source: 'human' }];
      respond(id, 'make_move', { ok: true, data: { state_version: 2 } });
      sendState(stateFor({ version: 2, phase: 'ai_turn', moves: perfMoves }));
      return;
    }
    // Only the conflict scenario is scripted; acknowledge without changing the game.
    respond(id, 'make_move', { ok: true, data: { state_version: current ? current.state_version : 1 } });
    return;
  }
  if (name === 'get_record') {
    const rec = clone(fixture.get('resp_get_record').payload);
    rec.data.record.session = session;
    respond(id, 'get_record', rec);
    return;
  }
  if (name === 'request_ai' && scene === 'faults') {
    aiRequestCount += 1;
    const count = aiRequestCount;
    const rid = 100 + count;
    lastAiRequestId = rid;
    respond(id, 'request_ai', { ok: true, data: { request_id: rid } });
    if (count === 1) {
      const baseMoves = [{ color: 'black', x: 7, y: 7, source: 'human' }];
      setTimeout(() => {
        sendState(stateFor({ version: 3, phase: 'ai_thinking', moves: baseMoves, activeRequestId: rid }));
        setTimeout(() => thinking(rid, 3, 100, 300), 40);
        setTimeout(() => thinking(rid, 3, 220, 700), 90);
        setTimeout(() => {
          searchFinished({
            requestId: rid,
            version: 3,
            outcome: 'error',
            best: null,
            candidates: [],
            error: { code: 'engine_failed', message: 'evaluator failed: out of memory', retryable: true },
          });
          errorSent = true;
        }, 160);
      }, 20);
      return;
    }
    const baseMoves = [{ color: 'black', x: 7, y: 7, source: 'human' }];
    setTimeout(() => {
      sendState(stateFor({ version: 5, phase: 'ai_thinking', moves: baseMoves, activeRequestId: rid }));
      setTimeout(() => thinking(rid, 5, 80, 400), 40);
      setTimeout(() => {
        searchFinished({
          requestId: rid,
          version: 5,
          outcome: 'completed',
          stopReason: 'time_limit',
          best: { x: 8, y: 8 },
          candidates: [
            { x: 8, y: 8, visits: 400, q: 0.58, prior: 0.2, score: 0.65 },
            { x: 6, y: 6, visits: 180, q: 0.52, prior: 0.15, score: 0.55 },
          ],
        });
        setTimeout(() => sendState(afterAiCompletedState(rid)), 25);
      }, 100);
    }, 20);
    return;
  }
  if (name === 'request_ai' && scene === 'perf') {
    const rid = 301;
    respond(id, 'request_ai', { ok: true, data: { request_id: rid } });
    setTimeout(() => {
      sendState(stateFor({ version: 3, phase: 'ai_thinking', moves: perfMoves, activeRequestId: rid }));
      const occupied = new Set(perfMoves.map((m) => `${m.x},${m.y}`));
      let aiMove = { x: 0, y: 0 };
      outer: for (let y = 0; y < 15; y += 1) {
        for (let x = 0; x < 15; x += 1) {
          if (!occupied.has(`${x},${y}`) && !(perfHuman && perfHuman.x === x && perfHuman.y === y)) {
            aiMove = { x, y };
            break outer;
          }
        }
      }
      const total = 80;
      for (let k = 1; k <= total; k += 1) {
        setTimeout(() => {
          const payload2 = clone(fixture.get('evt_thinking_ai_move').payload);
          payload2.request_id = rid;
          payload2.purpose = 'ai_move';
          payload2.state_version = 3;
          payload2.elapsed_ms = k * 25;
          payload2.stats = {
            ...payload2.stats,
            elapsed_ms: k * 25,
            simulations: k * 100,
            nodes: 140 + k,
            depth: 6,
            nps: 8000,
            threads_effective: 4,
          };
          payload2.candidates = [
            { x: aiMove.x, y: aiMove.y, visits: k * 45, q: 0.58, prior: 0.2, score: 0.65 },
            { x: (aiMove.x + 1) % 15, y: aiMove.y, visits: k * 28, q: 0.52, prior: 0.15, score: 0.55 },
            { x: (aiMove.x + 2) % 15, y: aiMove.y, visits: k * 22, q: 0.50, prior: 0.12, score: 0.50 },
            { x: (aiMove.x + 3) % 15, y: aiMove.y, visits: k * 16, q: 0.48, prior: 0.10, score: 0.46 },
            { x: (aiMove.x + 4) % 15, y: aiMove.y, visits: k * 11, q: 0.45, prior: 0.08, score: 0.42 },
          ];
          event('thinking', payload2);
        }, k * 25);
      }
      setTimeout(() => {
        const done = clone(fixture.get('evt_search_finished_completed').payload);
        done.request_id = rid;
        done.purpose = 'ai_move';
        done.state_version = 3;
        done.outcome = 'completed';
        done.stop_reason = 'time_limit';
        done.best = aiMove;
        done.candidates = [
          { x: aiMove.x, y: aiMove.y, visits: total * 45, q: 0.58, prior: 0.2, score: 0.65 },
          { x: (aiMove.x + 1) % 15, y: aiMove.y, visits: total * 28, q: 0.52, prior: 0.15, score: 0.55 },
        ];
        done.stats = {
          ...done.stats,
          elapsed_ms: total * 25,
          simulations: total * 100,
          nodes: 140 + total,
          depth: 6,
          nps: 8000,
          threads_effective: 4,
        };
        event('search_finished', done);
        perfMoves = [...perfMoves, { color: 'white', x: aiMove.x, y: aiMove.y, source: 'ai', request_id: rid }];
        setTimeout(() => sendState(stateFor({ version: 4, phase: 'human_turn', moves: perfMoves })), 20);
      }, 10 + total * 25 + 30);
    }, 20);
    return;
  }
  if (name === 'cancel') {
    respond(id, 'cancel', { ok: true, data: { cancelled: true } });
    return;
  }
  if (name === 'undo') {
    respond(id, 'undo', {
      ok: false,
      error: { code: 'invalid_request', message: 'no human move', retryable: false, details: { reason: 'no_human_move' } },
    });
    return;
  }
  if (name === 'request_hint') {
    respond(id, 'request_hint', { ok: true, data: { request_id: 900 + lastAiRequestId } });
    return;
  }
  const knownError = { code: 'unknown_command', message: `unknown command: ${String(name)}`, retryable: false };
  respond(id, name, { ok: false, error: knownError });
}

let buffer = '';
process.stdin.setEncoding('utf8');
process.stdin.on('data', (chunk) => {
  buffer += chunk;
  let index;
  while ((index = buffer.indexOf('\n')) >= 0) {
    const line = buffer.slice(0, index).replace(/\r$/, '');
    buffer = buffer.slice(index + 1);
    if (!line.trim()) continue;
    let msg;
    try { msg = JSON.parse(line); } catch { continue; }
    if (!msg || msg.kind !== 'cmd' || typeof msg.id !== 'number' || typeof msg.name !== 'string') continue;
    try { handleCommand(msg); } catch (err) { process.stderr.write(`fake-protocol-server error: ${String(err?.message ?? err)}\n`); }
  }
});
process.stdin.on('end', () => { process.exit(0); });
process.stdin.resume();
