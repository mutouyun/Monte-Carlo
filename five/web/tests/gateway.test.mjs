import test from 'node:test';
import assert from 'node:assert/strict';
import http from 'node:http';
import { fileURLToPath } from 'node:url';
import { WebSocket } from 'ws';
import { startGateway } from '../gateway/local-gateway.mjs';

const fixturesDir = fileURLToPath(new URL('./fixtures/site', import.meta.url));

function makeLogger() {
  const logs = [];
  return {
    logs,
    log: (...args) => logs.push(args.join(' ')),
    warn: (...args) => logs.push(args.join(' ')),
    error: (...args) => logs.push(args.join(' ')),
  };
}

function rawRequest(port, { method = 'GET', path = '/', headers = {} } = {}) {
  return new Promise((resolve, reject) => {
    const req = http.request({
      host: '127.0.0.1',
      port,
      method,
      path,
      headers: { Host: `127.0.0.1:${port}`, ...headers },
    }, (res) => {
      const chunks = [];
      res.on('data', (c) => chunks.push(c));
      res.on('end', () => resolve({ status: res.statusCode, headers: res.headers, body: Buffer.concat(chunks).toString('utf8') }));
    });
    req.on('error', reject);
    req.end();
  });
}

function attemptWs({ port, protocols, origin, cookie, path = '/ws' }) {
  const url = `ws://127.0.0.1:${port}${path}`;
  return new Promise((resolve) => {
    const options = { handshakeTimeout: 4000 };
    if (origin !== undefined) options.origin = origin;
    if (cookie) options.headers = { Cookie: cookie };
    const ws = new WebSocket(url, protocols, options);
    let settled = false;
    let upgradeHeaders = null;
    const finish = (result) => {
      if (settled) return;
      settled = true;
      resolve({ ...result, ws, upgradeHeaders });
    };
    ws.on('upgrade', (res) => { upgradeHeaders = res.headers; });
    ws.on('open', () => finish({ opened: true, status: 101 }));
    ws.on('unexpected-response', (_req, res) => {
      const status = res.statusCode ?? 0;
      res.resume();
      finish({ opened: false, status });
      setImmediate(() => { try { ws.terminate(); } catch { /* ignore */ } });
    });
    ws.on('error', (err) => finish({ opened: false, status: 0, error: String(err?.message ?? err) }));
    const timer = setTimeout(() => {
      finish({ opened: false, status: 0, error: 'timeout' });
      try { ws.terminate(); } catch { /* ignore */ }
    }, 6000);
    timer.unref?.();
  });
}

function collector(ws) {
  const messages = [];
  const closeInfo = { closed: false, code: null, reason: null };
  ws.on('message', (data) => {
    try { messages.push(JSON.parse(String(data))); } catch { messages.push({ parseError: String(data) }); }
  });
  ws.on('close', (code, reason) => {
    closeInfo.closed = true;
    closeInfo.code = code;
    closeInfo.reason = String(reason);
  });
  return {
    messages,
    closeInfo,
    async waitFor(predicate, timeoutMs = 5000, label = 'message') {
      const start = Date.now();
      while (Date.now() - start < timeoutMs) {
        const idx = messages.findIndex(predicate);
        if (idx >= 0) return messages.splice(idx, 1)[0];
        await new Promise((r) => setTimeout(r, 5));
      }
      throw new Error(`timeout waiting for ${label}; got ${JSON.stringify(messages.slice(-3))}`);
    },
    async waitClosed(timeoutMs = 6000) {
      const start = Date.now();
      while (Date.now() - start < timeoutMs) {
        if (closeInfo.closed) return closeInfo;
        await new Promise((r) => setTimeout(r, 10));
      }
      throw new Error('timeout waiting for WebSocket close');
    },
  };
}

const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

async function closeQuietly(gateway) {
  try { await gateway.close(); } catch { /* ignore */ }
}

