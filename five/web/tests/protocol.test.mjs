import test from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { createHash } from 'node:crypto';
import { fileURLToPath } from 'node:url';
import { validate } from '../src/protocol/validate-schema.ts';
import { PROTOCOL_SCHEMA, PROTOCOL_SCHEMA_REVISION, PROTOCOL_SCHEMA_SHA256 } from '../src/protocol/generated/protocol-schema.generated.ts';
import { PROTOCOL_MANIFEST } from '../src/protocol/generated/protocol-manifest.generated.ts';
import { DEFAULT_CAPABILITIES, GameClient, ProtocolError } from '../src/protocol/client.ts';
import { createMemoryTransportPair } from '../src/transport/memory.ts';
import { consumeGatewayTokenFromLocation } from '../src/transport/token.ts';

const protocolDir = fileURLToPath(new URL('../../protocol/', import.meta.url));
const readJson = (rel) => JSON.parse(readFileSync(protocolDir + rel, 'utf8'));
const canonicalSchema = readJson('schema/v1/protocol.schema.json');
const canonicalSha = createHash('sha256').update(readFileSync(protocolDir + 'schema/v1/protocol.schema.json')).digest('hex');

const resp = (id, name, data) => ({ v: 1, kind: 'resp', id, name, payload: { ok: true, data } });
const errResp = (id, name, error) => ({ v: 1, kind: 'resp', id, name, payload: { ok: false, error } });
const evt = (name, payload, session) => ({ v: 1, kind: 'evt', name, payload, ...(session ? { session } : {}) });

function mkState(session, version, extra = {}) {
  return {
    session,
    state_version: version,
    rule_id: 'freestyle-gomoku',
    rule_version: 1,
    rule_config: {},
    geometry: { size: 15, win_length: 5 },
    cells: Array(225).fill(null),
    side_to_move: 'black',
    phase: 'human_turn',
    last_move: null,
    move_history: [],
    legal_moves: [],
    players: { black: { type: 'human' }, white: { type: 'ai' } },
    result: null,
    active_request_id: null,
    move_count: 0,
    ...extra,
  };
}

function helloData() {
  return {
    protocol_version: '1.0',
    server: { name: 'mock-five', version: 'test' },
    capabilities: ['thinking_candidates', 'hint', 'undo', 'record'],
    rules: [],
    engines: [],
    models: [],
    limits: {},
  };
}

test('canonical schema 1.0.1: generated snapshot matches source and fixtures validate', () => {
  assert.equal(PROTOCOL_MANIFEST.revision, '1.0.1');
  assert.equal(PROTOCOL_SCHEMA_REVISION, '1.0.1');
  assert.equal(canonicalSha, '805bc128b01c96f62f368f4dac92c69e4cd895eeb7b363ef289b60c343fca634');
  assert.equal(PROTOCOL_MANIFEST.sha256, canonicalSha);
  assert.equal(PROTOCOL_SCHEMA_SHA256, canonicalSha);
  assert.deepEqual(PROTOCOL_SCHEMA, canonicalSchema);

  const validCases = readJson('fixtures/v1/valid-cases.json');
  const invalidCases = readJson('fixtures/v1/invalid-cases.json');
  const goldenLines = readFileSync(protocolDir + 'fixtures/v1/golden-valid.ndjson', 'utf8').split(/\r?\n/).filter((l) => l.trim().length > 0);
  assert.equal(validCases.length, 48);
  assert.equal(goldenLines.length, 48);
  assert.equal(invalidCases.length, 25);

  for (const c of validCases) {
    const r = validate(canonicalSchema, c.message);
    assert.equal(r.valid, true, `valid/${c.name} should be accepted: ${JSON.stringify(r.errors.slice(0, 2))}`);
  }
  let goldenValid = 0;
  for (const line of goldenLines) {
    const r = validate(canonicalSchema, JSON.parse(line));
    if (r.valid) goldenValid += 1;
  }
  assert.equal(goldenValid, 48);
  let rejected = 0;
  for (const c of invalidCases) {
    const r = validate(canonicalSchema, c.message);
    if (!r.valid) rejected += 1;
  }
  assert.equal(rejected, 25);
});

