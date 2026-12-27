#!/usr/bin/env node
// five P3a local gateway.
// One localhost process provides:
//   - static files from five/web/dist (GET/HEAD only, strict path confinement)
//   - same-origin WebSocket /ws with exact Origin + Host validation
//   - per-launch random bootstrap token in a WS subprotocol; an opaque HttpOnly session
//     cookie (not the token) allows same-page reloads to reconnect
//   - one authenticated WS <-> one five_server.exe --transport stdio child (NDJSON line relay)
//   - bounded framing, stderr ring, exit/EOF cleanup and no orphan children
//
// Security boundaries:
//   - binds 127.0.0.1 only; no TLS (loopback only); no CORS headers
//   - token never logged, stored, rendered, or placed in URLs other than the initial fragment
//   - gateway does not parse or interpret protocol payloads and contains no game rules.

import http from 'node:http';
import fs from 'node:fs';
import fsp from 'node:fs/promises';
import path from 'node:path';
import crypto from 'node:crypto';
import { spawn } from 'node:child_process';
import { fileURLToPath } from 'node:url';
import { WebSocketServer } from 'ws';

const WEB_ROOT = path.dirname(path.dirname(fileURLToPath(import.meta.url)));
const FIVE_ROOT = path.resolve(WEB_ROOT, '..');
const BIND_HOST = '127.0.0.1';
const DEFAULT_PORT = 0;
const DEFAULT_DIST = path.join(WEB_ROOT, 'dist');
const DEFAULT_SERVER_BIN = path.join(FIVE_ROOT, 'out', 'p2', 'bin', 'five_server.exe');
// The server supports --eof-grace-ms since feat/p3-web; 0 makes the
// stdin-close shutdown immediate. The 6s forced-kill fallback below still bounds
// unresponsive children.
const DEFAULT_SERVER_ARGS = ['--transport', 'stdio', '--eof-grace-ms', '0'];
const DEFAULT_CHILD_EXIT_TIMEOUT_MS = 6000;
const MAX_MESSAGE_BYTES = 4 * 1024 * 1024;
const MAX_WS_BUFFERED_BYTES = 8 * 1024 * 1024;
const MAX_CHILD_STDIN_BUFFER_BYTES = 8 * 1024 * 1024;
const MAX_STDERR_BYTES = 64 * 1024;
const SESSION_COOKIE = 'five_gateway_session';
const MAX_SESSIONS = 32;
const WS_PROTOCOL = 'five-v1';
const TOKEN_PROTOCOL_PREFIX = 'five-token.';

const MIME_TYPES = new Map([
  ['.html', 'text/html; charset=utf-8'],
  ['.js', 'text/javascript; charset=utf-8'],
  ['.mjs', 'text/javascript; charset=utf-8'],
  ['.css', 'text/css; charset=utf-8'],
  ['.json', 'application/json; charset=utf-8'],
  ['.svg', 'image/svg+xml'],
  ['.png', 'image/png'],
  ['.jpg', 'image/jpeg'],
  ['.jpeg', 'image/jpeg'],
  ['.webp', 'image/webp'],
  ['.ico', 'image/x-icon'],
  ['.woff', 'font/woff'],
  ['.woff2', 'font/woff2'],
  ['.ttf', 'font/ttf'],
  ['.map', 'application/json; charset=utf-8'],
  ['.txt', 'text/plain; charset=utf-8'],
]);

function noopLogger() {
  return { log() {}, warn() {}, error() {} };
}

function defaultLogger() {
  return {
    log: (...args) => console.log(...args),
    warn: (...args) => console.warn(...args),
    error: (...args) => console.error(...args),
  };
}

function secureEqual(a, b) {
  if (typeof a !== 'string' || typeof b !== 'string') return false;
  const ba = Buffer.from(a, 'utf8');
  const bb = Buffer.from(b, 'utf8');
  if (ba.length !== bb.length) return false;
  try { return crypto.timingSafeEqual(ba, bb); } catch { return false; }
}

function parseCookie(header, name) {
  if (typeof header !== 'string') return null;
  for (const part of header.split(';')) {
    const idx = part.indexOf('=');
    if (idx < 0) continue;
    const key = part.slice(0, idx).trim();
    if (key === name) return part.slice(idx + 1).trim();
  }
  return null;
}