test('gateway static security: loopback headers/CSP, no CORS, no token leakage, traversal blocked', async () => {
  const logger = makeLogger();
  const gw = await startGateway({ distDir: fixturesDir, logger, openBrowser: false });
  try {
    assert.equal(gw.host, '127.0.0.1');
    assert.match(gw.origin, /^http:\/\/127\.0\.0\.1:\d+$/);
    assert.ok(gw.port > 0);
    assert.ok(gw.token.length >= 40);
    assert.equal(gw.url.endsWith('/'), true);

    const home = await rawRequest(gw.port, { path: '/' });
    assert.equal(home.status, 200);
    assert.match(home.body, /five-gateway-fixture-site/);
    assert.match(String(home.headers['content-security-policy']), /default-src 'none'/);
    assert.match(String(home.headers['content-security-policy']), new RegExp(`connect-src 'self' ws://127\\.0\\.0\\.1:${gw.port}`));
    assert.match(String(home.headers['content-security-policy']), /script-src 'self'/);
    assert.equal(home.headers['access-control-allow-origin'], undefined);
    assert.equal(home.headers['x-content-type-options'], 'nosniff');
    assert.equal(home.headers['referrer-policy'], 'no-referrer');
    assert.equal(home.headers['cross-origin-resource-policy'], 'same-origin');
    assert.equal(home.headers['cache-control'], 'no-store');
    assert.equal(home.body.includes(gw.token), false);
    assert.equal(JSON.stringify(home.headers).includes(gw.token), false);

    const asset = await rawRequest(gw.port, { path: '/asset.txt' });
    assert.equal(asset.status, 200);
    assert.match(asset.body, /fixture-asset-ok/);

    const head = await rawRequest(gw.port, { method: 'HEAD', path: '/' });
    assert.equal(head.status, 200);
    assert.equal(head.body, '');

    const post = await rawRequest(gw.port, { method: 'POST', path: '/' });
    assert.equal(post.status, 405);
    assert.equal(post.headers['access-control-allow-origin'], undefined);

    const wrongHost = await rawRequest(gw.port, { path: '/', headers: { Host: `localhost:${gw.port}` } });
    assert.equal(wrongHost.status, 403);

    for (const path of ['/../outside.txt', '/%2e%2e/outside.txt', '/%2e%2e%2foutside.txt', '/..%5coutside.txt', '/assets/../../outside.txt']) {
      const r = await rawRequest(gw.port, { path });
      assert.ok(r.status === 403 || r.status === 404, `${path} should be blocked, got ${r.status}`);
      assert.equal(r.body.includes('TRAVERSAL_SECRET_MARKER'), false, `${path} leaked outside file`);
    }
    const query = await rawRequest(gw.port, { path: '/?five-token=anything' });
    assert.equal(query.status, 404);
    assert.equal(query.body.includes('five-gateway-fixture-site'), false);

    await sleep(20);
    const logText = logger.logs.join('\n');
    assert.equal(logText.includes(gw.token), false, 'token must never appear in logs');
    assert.equal(logText.includes('five-token='), false, 'bootstrap URL must not be logged');
  } finally {
    await closeQuietly(gw);
  }
});

