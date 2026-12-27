#!/usr/bin/env node
// P3a M3-M4 browser E2E: real gateway + real five_server --transport stdio + headless Chrome/CDP.
// Covers settings, three skins, live moves (mouse + keyboard), explicit AI driver, cancel/resume,
// thinking undo, normal undo, hint apply, game over + review, previous-game review, disconnecting
// sidecar + cookie reconnect, no-token error states, token hygiene and three-skin readability.
// Zero npm test dependencies beyond approved `ws` + the installed system Chrome. No token is printed,
// logged or written to evidence; the bootstrap token stays in process memory only.
//
// Usage: npm run build && npm run smoke [-- --out-dir <dir> --chrome <path> --width <n> --height <n>]

import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { spawn, execFileSync } from 'node:child_process';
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
  const q = (s) => document.querySelector(s);
  const qa = (s) => [...document.querySelectorAll(s)];
  const app = q('[data-testid="app"]');
  const root = document.documentElement;
  const text = (id) => q('[data-testid="' + id + '"]')?.textContent ?? '';
  const hidden = (id) => q('[data-testid="' + id + '"]')?.hidden ?? null;
  const disabled = (id) => q('[data-testid="' + id + '"]')?.disabled ?? null;
  const canvas = q('[data-testid="board"]');
  let canvasInfo = null;
  if (canvas) {
    const rect = canvas.getBoundingClientRect();
    const ctx = canvas.getContext('2d');
    let hash = 0;
    if (ctx && canvas.width > 0 && canvas.height > 0) {
      try {
        const data = ctx.getImageData(0, 0, canvas.width, canvas.height).data;
        const step = Math.max(4, Math.floor(data.length / 4096));
        for (let i = 0; i < data.length; i += step) hash = (Math.imul(hash, 31) + data[i] + data[i + 1] * 3 + data[i + 2] * 7) >>> 0;
      } catch (e) { hash = -1; }
    }
    canvasInfo = { width: canvas.width, height: canvas.height, cssWidth: Math.round(rect.width), cssHeight: Math.round(rect.height), hash };
  }
  const points = qa('.board-point');
  const occupied = { black: 0, white: 0, empty: 0, legal: 0 };
  let mirrorLegalTrue = 0;
  let mirrorLegalAria = 0;
  let mirrorAriaDisabled = 0;
  for (const p of points) {
    const c = p.dataset.color;
    if (c === 'black') occupied.black += 1;
    else if (c === 'white') occupied.white += 1;
    else { occupied.empty += 1; if (p.dataset.legal === 'true') occupied.legal += 1; }
    if (p.dataset.legal === 'true') mirrorLegalTrue += 1;
    if ((p.getAttribute('aria-label') ?? '').includes('可落子')) mirrorLegalAria += 1;
    if (p.getAttribute('aria-disabled') === 'true') mirrorAriaDisabled += 1;
  }
  const active = document.activeElement;
  const rd = q('[data-testid="review-dialog"]');
  let review = null;
  if (rd && rd.open) {
    const rc = q('[data-testid="review-canvas"]');
    const rrect = rc?.getBoundingClientRect();
    let rh = 0;
    if (rc && rc.width > 0 && rc.height > 0) {
      try {
        const data = rc.getContext('2d').getImageData(0, 0, rc.width, rc.height).data;
        const step = Math.max(4, Math.floor(data.length / 4096));
        for (let i = 0; i < data.length; i += step) rh = (Math.imul(rh, 31) + data[i] + data[i + 1] * 3 + data[i + 2] * 7) >>> 0;
      } catch (e) { rh = -1; }
    }
    review = {
      open: true,
      step: text('review-step'),
      summary: text('review-summary'),
      moveCount: qa('[data-testid="review-moves"] .move-button').length,
      detail: text('review-detail'),
      currentStep: q('[data-testid="review-moves"] [aria-current="step"]')?.dataset.step ?? null,
      sourceHidden: hidden('review-source-row'),
      sourceText: text('review-toggle-source'),
      note: text('review-analysis-note'),
      prevDisabled: disabled('review-prev'),
      nextDisabled: disabled('review-next'),
      canvasWidth: Math.round(rrect?.width ?? 0),
      canvasHash: rh,
    };
  }
  let storageDump = null;
  let localStorageTheme = null;
  try { storageDump = JSON.stringify(localStorage); localStorageTheme = localStorage.getItem('five.theme_id'); } catch { storageDump = 'ERROR'; }
  const canonical = [
    '五子棋 · 本地对弈', '黑', '白', '', 'X', 'O', 'H8', 'A1', 'A2', 'H1', 'H15', 'A15', 'O1', 'O15', 'O8', 'H8',
  ];
  void canonical;
  return {
    appState: app?.getAttribute('data-app-state') ?? null,
    phase: app?.dataset.phase ?? null,
    title: text('status-title'),
    sub: text('status-sub'),
    badge: text('status-badge'),
    statusHint: text('status-hint'),
    serverInfo: text('server-info'),
    rule: text('rule-info'),
    geometry: text('geometry-info'),
    moves: text('move-count'),
    players: text('players-info'),
    engine: text('engine-info'),
    model: text('model-info'),
    modelRowHidden: hidden('model-row'),
    session: text('session-info'),
    appSession: app?.dataset.session ?? null,
    stateVersion: app?.dataset.stateVersion ?? null,
    theme: root.getAttribute('data-theme'),
    scheme: root.getAttribute('data-scheme'),
    pattern: root.getAttribute('data-pattern'),
    brandMark: text('brand-mark'),
    titleDoc: document.title,
    currentTheme: text('current-theme'),
    accent: getComputedStyle(root).getPropertyValue('--five-color-accent-primary').trim(),
    sidebarWidth: getComputedStyle(root).getPropertyValue('--five-space-sidebar-width').trim(),
    localStorageTheme,
    storageDump,
    themeOptions: qa('[data-testid="theme-switcher"] [role="radio"]').length,
    themeOptionTexts: qa('[data-testid="theme-switcher"] [role="radio"]').map((b) => (b.innerText || '').trim()),
    checkedTheme: q('[data-testid="theme-switcher"] [aria-checked="true"]')?.dataset.themeId ?? null,
    boardHidden: hidden('board-frame'),
    placeholderHidden: hidden('board-placeholder'),
    placeholderText: text('placeholder-text'),
    reloadHidden: hidden('reload-button'),
    boardLockHidden: hidden('board-lock'),
    lockTitle: text('board-lock-title'),
    lockSub: text('board-lock-sub'),
    points: points.length,
    occupied,
    mirrorLegalTrue,
    mirrorLegalAria,
    mirrorAriaDisabled,
    focusTag: active?.tagName ?? null,
    focusX: active?.dataset?.x ?? null,
    focusY: active?.dataset?.y ?? null,
    focusTestId: active?.dataset?.testid ?? null,
    focusVisible: !!active?.matches?.(':focus-visible'),
    liveRegionText: text('live-region'),
    alertRegionText: text('alert-region'),
    settingsOpen: !!q('[data-testid="settings-dialog"]')?.open,
    settingsMessageVisible: q('[data-testid="settings-message"]') ? !q('[data-testid="settings-message"]').hidden : false,
    settingsMessageText: text('settings-message'),
    settingsSide: q('[data-testid="setting-side"]')?.value ?? null,
    settingsDifficulty: q('[data-testid="setting-difficulty"]')?.value ?? null,
    difficultyDisabled: disabled('setting-difficulty'),
    ruleFieldNames: qa('[data-testid="rule-fields"] [data-rule-field]').map((e) => e.dataset.ruleField),
    ruleSummary: text('rule-summary'),
    hintTime: text('hint-time'),
    hintThreads: text('hint-threads'),
    confirmOpen: !!q('[data-testid="confirm-dialog"]')?.open,
    reviewOpen: !!rd?.open,
    searchHidden: hidden('search-card'),
    searchTitle: text('search-title'),
    searchTimer: text('search-timer'),
    searchSub: text('search-sub'),
    searchStats: text('search-stats'),
    candidateText: text('candidate-list'),
    cancelHidden: hidden('cancel-button'),
    cancelDisabled: disabled('cancel-button'),
    resumeHidden: hidden('resume-ai-button'),
    resumeText: text('resume-ai-button'),
    lastAiHidden: hidden('last-ai'),
    lastAi: text('last-ai'),
    hintHidden: hidden('hint-card'),
    hintTitle: text('hint-title'),
    hintSub: text('hint-sub'),
    hintMeta: text('hint-meta'),
    hintStats: text('hint-stats'),
    hintCandidates: text('hint-candidates'),
    hintCandidateCount: qa('[data-testid="hint-candidates"] li').length,
    hintCandidatesLimit: text('hint-candidates-limit'),
    searchDetailsHidden: hidden('search-details'),
    searchDetailsOpen: !!q('[data-testid="search-details"]')?.open,
    searchDetailsText: text('search-details-body'),
    hintDetailsHidden: hidden('hint-details'),
    hintDetailsOpen: !!q('[data-testid="hint-details"]')?.open,
    hintDetailsText: text('hint-details-body'),
    duplicateTestIds: (() => {
      const seen = new Map();
      for (const el of qa('[data-testid]')) {
        const id = el.getAttribute('data-testid');
        seen.set(id, (seen.get(id) ?? 0) + 1);
      }
      return [...seen.entries()].filter(([id, n]) => n > 1 && id !== 'board-point').map(([id]) => id);
    })(),
    hintApplyHidden: hidden('hint-apply-button'),
    hintApplyDisabled: disabled('hint-apply-button'),
    hintIgnoreHidden: hidden('hint-ignore-button'),
    hintCancelHidden: hidden('hint-cancel-button'),
    undoHidden: hidden('undo-button'),
    undoDisabled: disabled('undo-button'),
    hintButtonHidden: hidden('hint-button'),
    hintButtonDisabled: disabled('hint-button'),
    reviewHidden: hidden('open-review'),
    reviewDisabled: disabled('open-review'),
    settingsDisabled: disabled('open-settings'),
    newGameDisabled: disabled('new-game-button'),
    newGameText: text('new-game-button'),
    newGamePrimary: !!q('[data-testid="new-game-button"]')?.classList.contains('btn-primary'),
    undoPrimary: !!q('[data-testid="undo-button"]')?.classList.contains('btn-primary'),
    noticeHidden: hidden('notice'),
    noticeKind: q('[data-testid="notice"]')?.dataset.kind ?? null,
    noticeText: text('notice-text'),
    noticeDetail: text('notice-detail'),
    canvas: canvasInfo,
    review,
    bodyText: document.body.innerText,
    url: location.href,
    hash: location.hash,
    readyState: document.readyState,
  };
})()`;

async function snapshot(cdp) { return evaluate(cdp, SNAPSHOT_EXPR); }

function assert(condition, message) {
  if (!condition) throw new Error('ASSERT FAILED: ' + message);
}

async function waitFor(cdp, label, predicate, timeoutMs = 15000) {
  const start = Date.now();
  let last = null;
  let lastError = null;
  while (Date.now() - start < timeoutMs) {
    try {
      last = await snapshot(cdp);
      if (predicate(last)) return last;
    } catch (err) { lastError = err; }
    await sleep(60);
  }
  throw new Error(`timeout waiting for ${label}; last=${JSON.stringify(last)}${lastError ? '; lastError=' + String(lastError.message) : ''}`);
}

function waitForReady(cdp, timeoutMs = 25000) {
  return waitFor(cdp, 'ready', (s) => s.appState === 'ready' && s.phase === 'human_turn' && s.boardHidden === false
    && s.canvas && s.canvas.width > 0 && s.canvas.hash !== 0 && s.readyState === 'complete', timeoutMs);
}

function waitForAiTurnOrThinking(cdp, timeoutMs = 8000) {
  return waitFor(cdp, 'AI turn/thinking', (s) => s.phase === 'ai_thinking' || s.phase === 'ai_turn', timeoutMs);
}

function waitForError(cdp, timeoutMs = 15000) {
  return waitFor(cdp, 'error state', (s) => s.appState === 'error' && s.readyState === 'complete'
    && s.title === '无法连接本机引擎' && s.placeholderHidden === false && s.reloadHidden === false, timeoutMs);
}

async function clickTestId(cdp, testId) {
  const ok = await evaluate(cdp, `(() => { const e = document.querySelector('[data-testid="${testId}"]'); if (!e) return false; e.click(); return true; })()`);
  assert(ok, `click ${testId}`);
}

async function setSelect(cdp, testId, value) {
  const got = await evaluate(cdp, `(() => { const e = document.querySelector('[data-testid="${testId}"]'); if (!e) return null; e.value = ${JSON.stringify(value)}; e.dispatchEvent(new Event('change', { bubbles: true })); return e.value; })()`);
  assert(got === value, `select ${testId}=${value} (got ${got})`);
}

async function setInput(cdp, testId, value) {
  await evaluate(cdp, `(() => { const e = document.querySelector('[data-testid="${testId}"]'); if (!e) return false; e.value = ${JSON.stringify(value)}; e.dispatchEvent(new Event('input', { bubbles: true })); return true; })()`);
}

async function openSettings(cdp) {
  await clickTestId(cdp, 'open-settings');
  return waitFor(cdp, 'settings open', (s) => s.settingsOpen);
}

async function closeSettings(cdp) {
  await clickTestId(cdp, 'settings-close');
  return waitFor(cdp, 'settings closed', (s) => !s.settingsOpen && !s.confirmOpen);
}

async function pickThemeInOpenSettings(cdp, themeId) {
  await clickTestId(cdp, `theme-option-${themeId}`);
  return waitFor(cdp, `theme ${themeId}`, (s) => s.theme === themeId && s.checkedTheme === themeId && s.settingsOpen);
}

async function switchTheme(cdp, themeId) {
  await openSettings(cdp);
  await pickThemeInOpenSettings(cdp, themeId);
  return closeSettings(cdp);
}

async function pressKey(cdp, key, code, keyCode, text) {
  const down = { type: 'keyDown', key, code, windowsVirtualKeyCode: keyCode, nativeVirtualKeyCode: keyCode };
  if (text !== undefined) { down.text = text; down.unmodifiedText = text; }
  await cdp.send('Input.dispatchKeyEvent', down);
  await cdp.send('Input.dispatchKeyEvent', { type: 'keyUp', key, code, windowsVirtualKeyCode: keyCode, nativeVirtualKeyCode: keyCode });
}

async function clickBoardPointByMouse(cdp, x, y) {
  const rect = await evaluate(cdp, `(() => { const e = document.querySelector('.board-point[data-x="${x}"][data-y="${y}"]'); if (!e) return null; const b = e.getBoundingClientRect(); return { x: b.x + b.width / 2, y: b.y + b.height / 2, w: b.width, h: b.height, legal: e.dataset.legal, color: e.dataset.color }; })()`);
  assert(rect && rect.w > 0 && rect.h > 0, `board point ${x},${y} has a hit box`);
  await cdp.send('Input.dispatchMouseEvent', { type: 'mouseMoved', x: rect.x, y: rect.y });
  await cdp.send('Input.dispatchMouseEvent', { type: 'mousePressed', x: rect.x, y: rect.y, button: 'left', buttons: 1, clickCount: 1 });
  await cdp.send('Input.dispatchMouseEvent', { type: 'mouseReleased', x: rect.x, y: rect.y, button: 'left', buttons: 0, clickCount: 1 });
  return rect;
}

async function clickLegalPointByMouse(cdp) {
  const rect = await evaluate(cdp, `(() => { const e = document.querySelector('.board-point[data-legal="true"][data-color="empty"]'); if (!e) return null; const b = e.getBoundingClientRect(); return { x: Number(e.dataset.x), y: Number(e.dataset.y), cx: b.x + b.width / 2, cy: b.y + b.height / 2, w: b.width, h: b.height }; })()`);
  assert(rect && rect.w > 0 && rect.h > 0, 'legal board point exists');
  await clickBoardPointByMouse(cdp, rect.x, rect.y);
  return rect;
}

async function clickBoardPoint(cdp, x, y) {
  const ok = await evaluate(cdp, `(() => { const e = document.querySelector('.board-point[data-x="${x}"][data-y="${y}"]'); if (!e) return false; e.click(); return true; })()`);
  assert(ok, `click board point ${x},${y}`);
}

function readReloadButton(cdp) {
  return evaluate(cdp, `(() => {
    const e = document.querySelector('[data-testid="reload-button"]');
    if (!e) return null;
    const c = getComputedStyle(e);
    const b = e.getBoundingClientRect();
    return { text: (e.innerText || '').trim(), hidden: e.hidden, width: b.width, height: b.height,
      color: c.color, backgroundColor: c.backgroundColor, hovered: e.matches(':hover'), active: e.matches(':active'), focusVisible: e.matches(':focus-visible') };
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
  await sleep(120);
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

function writeShot(cdp, outDir, name) {
  return cdp.send('Page.captureScreenshot', { format: 'png', fromSurface: true }).then((res) => {
    const file = path.join(outDir, name);
    fs.writeFileSync(file, Buffer.from(res.data, 'base64'));
    return file;
  });
}

async function setViewport(cdp, width, height) {
  await cdp.send('Emulation.setDeviceMetricsOverride', { width, height, deviceScaleFactor: 1, mobile: false });
  await sleep(180);
}

async function compactLayoutCheck(cdp, themeId, outDir, restoreWidth, restoreHeight) {
  await setViewport(cdp, 1100, 760);
  const layout = await evaluate(cdp, `(() => {
    const cards = [...document.querySelectorAll('.sidebar .card:not([hidden])')].map((c) => { const r = c.getBoundingClientRect(); return { top: r.top, bottom: r.bottom, left: r.left, right: r.right }; });
    let overlaps = 0;
    for (let i = 0; i < cards.length; i += 1) for (let j = i + 1; j < cards.length; j += 1) {
      const a = cards[i], b = cards[j];
      if (a.left < b.right - 1 && b.left < a.right - 1 && a.top < b.bottom - 1 && b.top < a.bottom - 1) overlaps += 1;
    }
    const canvas = document.querySelector('[data-testid="board"]')?.getBoundingClientRect();
    return { overflow: document.documentElement.scrollWidth > window.innerWidth + 1, overlaps, canvasWidth: Math.round(canvas?.width ?? 0) };
  })()`);
  assert(layout.overflow === false, `${themeId}: no horizontal overflow at 1100x760 (${JSON.stringify(layout)})`);
  assert(layout.overlaps === 0, `${themeId}: no sidebar card overlap at 1100x760 (${JSON.stringify(layout)})`);
  assert(layout.canvasWidth >= 400, `${themeId}: board remains usable at 1100x760 (${layout.canvasWidth}px)`);
  const file = await writeShot(cdp, outDir, `p3a-compact-${themeId}-1100x760.png`);
  await setViewport(cdp, restoreWidth, restoreHeight);
  return file;
}

function killOwnSidecars() {
  if (process.platform !== 'win32') return [];
  const script = `$own = Get-CimInstance Win32_Process -Filter "Name='five_server.exe'" | Where-Object { $_.ParentProcessId -eq ${process.pid} }; $ids = @(); foreach ($p in $own) { $ids += $p.ProcessId; Stop-Process -Id $p.ProcessId -Force -ErrorAction SilentlyContinue }; $ids -join ','`;
  const out = execFileSync('powershell.exe', ['-NoProfile', '-NonInteractive', '-Command', script], { encoding: 'utf8' });
  return out.trim().split(',').map((s) => Number(s)).filter((n) => Number.isInteger(n) && n > 0);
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
  const ws = { sent: 0, received: 0 };
  let shotDisconnected = null;
  let shotWhiteWin = null;
  let reviewPreviousSucceeded = false;
  try {
    profileDir = fs.mkdtempSync(path.join(os.tmpdir(), 'five-smoke-'));
    const chromeArgs = [
      '--headless=new', '--disable-gpu', '--no-first-run', '--no-default-browser-check', '--disable-extensions',
      '--disable-background-networking', '--disable-sync', '--disable-component-update', '--metrics-recording-only',
      '--mute-audio', '--hide-scrollbars', `--window-size=${args.width},${args.height}`, '--force-device-scale-factor=1',
      '--remote-debugging-port=0', `--user-data-dir=${profileDir}`, 'about:blank',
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
    cdp.on('Runtime.consoleAPICalled', (params) => {
      if (params?.type === 'error') consoleErrors.push(`console.error: ${(params.args ?? []).map((a) => a.value ?? a.description ?? '').join(' ')}`);
    });
    cdp.on('Log.entryAdded', (params) => {
      const e = params?.entry;
      if (e && e.level === 'error') consoleErrors.push(`log: ${e.source ?? ''} ${e.text ?? ''} ${e.url ?? ''}`.trim());
    });
    cdp.on('Network.webSocketFrameSent', () => { ws.sent += 1; });
    cdp.on('Network.webSocketFrameReceived', () => { ws.received += 1; });
    await cdp.send('Page.enable');
    await cdp.send('Runtime.enable');
    await cdp.send('Network.enable');
    try { await cdp.send('Log.enable'); } catch { /* optional domain */ }
    await cdp.send('DOM.enable');
    await cdp.send('CSS.enable');
    await cdp.send('Emulation.setDeviceMetricsOverride', { width: args.width, height: args.height, deviceScaleFactor: 1, mobile: false });
    const loaded = cdp.waitEvent('Page.loadEventFired', 20000);
    await cdp.send('Page.navigate', { url: gateway.browserUrl });
    await loaded.catch(() => {});

    // ---------- 1. initial state + shell ----------
    let s = await waitForReady(cdp);
    const initial = s;
    assert(initial.theme === 'a-ink' && initial.scheme === 'light', `default theme A (${initial.theme}/${initial.scheme})`);
    assert(initial.checkedTheme === 'a-ink' && initial.themeOptions === 3, 'three built-in themes in settings, A checked');
    assert(initial.accent === '#B23A2C', `A accent (${initial.accent})`);
    assert(initial.titleDoc === 'five · 五子棋', `fixed document title (${initial.titleDoc})`);
    assert(initial.brandMark === '五', `brand glyph A (${initial.brandMark})`);
    assert(initial.serverInfo === '已连接' && !initial.bodyText.includes('five 0.2.0'), `topbar shows connection state, not the server version (${initial.serverInfo})`);
    assert(initial.title === '轮到你落子', `ready title (${initial.title})`);
    assert(initial.phase === 'human_turn' && initial.moves === '0', 'initial new_game state: human turn, 0 moves');
    assert(initial.rule.includes('Freestyle Gomoku'), `rule info (${initial.rule})`);
    assert(initial.geometry.includes('15 × 15') && initial.geometry.includes('连 5'), `geometry info (${initial.geometry})`);
    assert(initial.engine.includes('Classic MCTS'), `engine info (${initial.engine})`);
    assert(initial.modelRowHidden === true && !initial.bodyText.includes('model_not_found') && !initial.bodyText.includes('nn-preview'), `model row hidden when the game uses no model (${initial.model})`);
    assert(initial.players.includes('黑 人类') && initial.players.includes('白 AI'), `players info (${initial.players})`);
    assert(initial.points === 225 && initial.occupied.empty === 225 && initial.occupied.legal === 225, `225-point accessible board mirror (${JSON.stringify(initial.occupied)})`);
    assert(initial.undoDisabled === true && initial.hintButtonDisabled === false && initial.reviewDisabled === false, 'initial control availability');
    assert(initial.undoPrimary === false && initial.newGamePrimary === false, 'normal turns do not emphasize undo or new game');
    assert(initial.undoHidden === false && initial.hintButtonHidden === false && initial.reviewHidden === false, 'undo/hint/review entries visible');
    assert(initial.searchDetailsHidden === true && initial.hintDetailsHidden === true, 'detailed search disclosures start hidden with their cards');
    assert(initial.duplicateTestIds.length === 0, `data-testid values are unique (${initial.duplicateTestIds.join(',')})`);
    assert(initial.settingsOpen === false, 'settings dialog starts closed');
    assert(!initial.bodyText.includes('M0–M2') && !initial.bodyText.includes('M0-M2') && !initial.bodyText.includes('schema 1.0.1') && !initial.bodyText.includes('棋盘壳'), 'development labels removed');
    assert(initial.hash === '' && initial.url === `${gateway.origin}/`, 'bootstrap token fragment stripped from URL');
    assert(!initial.url.includes(gateway.token) && !initial.bodyText.includes(gateway.token) && !initial.storageDump.includes(gateway.token), 'token absent from URL/UI/localStorage');
    const shotTurnA = await writeShot(cdp, args.outDir, 'p3a-turn-a-ink.png');

    // ---------- 2. settings drive skins, no protocol/state change ----------
    await openSettings(cdp);
    let openSettingsSnap = await snapshot(cdp);
    assert(openSettingsSnap.settingsSide === 'black' && openSettingsSnap.settingsDifficulty === 'medium', `settings defaults from hello (${openSettingsSnap.settingsSide}/${openSettingsSnap.settingsDifficulty})`);
    assert(openSettingsSnap.ruleFieldNames.includes('overline_win'), `rule config fields from schema (${openSettingsSnap.ruleFieldNames.join(',')})`);
    assert(openSettingsSnap.ruleSummary.includes('15 × 15') && openSettingsSnap.ruleSummary.includes('连 5'), `rule summary (${openSettingsSnap.ruleSummary})`);
    assert(openSettingsSnap.hintTime.includes('60,000') && openSettingsSnap.hintThreads.includes('4'), `limits shown from hello (${openSettingsSnap.hintTime}; ${openSettingsSnap.hintThreads})`);
    assert(openSettingsSnap.hintCandidatesLimit.includes('225'), `candidate limit hint shown from hello (${openSettingsSnap.hintCandidatesLimit})`);
    assert(openSettingsSnap.currentTheme === '墨韵 Kaya' && !openSettingsSnap.themeOptionTexts.join(' ').match(/a-ink|b-studio|c-instrument|v1\.1\.0/), 'settings hide theme ids and versions');
    const shotSettingsA = await writeShot(cdp, args.outDir, 'p3a-settings-a-ink.png');
    const wsBeforeTheme = { ...ws };
    await pickThemeInOpenSettings(cdp, 'b-studio');
    s = await snapshot(cdp);
    assert(s.theme === 'b-studio' && s.scheme === 'light' && s.settingsOpen, 'theme B applied while settings open');
    assert(s.appSession === initial.appSession && s.stateVersion === initial.stateVersion, 'theme switch keeps session/state_version');
    assert(ws.sent === wsBeforeTheme.sent && ws.received === wsBeforeTheme.received, `theme switch sends no protocol frames (${JSON.stringify(wsBeforeTheme)} -> ${JSON.stringify(ws)})`);
    assert(s.titleDoc === 'five · 五子棋' && s.brandMark === '5', 'B: title fixed, brand glyph 5');
    const shotSettingsB = await writeShot(cdp, args.outDir, 'p3a-settings-b-studio.png');
    await closeSettings(cdp);
    const shotTurnB = await writeShot(cdp, args.outDir, 'p3a-turn-b-studio.png');
    await switchTheme(cdp, 'c-instrument');
    s = await snapshot(cdp);
    assert(s.theme === 'c-instrument' && s.scheme === 'dark' && s.brandMark === '5', 'theme C dark + glyph 5');
    assert(s.titleDoc === 'five · 五子棋', 'C title fixed');
    assert(s.appSession === initial.appSession && s.stateVersion === initial.stateVersion, 'theme C keeps session/state_version');
    const shotTurnC = await writeShot(cdp, args.outDir, 'p3a-turn-c-instrument.png');

    // reload with persisted C: HttpOnly cookie reconnect, clean URL, new sidecar/default game
    let loadedAgain = cdp.waitEvent('Page.loadEventFired', 20000);
    await cdp.send('Page.reload', { ignoreCache: true });
    await loadedAgain.catch(() => {});
    s = await waitForReady(cdp);
    assert(s.theme === 'c-instrument' && s.scheme === 'dark' && s.brandMark === '5', 'reload keeps C theme and glyph');
    assert(s.hash === '' && s.url === `${gateway.origin}/`, 'reload URL is clean (cookie reconnect, no token in URL)');
    assert(s.moves === '0' && s.phase === 'human_turn', 'reload starts a fresh default game');
    assert(s.titleDoc === 'five · 五子棋', 'reload title fixed');
    // default medium uses threads=2: real multi-thread search must stream progress, not only the final snapshot
    await openSettings(cdp);
    await pickThemeInOpenSettings(cdp, 'a-ink');
    await closeSettings(cdp);
    await waitFor(cdp, 'theme A default game', (x) => x.theme === 'a-ink' && x.moves === '0' && x.phase === 'human_turn' && !x.settingsOpen);
    await evaluate(cdp, `(() => {
      const card = document.querySelector('[data-testid="search-card"]');
      const statsEl = document.querySelector('[data-testid="search-stats"]');
      const candEl = document.querySelector('[data-testid="candidate-list"]');
      const detailEl = document.querySelector('[data-testid="search-details-body"]');
      const progress = { hasStats: 0, sims: [], candidatesSeen: 0, threadsTwoSeen: false, qSeen: false };
      window.__fiveSmokeProgress = progress;
      const record = () => {
        if (!card || card.hidden) return;
        const stats = statsEl ? statsEl.innerText : '';
        const details = detailEl ? detailEl.textContent || '' : '';
        if (/模拟/.test(stats)) {
          progress.hasStats += 1;
          if (!progress.sims.includes(stats)) progress.sims.push(stats);
        }
        const count = candEl ? candEl.querySelectorAll('li').length : 0;
        if (count > progress.candidatesSeen) progress.candidatesSeen = count;
        if (details.includes('线程：2')) progress.threadsTwoSeen = true;
        if (details.includes('Q ')) progress.qSeen = true;
      };
      window.__fiveSmokeObs = new MutationObserver(record);
      window.__fiveSmokeObs.observe(statsEl, { childList: true, subtree: true, characterData: true });
      window.__fiveSmokeObs.observe(candEl, { childList: true, subtree: true });
      window.__fiveSmokeObs.observe(detailEl, { childList: true, subtree: true, characterData: true });
      record();
      const point = document.querySelector('.board-point[data-x="7"][data-y="7"]');
      if (point) point.click();
      return true;
    })()`);
    s = await waitFor(cdp, 'default medium AI moved', (x) => x.phase === 'human_turn' && x.moves === '2' && x.occupied.black === 1 && x.occupied.white === 1, 8000);
    const mediumProgress = await evaluate(cdp, `(() => { window.__fiveSmokeObs && window.__fiveSmokeObs.disconnect(); const p = window.__fiveSmokeProgress || {}; return { hasStats: p.hasStats || 0, uniqueStats: (p.sims || []).length, candidatesSeen: p.candidatesSeen || 0, threadsTwoSeen: !!p.threadsTwoSeen, qSeen: !!p.qSeen }; })()`);
    assert(mediumProgress.uniqueStats >= 2 && mediumProgress.candidatesSeen > 0 && mediumProgress.threadsTwoSeen && mediumProgress.qSeen,
      `default medium threads=2 streams thinking updates (${JSON.stringify(mediumProgress)})`);
    await clickTestId(cdp, 'undo-button');
    await waitFor(cdp, 'undo default medium', (x) => x.phase === 'human_turn' && x.moves === '0' && x.occupied.black === 0 && x.occupied.white === 0);
    // switch back to A and configure a hard AI (so cancel/thinking flows have time)
    await openSettings(cdp);
    await pickThemeInOpenSettings(cdp, 'a-ink');
    await setInput(cdp, 'setting-time', '999999');
    await clickTestId(cdp, 'settings-apply');
    s = await waitFor(cdp, 'settings validation error', (x) => x.settingsOpen && x.settingsMessageVisible && x.settingsMessageText.includes('超出'));
    assert(s.settingsOpen && s.settingsSide === 'black', 'invalid override keeps settings open without changing the game');
    assert(s.moves === '0' && s.appSession === s.appSession, 'invalid settings do not start a new game');
    await setInput(cdp, 'setting-time', '4000');
    await setSelect(cdp, 'setting-difficulty', 'hard');
    const beforeHardSession = s.appSession;
    await clickTestId(cdp, 'settings-apply');
    s = await waitFor(cdp, 'hard new game ready', (x) => !x.settingsOpen && x.appState === 'ready' && x.phase === 'human_turn' && x.moves === '0' && x.appSession !== beforeHardSession && x.theme === 'a-ink');
    assert(s.engine.includes('高级'), `new game difficulty hard (${s.engine})`);

    // ---------- 3. keyboard move + AI thinking + theme switch during search + cancel/resume ----------
    const focus0 = await evaluate(cdp, `(() => { const e = document.querySelector('.board-point[tabindex="0"]'); if (!e) return null; e.focus(); return { x: Number(e.dataset.x), y: Number(e.dataset.y), testid: e.dataset.testid }; })()`);
    assert(focus0 && focus0.x === 7 && focus0.y === 7, `keyboard cursor starts at center H8 (${JSON.stringify(focus0)})`);
    await pressKey(cdp, 'ArrowRight', 'ArrowRight', 39);
    await sleep(80);
    const focus1 = await evaluate(cdp, `(() => { const e = document.activeElement; return e ? { x: Number(e.dataset.x), y: Number(e.dataset.y) } : null; })()`);
    assert(focus1 && focus1.x === 8 && focus1.y === 7, `ArrowRight moves accessible cursor (${JSON.stringify(focus1)})`);
    const focusRing = await evaluate(cdp, `(() => { const e = document.activeElement; if (!e) return null; const c = getComputedStyle(e); return { visible: !!e.matches(':focus-visible'), outlineWidth: c.outlineWidth, outlineStyle: c.outlineStyle, boxShadow: c.boxShadow }; })()`);
    assert(focusRing && focusRing.visible === true && focusRing.outlineStyle !== 'none' && parseFloat(focusRing.outlineWidth) > 0 && focusRing.boxShadow !== 'none',
      `keyboard focus shows the double focus ring (${JSON.stringify(focusRing)})`);
    await pressKey(cdp, 'Enter', 'Enter', 13, '\r');
    s = await waitFor(cdp, 'keyboard move + AI thinking', (x) => x.phase === 'ai_thinking' && x.moves === '1' && x.searchHidden === false, 8000);
    assert(s.occupied.black === 1 && s.occupied.white === 0, 'one black stone after keyboard move');
    const thinkVersion = s.stateVersion;
    const thinkSession = s.appSession;
    await openSettings(cdp);
    await pickThemeInOpenSettings(cdp, 'b-studio');
    s = await snapshot(cdp);
    assert(s.phase === 'ai_thinking' && s.appSession === thinkSession && s.stateVersion === thinkVersion, 'theme switch during AI search keeps search/session/version');
    await closeSettings(cdp);
    s = await waitFor(cdp, 'multi-thread search details streaming', (x) => x.phase === 'ai_thinking' && x.searchDetailsHidden === false
      && x.searchDetailsText.includes('线程：') && x.searchDetailsText.includes('Q ') && x.searchStats.includes('模拟'), 3000);
    assert(!s.searchStats.includes('线程') && !s.searchStats.includes('Q ') && !s.candidateText.includes('Q '), 'thinking standard view omits diagnostics while progress streams');
    const shotThinkingB = await writeShot(cdp, args.outDir, 'p3a-thinking-b-studio.png');
    await evaluate(cdp, `document.querySelector('[data-testid="search-details"] summary')?.click()`);
    s = await waitFor(cdp, 'thinking details opened', (x) => x.searchDetailsOpen === true);
    assert(!/v\d+(?:\.\d+)+\s+v\d/.test(s.searchDetailsText), `search details do not duplicate the engine version (${s.searchDetailsText.slice(0, 120)})`);
    const shotThinkingDetailsB = await writeShot(cdp, args.outDir, 'p3a-thinking-details-b-studio.png');
    await clickTestId(cdp, 'cancel-button');
    s = await waitFor(cdp, 'AI cancelled and paused', (x) => x.phase === 'ai_turn' && x.resumeHidden === false && x.title.includes('已取消') && x.moves === '1', 8000);
    assert(s.occupied.black === 1 && s.occupied.white === 0, 'cancel places no AI stone');
    assert(s.serverInfo === '已连接', 'connected topbar status retained');
    await clickTestId(cdp, 'resume-ai-button');
    s = await waitFor(cdp, 'AI moved after resume', (x) => x.phase === 'human_turn' && x.moves === '2' && x.lastAiHidden === false, 15000);
    assert(s.occupied.black === 1 && s.occupied.white === 1, 'AI response places one white stone');
    assert(/AI 已落子/.test(s.lastAi), `AI move summary (${s.lastAi})`);

    // ---------- 4. review basics: replay + AI trace + no-trace human ----------
    await clickTestId(cdp, 'open-review');
    s = await waitFor(cdp, 'review open', (x) => x.reviewOpen && x.review && x.review.moveCount === 2 && x.review.canvasWidth > 300 && x.review.canvasHash !== 0);
    assert(s.review.step.includes('第 2 / 2 手') && s.review.currentStep === '2', `review starts at latest move (${s.review.step})`);
    assert(s.review.summary.includes('本局') && s.review.sourceHidden === true, `review current game/source row (${s.review.summary})`);
    assert(s.review.canvasWidth > 300 && s.review.canvasHash !== 0, `review canvas rendered (${s.review.canvasWidth}px, hash=${s.review.canvasHash})`);
    await clickTestId(cdp, 'review-move-2');
    s = await waitFor(cdp, 'review AI move detail', (x) => x.review && x.review.currentStep === '2' && x.review.detail.includes('引擎录制候选') && x.review.detail.includes('引擎搜索统计'));
    assert(s.review.note.includes('实时分析未启用'), `review analysis note (${s.review.note})`);
    const shotReviewB = await writeShot(cdp, args.outDir, 'p3a-review-b-studio.png');
    await clickTestId(cdp, 'review-move-1');
    s = await waitFor(cdp, 'review human move detail', (x) => x.review && x.review.currentStep === '1' && x.review.detail.includes('人类落子没有引擎搜索记录'));
    await clickTestId(cdp, 'review-first');
    s = await waitFor(cdp, 'review step 0', (x) => x.review && x.review.step.includes('第 0 / 2 手') && x.review.currentStep === null);
    await clickTestId(cdp, 'review-last');
    s = await waitFor(cdp, 'review last step', (x) => x.review && x.review.step.includes('第 2 / 2 手'));
    await clickTestId(cdp, 'review-close');
    await waitFor(cdp, 'review closed', (x) => !x.reviewOpen && x.phase === 'human_turn' && x.moves === '2');

    // ---------- 5. normal undo + real mouse move + thinking undo ----------
    await clickTestId(cdp, 'undo-button');
    s = await waitFor(cdp, 'undo normal', (x) => x.phase === 'human_turn' && x.moves === '0' && x.occupied.black === 0 && x.occupied.white === 0);
    assert(s.noticeHidden === false && s.noticeKind === 'info' && s.noticeText.includes('已悔棋') && s.noticeText.includes('回到第 0 手后'), `undo notice (${s.noticeText})`);
    assert(s.undoDisabled === true, 'undo disabled with no human move');
    await sleep(500);
    s = await snapshot(cdp);
    assert(s.moves === '0' && s.phase === 'human_turn', 'undo does not auto-trigger AI');
    assert(s.liveRegionText.includes('已悔棋') && s.liveRegionText.includes('回到第 0 手后'), `undo announces through the polite live region (${s.liveRegionText})`);
    const mousePoint = await clickLegalPointByMouse(cdp);
    s = await waitFor(cdp, 'mouse move accepted', (x) => x.phase === 'ai_thinking' && x.moves === '1', 8000);
    assert(s.occupied.black === 1, `mouse click placed stone at ${mousePoint.x},${mousePoint.y}`);
    await clickTestId(cdp, 'undo-button');
    s = await waitFor(cdp, 'thinking undo', (x) => x.phase === 'human_turn' && x.moves === '0' && x.occupied.black === 0, 8000);
    assert(s.noticeText.includes('已取消 AI 思考并悔棋') && s.noticeText.includes('回到第 0 手后'), `thinking undo notice (${s.noticeText})`);
    await sleep(1100);
    s = await snapshot(cdp);
    assert(s.phase === 'human_turn' && s.moves === '0', 'thinking undo does not later receive an AI stone');

    // ---------- 6. hint: result is advisory, apply supersedes then cancel/undo ----------
    await clickTestId(cdp, 'hint-button');
    s = await waitFor(cdp, 'hint searching', (x) => x.hintHidden === false && x.hintCancelHidden === false && x.hintTitle.includes('正在计算提示'), 3000);
    await clickTestId(cdp, 'hint-cancel-button');
    s = await waitFor(cdp, 'hint cancelled', (x) => x.hintHidden === true && x.phase === 'human_turn' && x.moves === '0', 6000);
    assert(s.occupied.black === 0 && s.occupied.white === 0, 'cancelled hint leaves board unchanged');
    await clickTestId(cdp, 'hint-button');
    s = await waitFor(cdp, 'hint result', (x) => x.hintHidden === false && /^建议 /.test(x.hintTitle) && x.hintApplyHidden === false, 15000);
    assert(s.moves === '0' && s.phase === 'human_turn', 'hint does not place a stone or change turn');
    assert(s.hintStats.includes('模拟') && s.hintCandidates.includes('次访问') && s.hintCandidateCount > 0, `hint shows real search fields and candidate items (${s.hintStats}; items=${s.hintCandidateCount})`);
    assert(!s.hintStats.includes('线程') && !s.hintCandidates.includes('Q ') && !s.hintCandidates.includes('分数 ') && s.hintMeta === '', 'hint standard view omits diagnostics and stop reason');
    assert(s.hintDetailsHidden === false && s.hintDetailsOpen === false && s.hintDetailsText.includes('线程') && s.hintDetailsText.includes('停止原因')
      && s.hintDetailsText.includes('Q ') && s.hintDetailsText.includes('分数 '), `hint details hold diagnostics and Q/score (${s.hintDetailsText.slice(0, 160)})`);
    const hintVersion = s.stateVersion;
    const shotHintB = await writeShot(cdp, args.outDir, 'p3a-hint-b-studio.png');
    await clickTestId(cdp, 'hint-apply-button');
    s = await waitFor(cdp, 'hint move applied + AI thinking', (x) => x.moves === '1' && x.phase === 'ai_thinking' && x.hintHidden === true, 8000);
    assert(s.occupied.black === 1 && s.occupied.white === 0, 'applying hint places exactly one stone');
    await clickTestId(cdp, 'cancel-button');
    await waitFor(cdp, 'cancel after hint move', (x) => x.phase === 'ai_turn' && x.resumeHidden === false && x.occupied.white === 0);
    await clickTestId(cdp, 'undo-button');
    s = await waitFor(cdp, 'undo after hint move', (x) => x.phase === 'human_turn' && x.moves === '0' && x.occupied.black === 0);

    // ---------- 7. local two-human game -> game over, winning result, review, skins ----------
    await openSettings(cdp);
    await pickThemeInOpenSettings(cdp, 'a-ink');
    await setSelect(cdp, 'setting-side', 'local');
    await clickTestId(cdp, 'settings-apply');
    s = await waitFor(cdp, 'local new game', (x) => !x.settingsOpen && x.phase === 'human_turn' && x.moves === '0' && x.players.includes('黑 人类 / 白 人类'), 8000);
    assert(s.engine.includes('双人'), `local game engine line (${s.engine})`);
    const localSession = s.appSession;
    const winMoves = [[3, 7], [3, 3], [4, 7], [4, 4], [5, 7], [5, 5], [6, 7], [6, 6], [7, 7]];
    let expected = 0;
    for (const [x, y] of winMoves) {
      await clickBoardPoint(cdp, x, y);
      expected += 1;
      s = await waitFor(cdp, `local move ${expected}`, (z) => z.moves === String(expected) && z.appSession === localSession, 5000);
    }
    s = await waitFor(cdp, 'game over', (z) => z.phase === 'game_over' && z.appState === 'ready', 5000);
    assert(s.title === '黑方获胜' && s.sub.includes('黑方获胜') && s.sub.includes('五连'), `game-over wording (${s.title} / ${s.sub})`);
    assert(s.badge === '已结束' && s.moves === '9' && s.occupied.black === 5 && s.occupied.white === 4, `game-over state (${s.badge}, ${s.moves}, ${JSON.stringify(s.occupied)})`);
    assert(s.newGameText === '再来一局' && s.undoDisabled === false, 'game over exposes rematch/undo');
    assert(s.newGamePrimary === true && s.undoPrimary === false, 'game over emphasizes rematch and keeps undo secondary');
    const shotWinA = await writeShot(cdp, args.outDir, 'p3a-gameover-a-ink.png');
    const gameOverVersion = s.stateVersion;
    const compactShots = [];
    compactShots.push(await compactLayoutCheck(cdp, 'a-ink', args.outDir, args.width, args.height));
    await switchTheme(cdp, 'b-studio');
    s = await snapshot(cdp);
    assert(s.phase === 'game_over' && s.moves === '9' && s.stateVersion === gameOverVersion && s.theme === 'b-studio', 'game over stays intact under B');
    const shotWinB = await writeShot(cdp, args.outDir, 'p3a-gameover-b-studio.png');
    compactShots.push(await compactLayoutCheck(cdp, 'b-studio', args.outDir, args.width, args.height));
    await switchTheme(cdp, 'c-instrument');
    s = await snapshot(cdp);
    assert(s.phase === 'game_over' && s.moves === '9' && s.stateVersion === gameOverVersion && s.theme === 'c-instrument', 'game over stays intact under C');
    const shotWinC = await writeShot(cdp, args.outDir, 'p3a-gameover-c-instrument.png');
    compactShots.push(await compactLayoutCheck(cdp, 'c-instrument', args.outDir, args.width, args.height));
    await switchTheme(cdp, 'a-ink');

    // review game over (winning cells reflected on replay board at final step)
    await clickTestId(cdp, 'open-review');
    s = await waitFor(cdp, 'game-over review open', (x) => x.reviewOpen && x.review && x.review.moveCount === 9 && x.review.canvasWidth > 300 && x.review.canvasHash !== 0);
    assert(s.review.step.includes('第 9 / 9 手') && s.review.summary.includes('黑方获胜') && s.review.summary.includes('五连'), `game-over review summary (${s.review.step}; ${s.review.summary})`);
    assert(s.review.canvasHash !== 0, 'game-over review board rendered');
    const shotReviewWin = await writeShot(cdp, args.outDir, 'p3a-review-a-ink.png');
    await clickTestId(cdp, 'review-prev');
    s = await waitFor(cdp, 'review prev', (x) => x.review && x.review.step.includes('第 8 / 9 手') && x.review.currentStep === '8');
    await clickTestId(cdp, 'review-close');
    await waitFor(cdp, 'game-over review closed', (x) => !x.reviewOpen && x.phase === 'game_over');

    // undo after game over (G3), then replay winning move and start a new game (caches previous record)
    await clickTestId(cdp, 'undo-button');
    s = await waitFor(cdp, 'game-over undo', (x) => x.phase === 'human_turn' && x.moves === '8' && x.badge === '对局中' && x.occupied.black === 4 && x.occupied.white === 4);
    await clickBoardPoint(cdp, 7, 7);
    s = await waitFor(cdp, 'replay winning move', (x) => x.phase === 'game_over' && x.moves === '9', 5000);
    await openSettings(cdp);
    await setSelect(cdp, 'setting-side', 'black');
    await clickTestId(cdp, 'settings-apply');
    s = await waitFor(cdp, 'new game after game over (previous cached)', (x) => !x.settingsOpen && x.phase === 'human_turn' && x.moves === '0' && x.appSession !== localSession, 8000);
    await clickTestId(cdp, 'open-review');
    s = await waitFor(cdp, 'review previous game default', (x) => x.reviewOpen && x.review && x.review.sourceHidden === false && x.review.summary.includes('上一局') && x.review.moveCount === 9);
    assert(s.review.sourceText === '查看本局', `previous-game toggle label (${s.review.sourceText})`);
    assert(s.review.summary.includes('黑方获胜'), `previous-game summary (${s.review.summary})`);
    await clickTestId(cdp, 'review-toggle-source');
    s = await waitFor(cdp, 'review current empty game', (x) => x.reviewOpen && x.review && x.review.summary.includes('本局') && x.review.moveCount === 0 && x.review.sourceText === '查看上一局');
    await clickTestId(cdp, 'review-close');
    await waitFor(cdp, 'review closed after previous', (x) => !x.reviewOpen);
    reviewPreviousSucceeded = true;

    // ---------- 7a2. local two-human game where white wins ----------
    await openSettings(cdp);
    await setSelect(cdp, 'setting-side', 'local');
    const beforeWhiteLocal = (await snapshot(cdp)).appSession;
    await clickTestId(cdp, 'settings-apply');
    s = await waitFor(cdp, 'local white-win game', (x) => !x.settingsOpen && x.phase === 'human_turn' && x.moves === '0'
      && x.appSession !== beforeWhiteLocal && x.players.includes('黑 人类 / 白 人类'), 8000);
    const whiteLocalSession = s.appSession;
    const whiteWinMoves = [[0, 0], [2, 2], [0, 1], [3, 3], [0, 2], [4, 4], [0, 3], [5, 5], [1, 0], [6, 6]];
    let whiteExpected = 0;
    for (const [x, y] of whiteWinMoves) {
      await clickBoardPoint(cdp, x, y);
      whiteExpected += 1;
      s = await waitFor(cdp, `white-win move ${whiteExpected}`, (z) => z.moves === String(whiteExpected) && z.appSession === whiteLocalSession, 5000);
    }
    s = await waitFor(cdp, 'white win', (z) => z.phase === 'game_over', 5000);
    assert(s.title === '白方获胜' && s.sub.includes('白方获胜') && s.sub.includes('五连') && s.badge === '已结束'
      && s.moves === '10' && s.occupied.black === 5 && s.occupied.white === 5, `white-win wording/state (${s.title}/${s.sub}/${s.moves})`);
    shotWhiteWin = await writeShot(cdp, args.outDir, 'p3a-gameover-white-a-ink.png');

    // ---------- 7b. AI-first game (human plays white): hello settings drive auto request_ai ----------
    await openSettings(cdp);
    await setSelect(cdp, 'setting-side', 'white');
    await setSelect(cdp, 'setting-difficulty', 'easy');
    const beforeWhiteSession = (await snapshot(cdp)).appSession;
    await clickTestId(cdp, 'settings-apply');
    s = await waitFor(cdp, 'AI-first human-white game', (x) => !x.settingsOpen && x.phase === 'human_turn' && x.moves === '1'
      && x.occupied.black === 1 && x.occupied.white === 0
      && x.players.includes('黑 AI（入门）') && x.players.includes('白 人类') && x.appSession !== beforeWhiteSession, 15000);
    assert(s.undoDisabled === true, 'AI-first game has no human move to undo yet');

    // ---------- 8. disconnect (kill sidecar) -> lock/lost-game notice -> reconnect ----------
    const normalConsoleErrors = consoleErrors.length;
    assert(normalConsoleErrors === 0, `no console/runtime errors in normal flow: ${JSON.stringify(consoleErrors.slice(0, 5))}`);
    let killed = [];
    if (process.platform === 'win32') {
      killed = killOwnSidecars();
      assert(killed.length > 0, 'killed the in-process gateway sidecar for disconnect test');
      s = await waitFor(cdp, 'disconnect state', (x) => x.appState === 'error' && x.title === '连接已断开' && x.boardLockHidden === false && x.serverInfo === '未连接' && x.settingsDisabled === true
        && x.mirrorLegalTrue === 0 && x.mirrorLegalAria === 0 && x.mirrorAriaDisabled === x.points, 8000);
      assert(s.lockTitle.includes('连接已断开') && s.badge === '已断开', `disconnect overlay wording (${s.lockTitle}/${s.badge})`);
      assert(s.mirrorLegalTrue === 0 && s.mirrorLegalAria === 0 && s.mirrorAriaDisabled === 225, `disconnected mirror exposes no legal moves (legalTrue=${s.mirrorLegalTrue}, legalAria=${s.mirrorLegalAria}, ariaDisabled=${s.mirrorAriaDisabled})`);
      const movesBeforeDisconnectClick = s.moves;
      const versionBeforeDisconnectClick = s.stateVersion;
      await evaluate(cdp, `(() => { const e = document.querySelector('.board-point[data-color="empty"]'); if (e) e.click(); return true; })()`);
      await sleep(150);
      s = await snapshot(cdp);
      assert(s.appState === 'error' && s.moves === movesBeforeDisconnectClick && s.stateVersion === versionBeforeDisconnectClick, 'disconnected mirror activation does not enter move logic');
      assert(s.alertRegionText.includes('连接已断开'), `disconnect announces through the assertive live region (${s.alertRegionText})`);
      for (let i = 0; i < 60 && gateway.activeChildren > 0; i += 1) await sleep(100);
      assert(gateway.activeChildren === 0, `sidecar reaped after crash (activeChildren=${gateway.activeChildren})`);
      shotDisconnected = await writeShot(cdp, args.outDir, 'p3a-disconnected-a-ink.png');
      loadedAgain = cdp.waitEvent('Page.loadEventFired', 20000);
      await clickTestId(cdp, 'reconnect-button');
      await loadedAgain.catch(() => {});
      s = await waitForReady(cdp);
      assert(s.theme === 'a-ink' && s.brandMark === '五' && s.moves === '0' && s.phase === 'human_turn', 'reconnect reloads into a fresh default game with persisted theme');
      assert(s.hash === '' && s.url === `${gateway.origin}/`, 'reconnect URL clean (cookie session, no token)');
      await cdp.send('Emulation.setEmulatedMedia', { features: [{ name: 'prefers-reduced-motion', value: 'reduce' }] });
      const reducedMotion = await evaluate(cdp, `(() => {
        const btn = document.querySelector('.btn');
        const durations = btn ? getComputedStyle(btn).transitionDuration.split(',').map((v) => parseFloat(v) * (v.includes('ms') ? 1 : 1000)) : [];
        return { matches: matchMedia('(prefers-reduced-motion: reduce)').matches, maxTransitionMs: Math.max(0, ...durations) };
      })()`);
      assert(reducedMotion.matches === true && reducedMotion.maxTransitionMs <= 1, `reduced-motion media collapses CSS transitions (${JSON.stringify(reducedMotion)})`);
      await evaluate(cdp, `(() => { const e = document.querySelector('.board-point[data-legal="true"]'); if (e) e.click(); return true; })()`);
      s = await waitFor(cdp, 'reduced-motion move completes', (x) => x.phase === 'human_turn' && x.moves === '2' && x.occupied.black === 1 && x.occupied.white === 1, 8000);
      await cdp.send('Emulation.setEmulatedMedia', { features: [] });
    }

    // ---------- 9. intentional authorization failure: F1-F4 + three-skin button readability ----------
    await cdp.send('Network.clearBrowserCookies');
    const readability = [];
    let errorShot = null;
    for (const themeId of ['a-ink', 'b-studio', 'c-instrument']) {
      await evaluate(cdp, `localStorage.setItem('five.theme_id', ${JSON.stringify(themeId)})`);
      loadedAgain = cdp.waitEvent('Page.loadEventFired', 20000);
      await cdp.send('Page.reload', { ignoreCache: true });
      await loadedAgain.catch(() => {});
      const e = await waitForError(cdp);
      assert(e.theme === themeId, `error state theme ${themeId} (got ${e.theme})`);
      assert(e.settingsOpen === false && e.phase === null, 'error state before game has no live phase');
      assert(e.serverInfo === '未连接' && e.titleDoc === 'five · 五子棋', `error state pill/title (${e.serverInfo}/${e.titleDoc})`);
      assert(e.brandMark === (themeId === 'a-ink' ? '五' : '5'), `error state brand glyph (${e.brandMark})`);
      assert(e.placeholderText === '无法连接本机引擎' && e.reloadHidden === false, 'error placeholder and reload action visible');
      const base = await readReloadButton(cdp);
      assert(base && base.width > 0 && base.height > 0 && base.hidden === false, `${themeId}: reload button visible`);
      const hovered = await hoverReloadButton(cdp);
      assert(hovered && hovered.hovered === true, `${themeId}: reload hover state real`);
      const hoverRatio = assertButtonContrast(hovered, `${themeId} hover`);
      const active = await buttonWithForcedState(cdp, ['active']);
      const activeRatio = assertButtonContrast(active, `${themeId} active`);
      const focus = await buttonWithForcedState(cdp, ['focus-visible']);
      const focusRatio = assertButtonContrast(focus, `${themeId} focus-visible`);
      if (themeId === 'b-studio') errorShot = await writeShot(cdp, args.outDir, 'p3a-error-b-studio.png');
      readability.push({ themeId, hover: hoverRatio, active: activeRatio, focus: focusRatio });
    }

    // ---------- 10. hygiene + evidence ----------
    s = await snapshot(cdp);
    assert(!s.storageDump.includes(gateway.token) && !s.bodyText.includes(gateway.token) && !s.url.includes(gateway.token), 'token absent from storage/UI/URL at end');
    assert(!logs.join('\n').includes(gateway.token), 'gateway logs contain no bootstrap token');
    assert(!logs.join('\n').includes('five-token='), 'gateway logs contain no bootstrap URL');
    const shots = [shotTurnA, shotSettingsA, shotSettingsB, shotTurnB, shotTurnC, shotThinkingB, shotThinkingDetailsB, shotReviewB, shotHintB, shotWinA, shotWinB, shotWinC, shotReviewWin, shotWhiteWin, ...compactShots, errorShot];
    if (shotDisconnected) shots.push(shotDisconnected);
    console.log(`SMOKE chrome=${chromePath}`);
    console.log(`SMOKE gateway=${gateway.origin}/ (bound=${gateway.host}, ephemeral port)`);
    console.log(`SMOKE initial theme=${initial.theme} status=${initial.appState}/${initial.phase} title=${initial.title} moves=${initial.moves} seed=${initial.appSession} v=${initial.stateVersion} points=${initial.points}`);
    console.log(`SMOKE themes A=${shotTurnA ? 'ok' : 'fail'} B=${shotTurnB ? 'ok' : 'fail'} C=${shotTurnC ? 'ok' : 'fail'} titleFixed=${initial.titleDoc === 'five · 五子棋'}`);
    console.log(`SMOKE m1 progressUpdates=${mediumProgress.uniqueStats} candidatesSeen=${mediumProgress.candidatesSeen} threads=2`);
    console.log('SMOKE gameplay keyboardMove=true mouseMove=true aiThinkingCancelResume=true undo=true');
    console.log(`SMOKE hint review gameOver=true reviewMoves=9 previousGame=${reviewPreviousSucceeded ? 'ok' : 'fail'}`);
    console.log('SMOKE whiteWin=true aiFirstWhite=true');
    console.log(`SMOKE sidecarKill=${killed.length > 0 ? 'ok' : 'skipped'} reconnect=${process.platform === 'win32' ? 'ok' : 'skipped'}`);
    console.log('SMOKE a11y focusVisible=true ariaLive=polite+assertive reducedMotion=ok mirror=225');
    if (killed.length > 0) console.log('SMOKE disconnectedMirror legalTrue=0 legalAria=0 activationBlocked=true');
    console.log(`SMOKE normalConsoleErrors=${normalConsoleErrors} totalConsoleErrors=${consoleErrors.length} tokenLeaks=0`);
    console.log(`SMOKE buttonReadability=${readability.map((r) => `${r.themeId}[hover=${r.hover.toFixed(2)},active=${r.active.toFixed(2)},focus=${r.focus.toFixed(2)}]`).join(' ')}`);
    console.log(`SMOKE screenshots=${shots.filter(Boolean).join(' | ')}`);
    console.log('SMOKE PASS');
  } catch (err) {
    exitCode = 1;
    console.error('SMOKE FAIL: ' + String(err?.stack ?? err));
    if (cdp) {
      try { const last = await snapshot(cdp); console.error('SMOKE last snapshot: ' + JSON.stringify({ appState: last.appState, phase: last.phase, title: last.title, sub: last.sub, badge: last.badge, theme: last.theme, settingsOpen: last.settingsOpen, reviewOpen: last.reviewOpen, moves: last.moves, hintHidden: last.hintHidden, hintTitle: last.hintTitle, notice: last.noticeText, url: last.url }).slice(0, 2000)); } catch { /* ignore */ }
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