function safeRelativePath(rawUrl) {
  let pathname;
  try {
    pathname = new URL(rawUrl, 'http://127.0.0.1').pathname;
  } catch {
    return null;
  }
  let decoded;
  try {
    decoded = decodeURIComponent(pathname);
  } catch {
    return null;
  }
  if (decoded.includes('\0') || decoded.includes('\\')) return null;
  const segments = decoded.split('/').filter((s) => s.length > 0);
  if (segments.some((s) => s === '.' || s === '..')) return null;
  let rel = segments.join('/');
  if (rel.length === 0) rel = 'index.html';
  return rel;
}

function mimeFor(filePath) {
  return MIME_TYPES.get(path.extname(filePath).toLowerCase()) ?? 'application/octet-stream';
}

function cspFor(port) {
  return [
    "default-src 'none'",
    "script-src 'self'",
    "style-src 'self'",
    "img-src 'self' data:",
    "font-src 'self'",
    `connect-src 'self' ws://127.0.0.1:${port}`,
    "base-uri 'none'",
    "form-action 'self'",
    "frame-ancestors 'none'",
    "object-src 'none'",
    "media-src 'none'",
    "worker-src 'none'",
  ].join('; ');
}

function windowSizeFor(port) {
  return { host: `${BIND_HOST}:${port}`, origin: `http://${BIND_HOST}:${port}` };
}

function openBrowserUrl(url, logger) {
  try {
    if (process.platform === 'win32') {
      const child = spawn('cmd.exe', ['/d', '/c', 'start', '', url], { detached: true, stdio: 'ignore', windowsHide: true });
      child.on('error', () => logger.warn('[five] could not open a browser automatically'));
      child.unref();
    } else if (process.platform === 'darwin') {
      const child = spawn('open', [url], { detached: true, stdio: 'ignore' });
      child.on('error', () => logger.warn('[five] could not open a browser automatically'));
      child.unref();
    } else {
      const child = spawn('xdg-open', [url], { detached: true, stdio: 'ignore' });
      child.on('error', () => logger.warn('[five] could not open a browser automatically'));
      child.unref();
    }
  } catch {
    logger.warn('[five] could not open a browser automatically');
  }
}

function parseCli(argv) {
  const out = {
    port: Number(process.env.FIVE_WEB_PORT ?? DEFAULT_PORT),
    serverBin: process.env.FIVE_SERVER_BIN || DEFAULT_SERVER_BIN,
    distDir: process.env.FIVE_WEB_DIST || DEFAULT_DIST,
    serverArgs: DEFAULT_SERVER_ARGS,
    open: process.env.FIVE_WEB_NO_OPEN !== '1',
  };
  for (let i = 0; i < argv.length; i += 1) {
    const arg = argv[i];
    const next = () => {
      i += 1;
      if (i >= argv.length) throw new Error(`missing value for ${arg}`);
      return argv[i];
    };
    switch (arg) {
      case '--port': out.port = Number(next()); break;
      case '--server': out.serverBin = next(); break;
      case '--dist': out.distDir = next(); break;
      case '--no-open': out.open = false; break;
      case '--open': out.open = true; break;
      case '--help':
      case '-h': out.help = true; break;
      default: throw new Error(`unknown option: ${arg}`);
    }
  }
  if (!Number.isInteger(out.port) || out.port < 0 || out.port > 65535) throw new Error('port must be an integer 0..65535');
  return out;
}

function printHelp() {
  console.log(`five local gateway (P3a)

Usage: npm run local [-- options]
  --port <n>       Listen port on 127.0.0.1 (default 0 = ephemeral)
  --server <path>  five_server executable (default: ../out/p2/bin/five_server.exe)
  --dist <dir>     Built web assets (default: ./dist)
  --no-open        Do not open the default browser (for automation; token is not printed)
  --help           Show this help

Environment: FIVE_WEB_PORT, FIVE_SERVER_BIN, FIVE_WEB_DIST, FIVE_WEB_NO_OPEN=1.
The browser opens with a one-time fragment token; the token is never printed or logged.`);
}

