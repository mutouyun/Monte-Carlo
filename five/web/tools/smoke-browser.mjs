#!/usr/bin/env node
// Browser smoke for five P3a M0-M2 (zero npm test dependencies beyond approved `ws` + system Chrome).
// Starts the local gateway in-process (real five_server --transport stdio), launches headless Chrome
// over CDP, verifies hello/new_game -> ready shell + Canvas board, switches A/B/C themes without
// changing session/state_version, reloads with the HttpOnly session cookie + persisted theme, checks
// secondary-button readability in the error view for all three skins, and writes screenshots. The
// bootstrap token is used only in memory and never printed/logged.
//
// Usage: npm run build && npm run smoke [-- --out-dir <dir> --chrome <path>]

import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { spawn } from 'node:child_process';
import { fileURLToPath } from 'node:url';
import { WebSocket } from 'ws';
import { startGateway } from '../gateway/local-gateway.mjs';

const WEB_ROOT = path.dirname(path.dirname(fileURLToPath(import.meta.url)));
const DEFAULT_OUT_DIR = path.resolve(WEB_ROOT, '..', '..', '..', '_team', 'reports', 'five-p3-web', 'screenshots');
const DEFAULT_DIST = path.join(WEB_ROOT, 'dist');

function parseArgs(argv) {
  const out = { outDir: DEFAULT_OUT_DIR, chrome: process.env.CHROME_PATH || '', width: 1440, height: 900 };
  for (let i = 0; i < argv.length; i += 1) {
    const arg = argv[i];
    const next = () => {
      i += 1;
      if (i >= argv.length) throw new Error(`missing value for ${arg}`);
      return argv[i];
    };
    if (arg === '--out-dir') out.outDir = path.resolve(next());
    else if (arg === '--chrome') out.chrome = next();
    else if (arg === '--width') out.width = Number(next());
    else if (arg === '--height') out.height = Number(next());
    else if (arg === '--help' || arg === '-h') { out.help = true; }
    else throw new Error(`unknown option: ${arg}`);
  }
  if (!Number.isInteger(out.width) || out.width < 640) throw new Error('invalid --width');
  if (!Number.isInteger(out.height) || out.height < 480) throw new Error('invalid --height');
  return out;
}

function findChrome(explicit) {
  const candidates = [
    explicit,
    process.env.CHROME_PATH,
    'C:\\Program Files\\Google\\Chrome\\Application\\chrome.exe',
    'C:\\Program Files (x86)\\Google\\Chrome\\Application\\chrome.exe',
    'C:\\Program Files (x86)\\Microsoft\\Edge\\Application\\msedge.exe',
    '/usr/bin/google-chrome',
    '/usr/bin/chromium',
    '/Applications/Google Chrome.app/Contents/MacOS/Google Chrome',
  ].filter(Boolean);
  for (const candidate of candidates) {
    if (fs.existsSync(candidate)) return candidate;
  }
  throw new Error('Chrome/Edge executable not found; pass --chrome <path> or set CHROME_PATH');
}

const sleep = (ms) => new Promise((resolve) => setTimeout(resolve, ms));

async function waitForDevToolsPort(profileDir, timeoutMs = 15000) {
  const portFile = path.join(profileDir, 'DevToolsActivePort');
  const start = Date.now();
  while (Date.now() - start < timeoutMs) {
    try {
      const text = fs.readFileSync(portFile, 'utf8').trim();
      const first = text.split(/\r?\n/)[0];
      const port = Number(first);
      if (Number.isInteger(port) && port > 0) return port;
    } catch { /* not written yet */ }
    await sleep(100);
  }
  throw new Error('Chrome DevToolsActivePort was not written');
}