test('gateway bootstrap token is read from fragment, returned once and stripped from URL', () => {
  const calls = [];
  const history = { replaceState(_data, _unused, url) { calls.push(url); } };
  const token = consumeGatewayTokenFromLocation({ hash: '#five-token=abc_DEF-123', pathname: '/', search: '?x=1' }, history);
  assert.equal(token, 'abc_DEF-123');
  assert.deepEqual(calls, ['/?x=1']);
  const notCalled = [];
  const history2 = { replaceState(_data, _unused, url) { notCalled.push(url); } };
  assert.equal(consumeGatewayTokenFromLocation({ hash: '#other=1', pathname: '/', search: '' }, history2), null);
  assert.equal(consumeGatewayTokenFromLocation({ hash: '', pathname: '/', search: '' }, history2), null);
  assert.deepEqual(notCalled, []);
});

test('GameClient: hello/new_game, duplicate and stale state filtering, waitForState', async () => {
  const { client: transport, server } = createMemoryTransportPair();
  const commands = [];
  let currentVersion = 0;
  server.onMessage((raw) => {
    const msg = JSON.parse(raw);
    commands.push(msg);
    if (msg.name === 'hello') {
      server.send(JSON.stringify(resp(msg.id, 'hello', helloData())));
      return;
    }
    if (msg.name === 'new_game') {
      currentVersion = 1;
      server.send(JSON.stringify(resp(msg.id, 'new_game', { state: mkState('s1', 1) })));
      server.send(JSON.stringify(evt('state', mkState('s1', 1), 's1')));
    }
  });
  const client = new GameClient({ transport, schema: null, capabilities: DEFAULT_CAPABILITIES, requestTimeoutMs: 1000, stateSyncTimeoutMs: 200 });
  const states = [];
  client.onEvent('state', (payload) => states.push(payload));
  const hello = await client.connect();
  assert.equal(hello.protocol_version, '1.0');
  assert.equal(client.supports('hint'), true);
  assert.equal(client.supports('set_options_search'), false);
  assert.deepEqual(commands[0].payload.capabilities, DEFAULT_CAPABILITIES);
  assert.ok(DEFAULT_CAPABILITIES.includes('set_options_search'));

  await client.newGame({ rule_id: 'freestyle-gomoku', rule_config: {}, players: { black: { type: 'human' }, white: { type: 'ai' } } });
  assert.equal(states.length, 1, 'same-version state event after new_game must be de-duplicated');
  assert.equal(client.state.session, 's1');
  assert.equal(client.lastStateVersion, 1);

  // Duplicate/older version, stale session, and unknown futures must be filtered.
  server.send(JSON.stringify(evt('state', mkState('s1', 1), 's1')));
  server.send(JSON.stringify(evt('state', mkState('s1', 0), 's1')));
  server.send(JSON.stringify(evt('state', mkState('s0', 2), 's0')));
  await new Promise((resolve) => setTimeout(resolve, 10));
  assert.equal(states.length, 1);
  assert.equal(client.lastStateVersion, 1);

  // Newer state + waitForState resolves from future event.
  const wait = client.waitForState((st) => st.state_version >= 2, { timeoutMs: 1000 });
  currentVersion = 2;
  server.send(JSON.stringify(evt('state', mkState('s1', 2, { move_count: 1, side_to_move: 'white' }), 's1')));
  const st = await wait;
  assert.equal(st.state_version, 2);
  assert.equal(states.length, 2);
  assert.equal(client.state.side_to_move, 'white');
  assert.ok(client.diagnostics.some((d) => d.kind === 'ignored_stale' && d.reason === 'session_mismatch'));
  assert.ok(client.diagnostics.some((d) => d.kind === 'ignored_stale' && d.reason === 'state_version_not_newer'));
  client.close();
});