test('gateway WS auth: exact Origin/Host/path, token or session cookie, one active WS, live hello/new_game, cleanup', async () => {
  const logger = makeLogger();
  const gw = await startGateway({ distDir: fixturesDir, logger, openBrowser: false });
  try {
    const protocols = ['five-v1', `five-token.${gw.token}`];
    const wrongCases = [
      { label: 'wrong origin', args: { protocols, origin: 'http://127.0.0.1:1' }, expected: [403] },
      { label: 'missing origin', args: { protocols }, expected: [403] },
      { label: 'wrong token', args: { protocols: ['five-v1', 'five-token.wrong'], origin: gw.origin }, expected: [403] },
      { label: 'missing token/cookie', args: { protocols: ['five-v1'], origin: gw.origin }, expected: [403] },
      { label: 'missing five-v1 protocol', args: { protocols: [`five-token.${gw.token}`], origin: gw.origin }, expected: [400] },
      { label: 'query token rejected', args: { protocols, origin: gw.origin, path: `/ws?token=${encodeURIComponent(gw.token)}` }, expected: [404] },
    ];
    for (const c of wrongCases) {
      const attempt = await attemptWs({ port: gw.port, ...c.args });
      assert.equal(attempt.opened, false, `${c.label} must not open`);
      assert.ok(c.expected.includes(attempt.status), `${c.label} expected ${c.expected.join('/')} got ${attempt.status} (${attempt.error ?? ''})`);
      assert.equal(gw.activeSocketCount, 0);
    }

    const first = await attemptWs({ port: gw.port, protocols, origin: gw.origin });
    assert.equal(first.opened, true, `valid WS should open (status=${first.status}, error=${first.error ?? ''})`);
    const setCookie = first.upgradeHeaders?.['set-cookie'];
    assert.ok(setCookie, 'token-authenticated handshake issues an HttpOnly session cookie');
    assert.match(String(setCookie), /five_gateway_session=/);
    assert.match(String(setCookie), /HttpOnly/);
    assert.match(String(setCookie), /SameSite=Strict/);
    assert.equal(String(setCookie).includes(gw.token), false, 'cookie value is not the gateway token');
    const cookie = String(setCookie).split(';')[0];
    assert.notEqual(cookie, `five_gateway_session=${gw.token}`);
    assert.equal(gw.activeSocketCount, 1);
    assert.equal(gw.sessionCount, 1);

    // A second authenticated WS while one is active must be rejected (409).
    const second = await attemptWs({ port: gw.port, protocols, origin: gw.origin });
    assert.equal(second.opened, false);
    assert.equal(second.status, 409);
    assert.equal(gw.activeSocketCount, 1);

    const c = collector(first.ws);
    const helloCmd = {
      v: 1, kind: 'cmd', id: 1, name: 'hello',
      payload: {
        protocol_version: '1.0',
        client: { name: 'gateway-test', version: '1.0.0' },
        capabilities: ['thinking_candidates', 'search_stats', 'legal_moves', 'winning_cells', 'undo', 'hint', 'record', 'set_options_search'],
        accept_encodings: ['json'],
      },
    };
    first.ws.send(JSON.stringify(helloCmd));
    const helloResp = await c.waitFor((m) => m.kind === 'resp' && m.id === 1, 6000, 'hello resp');
    assert.equal(helloResp.payload.ok, true, JSON.stringify(helloResp).slice(0, 300));
    const hello = helloResp.payload.data;
    assert.equal(hello.protocol_version, '1.0');
    assert.ok(hello.default_game && hello.default_game.rule_id === 'freestyle-gomoku');
    assert.equal(gw.activeChildren, 1);

    first.ws.send(JSON.stringify({ v: 1, kind: 'cmd', id: 2, name: 'new_game', payload: { game: hello.default_game } }));
    const newGameResp = await c.waitFor((m) => m.kind === 'resp' && m.id === 2, 6000, 'new_game resp');
    assert.equal(newGameResp.payload.ok, true, JSON.stringify(newGameResp).slice(0, 300));
    assert.equal(newGameResp.payload.data.state.rule_id, 'freestyle-gomoku');
    assert.equal(newGameResp.payload.data.state.geometry.size, 15);
    const stateEvt = await c.waitFor((m) => m.kind === 'evt' && m.name === 'state', 6000, 'state event');
    assert.equal(stateEvt.payload.session, newGameResp.payload.data.state.session);
    assert.equal(stateEvt.payload.phase, 'human_turn');

    first.ws.close(1000, 'test done');
    const idle = await gw.waitForIdle(12000);
    assert.equal(idle, true, 'WS close must end the sidecar and return to idle');
    assert.equal(gw.activeSocketCount, 0);
    assert.equal(gw.activeChildren, 0);

    // Reload/reconnect using only the HttpOnly session cookie (no token in URL/JS/storage).
    const reload = await attemptWs({ port: gw.port, protocols: ['five-v1'], origin: gw.origin, cookie });
    assert.equal(reload.opened, true, `cookie-authenticated reconnect should open (status=${reload.status}, error=${reload.error ?? ''})`);
    const c2 = collector(reload.ws);
    reload.ws.send(JSON.stringify({ ...helloCmd, id: 11 }));
    const hello2 = await c2.waitFor((m) => m.kind === 'resp' && m.id === 11, 6000, 'second hello resp');
    assert.equal(hello2.payload.ok, true);
    reload.ws.send(JSON.stringify({ v: 1, kind: 'cmd', id: 12, name: 'new_game', payload: { game: hello2.payload.data.default_game } }));
    const ng2 = await c2.waitFor((m) => m.kind === 'resp' && m.id === 12, 6000, 'second new_game resp');
    assert.equal(ng2.payload.ok, true);
    reload.ws.close(1000, 'reload test done');
    assert.equal(await gw.waitForIdle(12000), true);

    // A fresh connection with no token and a bogus cookie is rejected.
    const bogusCookie = await attemptWs({ port: gw.port, protocols: ['five-v1'], origin: gw.origin, cookie: 'five_gateway_session=bogus' });
    assert.equal(bogusCookie.opened, false);
    assert.equal(bogusCookie.status, 403);

    await sleep(20);
    const logText = logger.logs.join('\n');
    assert.equal(logText.includes(gw.token), false, 'token never in logs across lifecycle');
    assert.equal(logText.includes('five-token='), false);
  } finally {
    await closeQuietly(gw);
  }
});