function waitForExit(child, timeoutMs) {
  return new Promise((resolve) => {
    if (child.exitCode !== null || child.signalCode !== null) {
      resolve(true);
      return;
    }
    let done = false;
    const timer = setTimeout(() => {
      if (done) return;
      done = true;
      try { child.kill(); } catch { /* ignore */ }
      resolve(false);
    }, timeoutMs);
    timer.unref?.();
    child.once('exit', () => {
      if (done) return;
      done = true;
      clearTimeout(timer);
      resolve(true);
    });
  });
}

/**
 * Start the local gateway. The returned object exposes the bootstrap token/browserUrl to its
 * caller only (CLI opens the browser itself; tests/smoke use it directly; never print/log it).
 */
export async function startGateway(options = {}) {
  const port = options.port ?? DEFAULT_PORT;
  const distDir = path.resolve(options.distDir ?? DEFAULT_DIST);
  const serverBin = path.resolve(options.serverBin ?? DEFAULT_SERVER_BIN);
  const serverArgs = Array.isArray(options.serverArgs) ? [...options.serverArgs] : [...DEFAULT_SERVER_ARGS];
  const cwd = options.cwd ?? FIVE_ROOT;
  const logger = options.logger ?? noopLogger();
  const childExitTimeoutMs = options.childExitTimeoutMs ?? DEFAULT_CHILD_EXIT_TIMEOUT_MS;
  const open = Boolean(options.openBrowser);

  if (!Number.isInteger(port) || port < 0 || port > 65535) throw new Error('port must be 0..65535');
  if (!fs.existsSync(distDir) || !fs.statSync(distDir).isDirectory()) throw new Error(`web dist directory not found: ${distDir}`);
  const indexPath = path.join(distDir, 'index.html');
  if (!fs.existsSync(indexPath) || !fs.statSync(indexPath).isFile()) {
    throw new Error(`web build not found (missing ${indexPath}); run "npm run build" first`);
  }
  if (!fs.existsSync(serverBin)) {
    throw new Error(`five_server executable not found: ${serverBin} (set FIVE_SERVER_BIN or build P2)`);
  }
  const rootReal = await fsp.realpath(distDir);
  const indexReal = await fsp.realpath(indexPath);

  const token = crypto.randomBytes(32).toString('base64url');
  const authorizedSessions = new Map();
  const connections = new Set();
  let activeSocket = null;
  let activeConnection = null;
  let listeningPort = 0;
  let window = null;
  let closing = false;
  let closePromise = null;
  const idleWaiters = new Set();
  const children = new Set();
  let server = null;
  let wss = null;

  const isIdle = () => activeSocket === null && children.size === 0;
  function notifyIdle() {
    if (!isIdle()) return;
    for (const resolve of [...idleWaiters]) resolve(true);
    idleWaiters.clear();
  }
  function waitForIdle(timeoutMs = 10000) {
    if (isIdle()) return Promise.resolve(true);
    return new Promise((resolve) => {
      const timer = setTimeout(() => {
        idleWaiters.delete(done);
        resolve(false);
      }, timeoutMs);
      const done = (value) => {
        clearTimeout(timer);
        resolve(value);
      };
      idleWaiters.add(done);
    });
  }

  function rememberSession(sessionId) {
    authorizedSessions.set(sessionId, Date.now());
    while (authorizedSessions.size > MAX_SESSIONS) {
      const oldest = authorizedSessions.keys().next().value;
      if (oldest === undefined) break;
      authorizedSessions.delete(oldest);
    }
  }
  function sessionCookie(sessionId) {
    return `${SESSION_COOKIE}=${sessionId}; HttpOnly; SameSite=Strict; Path=/`;
  }

  function securityHeaders(res) {
    res.setHeader('Content-Security-Policy', cspFor(listeningPort));
    res.setHeader('X-Content-Type-Options', 'nosniff');
    res.setHeader('Referrer-Policy', 'no-referrer');
    res.setHeader('Cross-Origin-Resource-Policy', 'same-origin');
    res.setHeader('X-Frame-Options', 'DENY');
    res.setHeader('Permissions-Policy', 'geolocation=(), microphone=(), camera=()');
    // Deliberately no Access-Control-Allow-Origin / CORS headers.
  }

  function rejectHttp(res, status, body = '') {
    if (res.headersSent) {
      res.end();
      return;
    }
    securityHeaders(res);
    res.statusCode = status;
    res.setHeader('Content-Type', 'text/plain; charset=utf-8');
    res.setHeader('Cache-Control', 'no-store');
    const payload = body.length > 0 ? body + '\n' : '';
    res.setHeader('Content-Length', Buffer.byteLength(payload, 'utf8'));
    res.end(payload);
  }

  async function handleHttp(req, res) {
    try {
      if (closing) { rejectHttp(res, 503, 'Service shutting down'); return; }
      if (req.method !== 'GET' && req.method !== 'HEAD') {
        securityHeaders(res);
        res.statusCode = 405;
        res.setHeader('Allow', 'GET, HEAD');
        res.setHeader('Content-Type', 'text/plain; charset=utf-8');
        res.setHeader('Cache-Control', 'no-store');
        res.end('Method Not Allowed\n');
        return;
      }
      const hostExpected = `${BIND_HOST}:${listeningPort}`;
      if (String(req.headers.host ?? '').toLowerCase() !== hostExpected) {
        rejectHttp(res, 403, 'Forbidden');
        return;
      }
      let url;
      try { url = new URL(req.url ?? '/', `http://${hostExpected}`); } catch { rejectHttp(res, 400, 'Bad Request'); return; }
      if (url.pathname === '/ws') { rejectHttp(res, 426, 'WebSocket upgrade required'); return; }
      if (url.search.length > 0) { rejectHttp(res, 404, 'Not Found'); return; }
      const rel = safeRelativePath(req.url ?? '/');
      if (rel === null) { rejectHttp(res, 403, 'Forbidden'); return; }
      const candidate = path.resolve(rootReal, rel);
      if (candidate !== rootReal && !candidate.startsWith(rootReal + path.sep)) {
        rejectHttp(res, 403, 'Forbidden');
        return;
      }
      let realCandidate;
      try { realCandidate = await fsp.realpath(candidate); } catch { rejectHttp(res, 404, 'Not Found'); return; }
      if (realCandidate !== rootReal && !realCandidate.startsWith(rootReal + path.sep)) {
        rejectHttp(res, 403, 'Forbidden');
        return;
      }
      let stat;
      try { stat = await fsp.stat(realCandidate); } catch { rejectHttp(res, 404, 'Not Found'); return; }
      if (!stat.isFile()) { rejectHttp(res, 404, 'Not Found'); return; }

      securityHeaders(res);
      res.statusCode = 200;
      res.setHeader('Content-Type', mimeFor(realCandidate));
      res.setHeader('Content-Length', stat.size);
      if (realCandidate === indexReal) res.setHeader('Cache-Control', 'no-store');
      else if (rel.startsWith('assets/')) res.setHeader('Cache-Control', 'public, max-age=31536000, immutable');
      else res.setHeader('Cache-Control', 'no-cache');
      if (req.method === 'HEAD') { res.end(); return; }
      const stream = fs.createReadStream(realCandidate);
      stream.on('error', () => { try { res.destroy(); } catch { /* ignore */ } });
      stream.pipe(res);
    } catch {
      rejectHttp(res, 500, 'Internal Server Error');
    }
  }

  function rejectUpgrade(socket, status, text) {
    try {
      const body = `${status} ${text}\r\n`;
      socket.write(
        `HTTP/1.1 ${status} ${text}\r\n`
        + 'Connection: close\r\n'
        + 'Cache-Control: no-store\r\n'
        + 'Content-Type: text/plain; charset=utf-8\r\n'
        + `Content-Length: ${Buffer.byteLength(body, 'utf8')}\r\n`
        + '\r\n'
        + body,
      );
    } catch { /* ignore */ }
    try { socket.destroy(); } catch { /* ignore */ }
  }

  function attachConnection(ws) {
    let finished = false;
    let childExited = false;
    let exitTimer = null;
    let stderrText = '';

    const conn = {
      finish(reason, { fromChild = false } = {}) {
        if (finished) return;
        finished = true;
        if (activeSocket === ws) { activeSocket = null; activeConnection = null; }
        connections.delete(conn);
        if (!fromChild && exitTimer !== null) clearTimeout(exitTimer);
        // Signal EOF so five_server drains active work and exits (P2 contract: stdin EOF).
        if (!fromChild && child && !childExited) {
          try { child.stdin.end(); } catch { /* ignore */ }
          exitTimer = setTimeout(() => {
            if (!childExited) {
              try { child.kill(); } catch { /* ignore */ }
            }
          }, childExitTimeoutMs);
          exitTimer.unref?.();
        }
        if (ws.readyState === ws.OPEN || ws.readyState === ws.CONNECTING) {
          try { ws.close(1000, reason.slice(0, 100)); } catch { /* ignore */ }
        }
        notifyIdle();
      },
    };

    const child = spawn(serverBin, serverArgs, {
      cwd,
      env: { ...process.env },
      stdio: ['pipe', 'pipe', 'pipe'],
      windowsHide: true,
    });
    children.add(child);
    activeSocket = ws;
    activeConnection = conn;
    connections.add(conn);

    // Optional cookie on the 101 response after a token-authenticated handshake.
    if (ws.__fiveSetCookie) {
      // ws emits 'headers' before the 101 response; the cookie is attached there.
    }

    child.stdout.setEncoding('utf8');
    let stdoutBuffer = '';
    let stdoutBytes = 0;
    child.stdout.on('data', (chunk) => {
      stdoutBuffer += chunk;
      stdoutBytes = Buffer.byteLength(stdoutBuffer, 'utf8');
      let idx;
      while ((idx = stdoutBuffer.indexOf('\n')) >= 0) {
        let line = stdoutBuffer.slice(0, idx);
        stdoutBuffer = stdoutBuffer.slice(idx + 1);
        if (line.endsWith('\r')) line = line.slice(0, -1);
        if (line.length === 0) continue;
        if (ws.readyState !== ws.OPEN) continue;
        if (ws.bufferedAmount > MAX_WS_BUFFERED_BYTES) {
          conn.finish('client_backpressure');
          break;
        }
        try { ws.send(line); } catch { conn.finish('send_failed'); break; }
      }
      stdoutBytes = Buffer.byteLength(stdoutBuffer, 'utf8');
      if (stdoutBytes > MAX_MESSAGE_BYTES) {
        logger.error('[five] sidecar stdout line exceeded limit; closing connection');
        conn.finish('sidecar_line_too_long', { fromChild: true });
        try { child.kill(); } catch { /* ignore */ }
      }
    });
    child.stderr.setEncoding('utf8');
    child.stderr.on('data', (chunk) => {
      stderrText += chunk;
      if (stderrText.length > MAX_STDERR_BYTES) stderrText = stderrText.slice(-MAX_STDERR_BYTES);
    });
    child.on('error', (err) => {
      logger.error(`[five] sidecar spawn error: ${err?.code ?? 'error'}`);
      childExited = true;
      children.delete(child);
      if (exitTimer !== null) clearTimeout(exitTimer);
      conn.finish('sidecar_spawn_failed', { fromChild: true });
      notifyIdle();
    });
    child.on('exit', (code, signal) => {
      childExited = true;
      children.delete(child);
      if (exitTimer !== null) { clearTimeout(exitTimer); exitTimer = null; }
      if (!finished) {
        if (code !== 0 && code !== null) logger.error(`[five] sidecar exited code=${code}`);
        else if (signal) logger.warn(`[five] sidecar terminated signal=${signal}`);
        if (code !== 0 && stderrText.trim().length > 0) {
          logger.error(`[five] sidecar stderr tail: ${stderrText.trim().slice(-800)}`);
        }
        conn.finish('sidecar_exited', { fromChild: true });
      }
      notifyIdle();
    });

    ws.on('message', (data, isBinary) => {
      if (finished) return;
      if (isBinary) { conn.finish('binary_frame_not_allowed'); return; }
      const buf = Buffer.isBuffer(data) ? data : Buffer.from(data);
      if (buf.length > MAX_MESSAGE_BYTES) { conn.finish('message_too_large'); return; }
      const text = buf.toString('utf8');
      if (text.length === 0 || text.includes('\n') || text.includes('\r')) { conn.finish('invalid_line_frame'); return; }
      if (!child.stdin.writable) { conn.finish('sidecar_stdin_closed'); return; }
      if (child.stdin.writableLength > MAX_CHILD_STDIN_BUFFER_BYTES) { conn.finish('sidecar_stdin_backpressure'); return; }
      try { child.stdin.write(text + '\n'); } catch { conn.finish('sidecar_write_failed'); }
    });
    ws.on('close', () => conn.finish('ws_closed'));
    ws.on('error', () => conn.finish('ws_error'));
    // Child stdin may close independently; EOF on our side ends this connection cleanly.
    child.stdin.on('error', () => { /* EPIPE after sidecar exit is handled by exit/close */ });
  }

  function rejectUpgradeReason(socket, status, text, reason) {
    logger.warn(`[five] WS rejected: ${reason}`);
    rejectUpgrade(socket, status, text);
  }

  async function handleUpgrade(req, socket, head) {
    socket.on('error', () => { /* ignore socket errors during rejection */ });
    if (closing) { rejectUpgrade(socket, 503, 'Service Unavailable'); return; }
    const hostExpected = `${BIND_HOST}:${listeningPort}`;
    if (String(req.headers.host ?? '').toLowerCase() !== hostExpected) {
      rejectUpgradeReason(socket, 403, 'Forbidden', 'host');
      return;
    }
    let url;
    try { url = new URL(req.url ?? '/', `http://${hostExpected}`); } catch { rejectUpgradeReason(socket, 400, 'Bad Request', 'url'); return; }
    if (url.pathname !== '/ws' || url.search.length > 0) {
      rejectUpgradeReason(socket, 404, 'Not Found', 'path');
      return;
    }
    if (req.headers.origin !== window.origin) {
      rejectUpgradeReason(socket, 403, 'Forbidden', 'origin');
      return;
    }
    const rawProtocols = String(req.headers['sec-websocket-protocol'] ?? '');
    const protocols = rawProtocols.split(',').map((s) => s.trim()).filter(Boolean);
    if (!protocols.includes(WS_PROTOCOL)) {
      rejectUpgradeReason(socket, 400, 'Bad Request', 'protocol');
      return;
    }
    const tokenProtocols = protocols.filter((p) => p.startsWith(TOKEN_PROTOCOL_PREFIX));
    if (tokenProtocols.length > 1) {
      rejectUpgradeReason(socket, 400, 'Bad Request', 'multiple-token-protocols');
      return;
    }
    let setCookie = null;
    if (tokenProtocols.length === 1) {
      const presented = tokenProtocols[0].slice(TOKEN_PROTOCOL_PREFIX.length);
      if (!secureEqual(presented, token)) {
        rejectUpgradeReason(socket, 403, 'Forbidden', 'token');
        return;
      }
      const sessionId = crypto.randomBytes(32).toString('base64url');
      rememberSession(sessionId);
      setCookie = sessionCookie(sessionId);
    } else {
      const cookie = parseCookie(req.headers.cookie, SESSION_COOKIE);
      if (!cookie || !authorizedSessions.has(cookie)) {
        rejectUpgradeReason(socket, 403, 'Forbidden', 'missing-or-invalid-session');
        return;
      }
    }
    if (activeSocket !== null) {
      rejectUpgradeReason(socket, 409, 'Conflict', 'connection-already-active');
      return;
    }

    // Attach the HttpOnly session cookie to the 101 response for token-authenticated handshakes.
    if (setCookie) req.__fiveSetCookie = setCookie;
    wss.handleUpgrade(req, socket, head, (ws) => {
      try {
        attachConnection(ws);
      } catch {
        logger.error('[five] failed to attach sidecar connection');
        try { ws.close(1011, 'sidecar_start_failed'); } catch { /* ignore */ }
      }
    });
  }

  server = http.createServer((req, res) => { void handleHttp(req, res); });
  server.on('clientError', (_err, socket) => { try { socket.destroy(); } catch { /* ignore */ } });
  wss = new WebSocketServer({
    noServer: true,
    maxPayload: MAX_MESSAGE_BYTES + 1024,
    perMessageDeflate: false,
    handleProtocols: (protocols) => (protocols.has(WS_PROTOCOL) ? WS_PROTOCOL : false),
  });
  wss.on('headers', (headers, req) => {
    if (req && req.__fiveSetCookie) headers.push(`Set-Cookie: ${req.__fiveSetCookie}`);
  });
  server.on('upgrade', (req, socket, head) => {
    handleUpgrade(req, socket, head).catch(() => { rejectUpgrade(socket, 400, 'Bad Request'); });
  });

  await new Promise((resolve, reject) => {
    const onError = (err) => { server.off('listening', onListening); reject(err); };
    const onListening = () => {
      server.off('error', onError);
      const address = server.address();
      if (!address || typeof address === 'string') { reject(new Error('failed to determine gateway port')); return; }
      listeningPort = address.port;
      window = windowSizeFor(listeningPort);
      resolve();
    };
    server.once('error', onError);
    server.once('listening', onListening);
    server.listen(port, BIND_HOST);
  });

  const origin = window.origin;
  const browserUrl = `${origin}/#five-token=${token}`;
  logger.log(`[five] local gateway listening on ${origin}/ (127.0.0.1 only; opening browser=${open})`);
  if (open) openBrowserUrl(browserUrl, logger);

  async function close() {
    if (closePromise) return closePromise;
    closing = true;
    closePromise = (async () => {
      for (const conn of [...connections]) conn.finish('gateway_shutdown');
      for (const child of [...children]) {
        try { child.stdin.end(); } catch { /* ignore */ }
      }
      try { wss.close(); } catch { /* ignore */ }
      try { server.close(); } catch { /* ignore */ }
      try { server.closeAllConnections?.(); } catch { /* ignore */ }
      const drained = await waitForIdle(childExitTimeoutMs + 500);
      if (!drained) {
        for (const child of [...children]) {
          try { child.kill(); } catch { /* ignore */ }
        }
        await waitForExitAll(children, 1000);
      }
      if (activeConnection) activeConnection.finish('gateway_shutdown');
      for (const resolve of [...idleWaiters]) resolve(true);
      idleWaiters.clear();
    })();
    return closePromise;
  }

  return {
    port: listeningPort,
    host: BIND_HOST,
    origin,
    /** Bootstrap token for in-process tests/smoke only; CLI must never print/log it. */
    token,
    /** URL including the initial fragment token; for the launcher/browser handoff only. */
    browserUrl,
    url: `${origin}/`,
    distDir,
    serverBin,
    close,
    waitForIdle,
    get activeSocketCount() { return activeSocket === null ? 0 : 1; },
    get activeChildren() { return children.size; },
    get activeConnections() { return connections.size; },
    get sessionCount() { return authorizedSessions.size; },
  };
}