test('GameClient: explicit AI, search_finished lifecycle, undo response state, error mapping', async () => {
  const { client: transport, server } = createMemoryTransportPair();
  let version = 1;
  server.onMessage((raw) => {
    const msg = JSON.parse(raw);
    if (msg.name === 'hello') {
      server.send(JSON.stringify(resp(msg.id, 'hello', helloData())));
    } else if (msg.name === 'new_game') {
      server.send(JSON.stringify(resp(msg.id, 'new_game', { state: mkState('s1', 1) })));
    } else if (msg.name === 'request_ai') {
      assert.equal(msg.payload.expected_version, 1);
      version = 2;
      server.send(JSON.stringify(resp(msg.id, 'request_ai', { request_id: 101 })));
      server.send(JSON.stringify(evt('state', mkState('s1', 2, { phase: 'ai_thinking', active_request_id: 101 }), 's1')));
    } else if (msg.name === 'undo') {
      assert.equal(msg.payload.expected_version, version);
      version = 4;
      server.send(JSON.stringify(resp(msg.id, 'undo', { applied_plies: 2, state_version: 4, state: mkState('s1', 4, { move_count: 2 }) })));
      server.send(JSON.stringify(evt('state', mkState('s1', 4, { move_count: 2 }), 's1')));
    } else if (msg.name === 'make_move') {
      server.send(JSON.stringify(errResp(msg.id, 'make_move', { code: 'version_conflict', message: 'stale expected_version', retryable: false, details: { current_state_version: version } })));
    }
  });
  const client = new GameClient({ transport, schema: null, capabilities: DEFAULT_CAPABILITIES, requestTimeoutMs: 1000, stateSyncTimeoutMs: 300 });
  const events = { state: [], thinking: [], finished: [], close: [] };
  client.onEvent('state', (p) => events.state.push(p));
  client.onEvent('thinking', (p) => events.thinking.push(p));
  client.onEvent('search_finished', (p) => events.finished.push(p));
  client.onEvent('closed', (p) => events.close.push(p));
  await client.connect();
  await client.newGame({ rule_id: 'freestyle-gomoku', rule_config: {}, players: { black: { type: 'human' }, white: { type: 'ai' } } });
  assert.equal(events.state.length, 1);

  const rid = await client.requestAi({ time_limit_ms: 100 });
  assert.equal(rid, 101);
  assert.equal(client.lastStateVersion, 2, 'requestAi waits for the state_version bump before returning');
  assert.equal(client.activeSearches.has(101), true);

  server.send(JSON.stringify(evt('thinking', { request_id: 101, purpose: 'ai_move', state_version: 2, elapsed_ms: 10, stats: { elapsed_ms: 10, simulations: 3, nodes: 3, depth: 1, nps: 300, engine_id: 'classic-mcts' }, candidates: [] }, 's1')));
  server.send(JSON.stringify(evt('search_finished', { request_id: 101, purpose: 'ai_move', state_version: 2, outcome: 'cancelled', cancel_cause: 'user', best: null, candidates: [], stats: { elapsed_ms: 10, simulations: 3, nodes: 3, depth: 1, nps: 300, engine_id: 'classic-mcts' } }, 's1')));
  assert.equal(events.thinking.length, 1);
  assert.equal(events.finished.length, 1);
  const finished = await client.waitForSearchFinished(101);
  assert.equal(finished.outcome, 'cancelled');
  assert.equal(client.activeSearches.has(101), false);
  // Late events for a closed request_id are filtered.
  server.send(JSON.stringify(evt('thinking', { request_id: 101, purpose: 'ai_move', state_version: 2, elapsed_ms: 20, stats: { elapsed_ms: 20, simulations: 4, nodes: 4, depth: 1, nps: 200, engine_id: 'classic-mcts' }, candidates: [] }, 's1')));
  await new Promise((resolve) => setTimeout(resolve, 5));
  assert.equal(events.thinking.length, 1);

  // New game response state advances version to 3? The mock's undo expects current version 2; test undo from v2 -> v4.
  version = 2;
  const beforeUndo = events.state.length;
  const undoData = await client.undo();
  assert.equal(undoData.applied_plies, 2);
  assert.equal(client.lastStateVersion, 4);
  assert.equal(events.state.length, beforeUndo + 1, 'undo response state is applied once; same-version state event ignored');
  assert.equal(client.state.move_count, 2);

  await assert.rejects(() => client.makeMove(7, 7), (err) => {
    assert.ok(err instanceof ProtocolError);
    assert.equal(err.code, 'version_conflict');
    assert.equal(err.retryable, false);
    assert.equal(err.details.current_state_version, 4);
    return true;
  });
  client.close();
  assert.equal(events.close.length, 1, 'close emits exactly one closed event');
});

test('ProtocolClient: transport failure maps to gateway_unavailable and does not leak details', async () => {
  const transport = {
    state: 'idle',
    async connect() { throw new Error('ECONNREFUSED 127.0.0.1'); },
    close() {},
    send() {},
    onMessage() { return () => {}; },
    onClose() { return () => {}; },
    onError() { return () => {}; },
  };
  const client = new GameClient({ transport, schema: null });
  await assert.rejects(() => client.connect(), (err) => {
    assert.ok(err instanceof ProtocolError);
    assert.equal(err.code, 'gateway_unavailable');
    assert.equal(err.retryable, true);
    assert.equal(err.message.includes('ECONNREFUSED'), false);
    return true;
  });
});