function connectCdp(wsUrl) {
  return new Promise((resolve, reject) => {
    const ws = new WebSocket(wsUrl, { handshakeTimeout: 8000 });
    const pending = new Map();
    const eventHandlers = new Map();
    let nextId = 0;
    let opened = false;
    const api = {
      send(method, params = {}) {
        return new Promise((res, rej) => {
          const id = ++nextId;
          pending.set(id, { res, rej, method });
          try { ws.send(JSON.stringify({ id, method, params })); } catch (err) { pending.delete(id); rej(err); }
        });
      },
      on(method, handler) {
        const set = eventHandlers.get(method) ?? new Set();
        set.add(handler);
        eventHandlers.set(method, set);
        return () => set.delete(handler);
      },
      waitEvent(method, timeoutMs = 15000) {
        return new Promise((res, rej) => {
          const handler = (params) => { clearTimeout(timer); off(); res(params); };
          const off = api.on(method, handler);
          const timer = setTimeout(() => { off(); rej(new Error(`timeout waiting for ${method}`)); }, timeoutMs);
          timer.unref?.();
        });
      },
      close() { try { ws.close(); } catch { /* ignore */ } },
    };
    ws.on('open', () => { opened = true; resolve(api); });
    ws.on('message', (data) => {
      let msg;
      try { msg = JSON.parse(String(data)); } catch { return; }
      if (msg.id !== undefined) {
        const p = pending.get(msg.id);
        if (!p) return;
        pending.delete(msg.id);
        if (msg.error) p.rej(new Error(`${p.method}: ${msg.error.message ?? JSON.stringify(msg.error)}`));
        else p.res(msg.result ?? {});
        return;
      }
      if (msg.method) {
        const handlers = [...(eventHandlers.get(msg.method) ?? [])];
        for (const handler of handlers) {
          try { handler(msg.params); } catch { /* ignore */ }
        }
      }
    });
    ws.on('error', (err) => { if (!opened) reject(new Error(`CDP connect failed: ${String(err?.message ?? err)}`)); });
    ws.on('close', () => {
      for (const p of pending.values()) p.rej(new Error('CDP closed'));
      pending.clear();
    });
  });
}

async function evaluate(cdp, expression) {
  const res = await cdp.send('Runtime.evaluate', { expression, returnByValue: true, awaitPromise: true });
  if (res.exceptionDetails) {
    throw new Error(`Runtime.evaluate exception: ${res.exceptionDetails.exception?.description ?? res.exceptionDetails.text ?? 'unknown'}`);
  }
  return res.result?.value;
}

const SNAPSHOT_EXPR = `(() => {
  const q = (selector) => document.querySelector(selector);
  const root = document.documentElement;
  const app = q('[data-testid="app"]');
  const canvas = q('[data-testid="board"]');
  let canvasInfo = null;
  if (canvas) {
    const rect = canvas.getBoundingClientRect();
    const ctx = canvas.getContext('2d');
    let hash = 0;
    let sample = null;
    if (ctx && canvas.width > 0 && canvas.height > 0) {
      try {
        const img = ctx.getImageData(0, 0, canvas.width, canvas.height);
        const data = img.data;
        sample = Array.from(data.slice(0, 3));
        const step = Math.max(4, Math.floor(data.length / 4096));
        for (let i = 0; i < data.length; i += step) {
          hash = (Math.imul(hash, 31) + data[i] + data[i + 1] * 3 + data[i + 2] * 7) >>> 0;
        }
      } catch (e) { hash = -1; }
    }
    canvasInfo = { width: canvas.width, height: canvas.height, cssWidth: Math.round(rect.width), cssHeight: Math.round(rect.height), hash, sample };
  }
  const switcher = q('[data-testid="theme-switcher"]');
  let storageDump = null;
  let localStorageTheme = null;
  try {
    storageDump = JSON.stringify(localStorage);
    localStorageTheme = localStorage.getItem('five.theme_id');
  } catch (e) { storageDump = 'ERROR'; }
  return {
    statusState: q('[data-testid="status"]')?.getAttribute('data-state') ?? null,
    appState: app?.getAttribute('data-app-state') ?? null,
    statusTitle: q('[data-testid="status-title"]')?.textContent ?? null,
    statusSub: q('[data-testid="status-sub"]')?.textContent ?? null,
    badge: q('[data-testid="status-badge"]')?.textContent ?? null,
    serverInfo: q('[data-testid="server-info"]')?.textContent ?? null,
    brandMark: q('[data-testid="brand-mark"]')?.textContent ?? null,
    rule: q('[data-testid="rule-info"]')?.textContent ?? null,
    geometry: q('[data-testid="geometry-info"]')?.textContent ?? null,
    moves: q('[data-testid="move-count"]')?.textContent ?? null,
    players: q('[data-testid="players-info"]')?.textContent ?? null,
    engine: q('[data-testid="engine-info"]')?.textContent ?? null,
    session: q('[data-testid="session-info"]')?.textContent ?? null,
    appSession: app?.getAttribute('data-session') ?? null,
    appStateVersion: app?.getAttribute('data-state-version') ?? null,
    theme: root.getAttribute('data-theme'),
    scheme: root.getAttribute('data-scheme'),
    appTheme: app?.getAttribute('data-theme') ?? null,
    currentTheme: q('[data-testid="current-theme"]')?.textContent ?? null,
    accent: getComputedStyle(root).getPropertyValue('--five-color-accent-primary').trim(),
    sidebarWidth: getComputedStyle(root).getPropertyValue('--five-space-sidebar-width').trim(),
    localStorageTheme,
    storageDump,
    themeOptions: switcher ? switcher.querySelectorAll('[role="radio"]').length : 0,
    checkedTheme: switcher?.querySelector('[aria-checked="true"]')?.getAttribute('data-theme-id') ?? null,
    boardHidden: q('[data-testid="board-frame"]')?.hidden ?? null,
    placeholderHidden: q('[data-testid="board-placeholder"]')?.hidden ?? null,
    canvas: canvasInfo,
    url: location.href,
    hash: location.hash,
    bodyText: document.body.innerText,
    title: document.title,
    readyState: document.readyState,
  };
})()`;