async function waitForExitAll(children, timeoutMs) {
  if (children.size === 0) return true;
  await Promise.all([...children].map((child) => waitForExit(child, timeoutMs)));
  return children.size === 0;
}

// ---------- CLI ----------
async function main() {
  let opts;
  try {
    opts = parseCli(process.argv.slice(2));
  } catch (err) {
    console.error(`[five] ${String(err?.message ?? err)}`);
    printHelp();
    process.exit(2);
  }
  if (opts.help) { printHelp(); return; }
  const logger = defaultLogger();
  let gateway;
  try {
    gateway = await startGateway({
      port: opts.port,
      distDir: opts.distDir,
      serverBin: opts.serverBin,
      serverArgs: opts.serverArgs,
      logger,
      openBrowser: opts.open,
    });
  } catch (err) {
    logger.error(`[five] ${String(err?.message ?? err)}`);
    process.exit(1);
  }
  logger.log('[five] Press Ctrl+C to stop. Browser UI is served only on 127.0.0.1; token is not printed or stored.');
  let shuttingDown = false;
  const shutdown = (signal) => {
    if (shuttingDown) return;
    shuttingDown = true;
    logger.log(`[five] shutting down (${signal})...`);
    gateway.close().then(() => process.exit(0), () => process.exit(1));
  };
  process.on('SIGINT', () => shutdown('SIGINT'));
  process.on('SIGTERM', () => shutdown('SIGTERM'));
  process.on('SIGHUP', () => shutdown('SIGHUP'));
}

if (process.argv[1] && path.resolve(process.argv[1]) === fileURLToPath(import.meta.url)) {
  void main();
}