test('gateway framing rejection and sidecar crash cleanup leave no children; token never logged', async () => {
  const logger = makeLogger();
  const gw = await startGateway({ distDir: fixturesDir, logger, openBrowser: false });
  try {
    const protocols = ['five-v1', `five-token.${gw.token}`];
    const first = await attemptWs({ port: gw.port, protocols, origin: gw.origin });
    assert.equal(first.opened, true);
    first.ws.send(Buffer.from([1, 2, 3])); // binary frame is forbidden by the line relay
    const c = collector(first.ws);
    const close = await c.waitClosed(6000);
    assert.equal(close.closed, true);
    assert.equal(await gw.waitForIdle(12000), true);
    assert.equal(gw.activeChildren, 0);
  } finally {
    await closeQuietly(gw);
  }

  const crashLogger = makeLogger();
  const crash = await startGateway({
    distDir: fixturesDir,
    logger: crashLogger,
    openBrowser: false,
    serverBin: process.execPath,
    serverArgs: ['-e', 'process.exit(7)'],
    childExitTimeoutMs: 500,
  });
  try {
    const protocols = ['five-v1', `five-token.${crash.token}`];
    const attempt = await attemptWs({ port: crash.port, protocols, origin: crash.origin });
    if (attempt.opened) {
      const c = collector(attempt.ws);
      const close = await c.waitClosed(6000);
      assert.equal(close.closed, true);
      assert.match(close.reason, /sidecar_exited/);
    } else {
      assert.ok(attempt.status === 403 || attempt.status === 409 || attempt.status === 0);
    }
    assert.equal(await crash.waitForIdle(5000), true);
    assert.equal(crash.activeChildren, 0);
    assert.equal(crash.activeSocketCount, 0);
    await sleep(30);
    const logText = crashLogger.logs.join('\n');
    assert.match(logText, /sidecar exited code=7/);
    assert.equal(logText.includes(crash.token), false);
    assert.equal(logText.includes('five-token='), false);
  } finally {
    await closeQuietly(crash);
  }
});

test('each gateway launch generates a distinct random token and default dist is not required for auth tests', async () => {
  const a = await startGateway({ distDir: fixturesDir, openBrowser: false });
  const b = await startGateway({ distDir: fixturesDir, openBrowser: false });
  try {
    assert.notEqual(a.token, b.token);
    assert.notEqual(a.port, b.port);
    assert.equal(a.token.length >= 40, true);
    assert.equal(b.token.length >= 40, true);
    assert.match(a.token, /^[A-Za-z0-9_-]+$/);
  } finally {
    await closeQuietly(a);
    await closeQuietly(b);
  }
});