async function snapshot(cdp) {
  return evaluate(cdp, SNAPSHOT_EXPR);
}

async function waitForReady(cdp, timeoutMs = 25000) {
  const start = Date.now();
  let last = null;
  let lastError = null;
  while (Date.now() - start < timeoutMs) {
    try {
      last = await snapshot(cdp);
      if (last.statusState === 'ready' && last.boardHidden === false && last.canvas && last.canvas.width > 0 && last.canvas.hash !== 0) return last;
      if (last.statusState === 'error') {
        throw new Error(`app reached error state: title=${JSON.stringify(last.statusTitle)} sub=${JSON.stringify(last.statusSub)}`);
      }
    } catch (err) {
      if (/app reached error state/.test(String(err?.message))) throw err;
      lastError = err;
    }
    await sleep(100);
  }
  throw new Error(`timeout waiting for ready; last=${JSON.stringify(last)} lastError=${String(lastError?.message ?? '')}`);
}

async function waitForTheme(cdp, themeId, timeoutMs = 5000) {
  const start = Date.now();
  while (Date.now() - start < timeoutMs) {
    const s = await snapshot(cdp);
    if (s.theme === themeId && s.checkedTheme === themeId) return s;
    await sleep(40);
  }
  throw new Error(`theme did not switch to ${themeId}`);
}

async function waitForReloadReady(cdp, timeoutMs = 25000) {
  const start = Date.now();
  while (Date.now() - start < timeoutMs) {
    try {
      const s = await snapshot(cdp);
      if (s.statusState === 'ready' && s.boardHidden === false && s.readyState === 'complete' && s.canvas && s.canvas.width > 0 && s.canvas.hash !== 0) return s;
    } catch { /* execution context may be gone during reload */ }
    await sleep(100);
  }
  throw new Error('timeout waiting for ready after reload');
}

async function waitForErrorState(cdp, timeoutMs = 15000) {
  const start = Date.now();
  let last = null;
  while (Date.now() - start < timeoutMs) {
    try {
      last = await snapshot(cdp);
      if (last.readyState === 'complete' && last.appState === 'error' && last.statusState === 'error') return last;
    } catch { /* execution context may be gone during reload */ }
    await sleep(100);
  }
  throw new Error(`timeout waiting for error state; last=${JSON.stringify(last)}`);
}

async function readReloadButton(cdp) {
  return evaluate(cdp, `(() => {
    const e = document.querySelector('[data-testid="reload-button"]');
    if (!e) return null;
    const c = getComputedStyle(e);
    const b = e.getBoundingClientRect();
    return {
      text: (e.innerText || '').trim(), hidden: e.hidden, width: b.width, height: b.height,
      color: c.color, backgroundColor: c.backgroundColor, borderColor: c.borderColor,
      hovered: e.matches(':hover'), active: e.matches(':active'), focusVisible: e.matches(':focus-visible'),
    };
  })()`);
}

async function hoverReloadButton(cdp) {
  const rect = await evaluate(cdp, `(() => {
    const e = document.querySelector('[data-testid="reload-button"]');
    if (!e) return null;
    const b = e.getBoundingClientRect();
    return { x: b.x + b.width / 2, y: b.y + b.height / 2, width: b.width, height: b.height };
  })()`);
  assert(rect && rect.width > 0 && rect.height > 0, 'reload button has a visible hit area');
  await cdp.send('Input.dispatchMouseEvent', { type: 'mouseMoved', x: rect.x, y: rect.y });
  await sleep(150);
  return readReloadButton(cdp);
}

async function buttonWithForcedState(cdp, forcedPseudoClasses) {
  const doc = await cdp.send('DOM.getDocument', { depth: 0 });
  const found = await cdp.send('DOM.querySelector', { nodeId: doc.root.nodeId, selector: '[data-testid="reload-button"]' });
  assert(found.nodeId > 0, 'reload button DOM node found');
  await cdp.send('CSS.forcePseudoState', { nodeId: found.nodeId, forcedPseudoClasses });
  const style = await readReloadButton(cdp);
  await cdp.send('CSS.forcePseudoState', { nodeId: found.nodeId, forcedPseudoClasses: [] });
  return style;
}

function assert(condition, message) {
  if (!condition) throw new Error('ASSERT FAILED: ' + message);
}

function parseCssRgb(value) {
  const match = String(value ?? '').match(/rgba?\(\s*([\d.]+)\s*,\s*([\d.]+)\s*,\s*([\d.]+)/);
  return match ? [Number(match[1]), Number(match[2]), Number(match[3])] : null;
}

function contrastRatio(foreground, background) {
  const luminance = (rgb) => {
    const channels = rgb.map((v) => {
      const x = v / 255;
      return x <= 0.03928 ? x / 12.92 : ((x + 0.055) / 1.055) ** 2.4;
    });
    return 0.2126 * channels[0] + 0.7152 * channels[1] + 0.0722 * channels[2];
  };
  const l1 = luminance(foreground);
  const l2 = luminance(background);
  return (Math.max(l1, l2) + 0.05) / (Math.min(l1, l2) + 0.05);
}

function assertButtonContrast(style, label) {
  assert(style && style.width > 0 && style.height > 0, `${label}: reload button is visible`);
  const fg = parseCssRgb(style.color);
  const bg = parseCssRgb(style.backgroundColor);
  assert(fg && bg, `${label}: computed button colours are rgb (color=${style.color}, background=${style.backgroundColor})`);
  const ratio = contrastRatio(fg, bg);
  assert(ratio >= 4.5, `${label}: text contrast >= 4.5:1 (got ${ratio.toFixed(2)}; ${style.color} on ${style.backgroundColor})`);
  return ratio;
}

function readTheme(themeId) {
  const p = path.join(WEB_ROOT, 'src', 'theme', 'themes', `${themeId}.theme.v1.json`);
  return JSON.parse(fs.readFileSync(p, 'utf8'));
}

function writeShot(cdp, outDir, name) {
  return cdp.send('Page.captureScreenshot', { format: 'png', fromSurface: true }).then((res) => {
    const file = path.join(outDir, name);
    fs.writeFileSync(file, Buffer.from(res.data, 'base64'));
    return file;
  });
}

async function main() {
  let args;
  try { args = parseArgs(process.argv.slice(2)); } catch (err) { console.error('SMOKE ARG ERROR: ' + String(err?.message ?? err)); process.exit(2); }
  if (args.help) {
    console.log('Usage: npm run smoke [-- --out-dir <dir> --chrome <path> --width <n> --height <n>]');
    return;
  }
  const distDir = DEFAULT_DIST;
  if (!fs.existsSync(path.join(distDir, 'index.html'))) {
    console.error('SMOKE FAIL: dist/index.html missing; run `npm run build` first');
    process.exit(1);
  }
  const chromePath = findChrome(args.chrome);
  fs.mkdirSync(args.outDir, { recursive: true });
  const themeA = readTheme('a-ink');
  const themeB = readTheme('b-studio');
  const themeC = readTheme('c-instrument');

  const logs = [];
  const logger = {
    log: (...a) => logs.push(a.join(' ')),
    warn: (...a) => logs.push(a.join(' ')),
    error: (...a) => logs.push(a.join(' ')),
  };
  const gateway = await startGateway({ distDir, openBrowser: false, logger });
  let chrome = null;
  let cdp = null;
  let profileDir = null;
  let chromeStderr = '';
  let exitCode = 0;
  const consoleErrors = [];
  try {
    profileDir = fs.mkdtempSync(path.join(os.tmpdir(), 'five-smoke-'));
    const chromeArgs = [
      '--headless=new',
      '--disable-gpu',
      '--no-first-run',
      '--no-default-browser-check',
      '--disable-extensions',
      '--disable-background-networking',
      '--disable-sync',
      '--disable-component-update',
      '--metrics-recording-only',
      '--mute-audio',
      '--hide-scrollbars',
      `--window-size=${args.width},${args.height}`,
      '--force-device-scale-factor=1',
      '--remote-debugging-port=0',
      `--user-data-dir=${profileDir}`,
      'about:blank',
    ];
    chrome = spawn(chromePath, chromeArgs, { stdio: ['ignore', 'ignore', 'pipe'], windowsHide: true });
    chrome.stderr.on('data', (chunk) => { chromeStderr = (chromeStderr + String(chunk)).slice(-4000); });
    chrome.on('error', (err) => { chromeStderr += `\nspawn error: ${String(err?.message ?? err)}`; });
    const debugPort = await waitForDevToolsPort(profileDir);
    let targets = null;
    for (let i = 0; i < 50; i += 1) {
      try {
        const res = await fetch(`http://127.0.0.1:${debugPort}/json/list`);
        targets = await res.json();
        if (Array.isArray(targets) && targets.some((t) => t.type === 'page')) break;
      } catch { /* chrome not ready */ }
      await sleep(100);
    }
    assert(Array.isArray(targets), 'CDP /json/list targets');
    const pageTarget = targets.find((t) => t.type === 'page');
    assert(pageTarget && pageTarget.webSocketDebuggerUrl, 'page target with webSocketDebuggerUrl');
    cdp = await connectCdp(pageTarget.webSocketDebuggerUrl);
    cdp.on('Runtime.exceptionThrown', (params) => {
      const d = params?.exceptionDetails;
      consoleErrors.push(`exception: ${d?.exception?.description ?? d?.text ?? 'unknown'}`);
    });
    cdp.on('Log.entryAdded', (params) => {
      const e = params?.entry;
      if (e && e.level === 'error') consoleErrors.push(`log: ${e.source ?? ''} ${e.text ?? ''} ${e.url ?? ''}`.trim());
    });
    await cdp.send('Page.enable');
    await cdp.send('Runtime.enable');
    try { await cdp.send('Log.enable'); } catch { /* optional domain */ }
    await cdp.send('Emulation.setDeviceMetricsOverride', { width: args.width, height: args.height, deviceScaleFactor: 1, mobile: false });

    const loaded = cdp.waitEvent('Page.loadEventFired', 20000);
    await cdp.send('Page.navigate', { url: gateway.browserUrl });
    await loaded.catch(() => {});
    const initial = await waitForReady(cdp);
    assert(initial.theme === 'a-ink', `initial theme is a-ink (got ${initial.theme})`);
    assert(initial.title === 'five · 五子棋', `static document title (got ${JSON.stringify(initial.title)})`);
    assert(initial.brandMark === '五', `brand mark glyph for A (got ${JSON.stringify(initial.brandMark)})`);
    assert(initial.scheme === 'light', 'initial scheme light');
    assert(initial.checkedTheme === 'a-ink', 'a-ink checked in switcher');
    assert(initial.themeOptions === 3, 'three built-in theme options');
    assert(initial.accent === themeA.tokens.color.accent.primary, `A accent CSS var (${initial.accent})`);
    assert(initial.sidebarWidth === `${themeA.tokens.spacing.sidebarWidth}px`, `A sidebar width CSS var (${initial.sidebarWidth})`);
    assert(initial.statusTitle === '轮到你落子', `ready title (got ${JSON.stringify(initial.statusTitle)})`);
    assert(initial.boardHidden === false && initial.placeholderHidden === true, 'board visible, placeholder hidden');
    assert(initial.canvas && initial.canvas.width > 100 && initial.canvas.height > 100, 'Canvas backing store has size');
    assert(initial.canvas.hash !== 0, 'Canvas has non-empty pixels');
    assert(initial.geometry.includes('15 × 15'), `geometry info from state (${initial.geometry})`);
    assert(initial.rule.includes('Freestyle Gomoku'), `rule info from state (${initial.rule})`);
    assert(initial.moves === '0', `move count from state (${initial.moves})`);
    assert(initial.players.includes('黑 人类') && initial.players.includes('白 AI'), `players info from state (${initial.players})`);
    assert(initial.engine.includes('Classic MCTS'), `engine info from hello (${initial.engine})`);
    assert(initial.serverInfo.includes('five'), `server info from hello (${initial.serverInfo})`);
    assert(initial.appState === 'ready' && initial.statusState === 'ready', 'app/status state ready');
    assert(initial.session && initial.appSession, 'session info from state');
    assert(initial.hash === '' && initial.url === `${gateway.origin}/`, 'bootstrap token fragment stripped from URL');
    assert(!initial.url.includes(gateway.token) && !initial.bodyText.includes(gateway.token) && !initial.storageDump.includes(gateway.token), 'token absent from URL/UI/localStorage');
    assert(!initial.hash.includes('five-token'), 'no token fragment in page hash');
    const shotA = await writeShot(cdp, args.outDir, 'm0m2-a-ink.png');

    // ---- theme switch B ----
    await evaluate(cdp, `document.querySelector('[data-testid="theme-option-b-studio"]').click()`);
    await waitForTheme(cdp, 'b-studio');
    await sleep(150);
    const b = await snapshot(cdp);
    assert(b.accent === themeB.tokens.color.accent.primary, `B accent (${b.accent})`);
    assert(b.sidebarWidth === `${themeB.tokens.spacing.sidebarWidth}px`, `B sidebar width (${b.sidebarWidth})`);
    assert(b.localStorageTheme === 'b-studio', `B persisted (${b.localStorageTheme})`);
    assert(b.appSession === initial.appSession && b.appStateVersion === initial.appStateVersion, 'theme switch B leaves session/version unchanged');
    assert(b.canvas.hash !== initial.canvas.hash, 'Canvas pixels change for B');
    assert(b.title === initial.title, `theme switch to B keeps document.title (got ${JSON.stringify(b.title)})`);
    assert(b.brandMark === '5', `brand mark glyph for B (got ${JSON.stringify(b.brandMark)})`);
    assert(!b.bodyText.includes(gateway.token) && !b.storageDump.includes(gateway.token), 'token absent after B switch');
    const shotB = await writeShot(cdp, args.outDir, 'm0m2-b-studio.png');

    // ---- theme switch C ----
    await evaluate(cdp, `document.querySelector('[data-testid="theme-option-c-instrument"]').click()`);
    await waitForTheme(cdp, 'c-instrument');
    await sleep(150);
    const c = await snapshot(cdp);
    assert(c.accent === themeC.tokens.color.accent.primary, `C accent (${c.accent})`);
    assert(c.sidebarWidth === `${themeC.tokens.spacing.sidebarWidth}px`, `C sidebar width (${c.sidebarWidth})`);
    assert(c.scheme === 'dark', 'C data-scheme dark');
    assert(c.localStorageTheme === 'c-instrument', `C persisted (${c.localStorageTheme})`);
    assert(c.appSession === initial.appSession && c.appStateVersion === initial.appStateVersion, 'theme switch C leaves session/version unchanged');
    assert(c.canvas.hash !== initial.canvas.hash && c.canvas.hash !== b.canvas.hash, 'Canvas pixels differ for A/B/C');
    assert(c.title === initial.title, `theme switch to C keeps document.title (got ${JSON.stringify(c.title)})`);
    assert(c.brandMark === '5', `brand mark glyph for C (got ${JSON.stringify(c.brandMark)})`);
    assert(!c.bodyText.includes(gateway.token) && !c.storageDump.includes(gateway.token), 'token absent after C switch');
    const shotC = await writeShot(cdp, args.outDir, 'm0m2-c-instrument.png');

    // ---- reload: HttpOnly session cookie reconnects, theme C persists & reconnects with new sidecar ----
    const loadedAgain = cdp.waitEvent('Page.loadEventFired', 20000);
    await cdp.send('Page.reload', { ignoreCache: true });
    await loadedAgain.catch(() => {});
    const reloaded = await waitForReloadReady(cdp);
    assert(reloaded.theme === 'c-instrument', `persisted theme after reload (${reloaded.theme})`);
    assert(reloaded.title === initial.title, `reload keeps document.title (got ${JSON.stringify(reloaded.title)})`);
    assert(reloaded.brandMark === '5', `reload keeps C brand mark glyph (got ${JSON.stringify(reloaded.brandMark)})`);
    assert(reloaded.localStorageTheme === 'c-instrument', 'localStorage still c-instrument after reload');
    assert(reloaded.scheme === 'dark' && reloaded.accent === themeC.tokens.color.accent.primary, 'C theme variables reapplied after reload');
    assert(reloaded.checkedTheme === 'c-instrument', 'C checked after reload');
    assert(reloaded.statusState === 'ready' && reloaded.canvas && reloaded.canvas.hash !== 0, 'reload reconnects and draws board');
    assert(reloaded.hash === '' && reloaded.url === `${gateway.origin}/`, 'reloaded URL is clean (cookie reconnection, no token in URL)');
    assert(!reloaded.url.includes(gateway.token) && !reloaded.bodyText.includes(gateway.token) && !reloaded.storageDump.includes(gateway.token), 'token absent after reload');

    assert(consoleErrors.length === 0, `browser console errors: ${JSON.stringify(consoleErrors.slice(0, 5))}`);
    assert(!logs.join('\n').includes(gateway.token), 'gateway logs contain no bootstrap token');
    assert(!logs.join('\n').includes('five-token='), 'gateway logs contain no bootstrap URL');

    // ---- intentional authorization failure: no token and no session cookie -> error view ----
    // This reproduces the error state whose secondary button used to lose its label on hover in B.
    const normalConsoleErrors = consoleErrors.length;
    await cdp.send('Network.enable');
    await cdp.send('Network.clearBrowserCookies');
    await cdp.send('DOM.enable');
    await cdp.send('CSS.enable');
    let errorLoaded = cdp.waitEvent('Page.loadEventFired', 20000);
    await cdp.send('Page.navigate', { url: `${gateway.origin}/` });
    await errorLoaded.catch(() => {});
    await waitForErrorState(cdp);
    const readability = [];
    for (const themeId of ['c-instrument', 'b-studio', 'a-ink']) {
      if (themeId !== 'c-instrument') {
        await evaluate(cdp, `localStorage.setItem('five.theme_id', ${JSON.stringify(themeId)})`);
        errorLoaded = cdp.waitEvent('Page.loadEventFired', 20000);
        await cdp.send('Page.reload', { ignoreCache: true });
        await errorLoaded.catch(() => {});
      }
      const errorState = await waitForErrorState(cdp);
      assert(errorState.theme === themeId, `error-state theme is ${themeId} (got ${errorState.theme})`);
      assert(errorState.statusTitle === '无法连接本机引擎', `error-state title (got ${JSON.stringify(errorState.statusTitle)})`);
      assert(errorState.serverInfo === '未连接', `${themeId}: error-state topbar pill reflects disconnection (got ${JSON.stringify(errorState.serverInfo)})`);
      assert(errorState.brandMark === (themeId === 'a-ink' ? '五' : '5'), `${themeId}: brand mark glyph in error view (got ${JSON.stringify(errorState.brandMark)})`);
      const base = await readReloadButton(cdp);
      assert(base && base.width > 0 && base.height > 0 && base.hidden === false, `${themeId}: reload button is visible in the error view`);
      const hovered = await hoverReloadButton(cdp);
      assert(hovered && hovered.hovered === true, `${themeId}: reload button hover state is active`);
      const hoverRatio = assertButtonContrast(hovered, `${themeId} hover`);
      const active = await buttonWithForcedState(cdp, ['active']);
      const activeRatio = assertButtonContrast(active, `${themeId} active`);
      const focus = await buttonWithForcedState(cdp, ['focus-visible']);
      const focusRatio = assertButtonContrast(focus, `${themeId} focus-visible`);
      readability.push({ themeId, hover: hoverRatio, active: activeRatio, focus: focusRatio });
    }

    console.log(`SMOKE chrome=${chromePath}`);
    console.log(`SMOKE gateway=${gateway.origin}/ (bound=${gateway.host}, ephemeral port)`);
    console.log(`SMOKE initial theme=${initial.theme} status=${initial.statusState} title=${initial.statusTitle} brand=${initial.brandMark} session=${initial.appSession} stateVersion=${initial.appStateVersion} canvas=${initial.canvas.width}x${initial.canvas.height}`);
    console.log(`SMOKE brandMark A=${initial.brandMark} B=${b.brandMark} C=${c.brandMark} documentTitle=${JSON.stringify(c.title)}`);
    console.log(`SMOKE theme b-studio accent=${b.accent} sidebar=${b.sidebarWidth} canvasHash=${b.canvas.hash} sessionUnchanged=true`);
    console.log(`SMOKE theme c-instrument accent=${c.accent} sidebar=${c.sidebarWidth} scheme=${c.scheme} canvasHash=${c.canvas.hash} sessionUnchanged=true`);
    console.log(`SMOKE reload theme=${reloaded.theme} status=${reloaded.statusState} cleanUrl=true cookieReconnect=true`);
    console.log(`SMOKE consoleErrors=${normalConsoleErrors} (normal flow) tokenLeaks=0`);
    console.log('SMOKE errorStatePill=未连接 observedIn=3-skins');
    console.log(`SMOKE buttonReadability=${readability.map((r) => `${r.themeId}[hover=${r.hover.toFixed(2)},active=${r.active.toFixed(2)},focus=${r.focus.toFixed(2)}]`).join(' ')}`);
    console.log(`SMOKE screenshots=${[shotA, shotB, shotC].join(' | ')}`);
    console.log('SMOKE PASS');
  } catch (err) {
    exitCode = 1;
    console.error('SMOKE FAIL: ' + String(err?.stack ?? err));
    if (cdp) {
      try { const s = await snapshot(cdp); console.error('SMOKE last snapshot: ' + JSON.stringify({ state: s.statusState, title: s.statusTitle, sub: s.statusSub, theme: s.theme, url: s.url })); } catch { /* ignore */ }
    }
    if (chromeStderr.trim()) console.error('SMOKE chrome stderr tail: ' + chromeStderr.trim().slice(-1200));
    if (logs.length) console.error('SMOKE gateway logs tail: ' + logs.slice(-8).join(' | '));
    if (consoleErrors.length) console.error('SMOKE browser errors: ' + JSON.stringify(consoleErrors.slice(0, 8)));
  } finally {
    try { cdp?.close(); } catch { /* ignore */ }
    if (chrome) {
      try { chrome.kill(); } catch { /* ignore */ }
      await sleep(300);
    }
    try { await gateway.close(); } catch { /* ignore */ }
    if (profileDir) {
      try { fs.rmSync(profileDir, { recursive: true, force: true, maxRetries: 5, retryDelay: 200 }); } catch { /* best effort */ }
    }
  }
  process.exit(exitCode);
}

void main();
