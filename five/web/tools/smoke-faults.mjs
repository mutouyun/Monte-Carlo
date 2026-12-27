#!/usr/bin/env node
// Browser E2E for protocol fault/edge states that the real engine cannot produce on demand:
//   scene faults: version_conflict -> get_state reconcile -> AI outcome=error ->
//                 get_state reconcile -> manual retry -> completed AI move
//   scene draw  : canonical full-board draw state on a 5x5 fixture -> draw wording/UI
// Uses the real gateway + a deterministic fake sidecar (tools/fake-protocol-server.mjs)
// derived from canonical schema-valid fixtures. No Playwright, no extra dependencies.
//
// Usage: npm run build && npm run smoke:faults [-- --out-dir <dir> --chrome <path>]

import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { spawn } from 'node:child_process';
import { fileURLToPath } from 'node:url';
import { WebSocket } from 'ws';
import { startGateway } from '../gateway/local-gateway.mjs';

const WEB_ROOT = path.dirname(path.dirname(fileURLToPath(import.meta.url)));
const DEFAULT_OUT_DIR = path.resolve(WEB_ROOT, '..', '..', '..', '_team', 'reports', 'five-p3-web', 'screenshots');
const DIST_DIR = path.join(WEB_ROOT, 'dist');
const FAKE_SERVER = path.join(WEB_ROOT, 'tools', 'fake-protocol-server.mjs');

function parseArgs(argv) {
  const out = { outDir: DEFAULT_OUT_DIR, chrome: process.env.CHROME_PATH || '' };
  for (let i = 0; i < argv.length; i += 1) {
    if (argv[i] === '--out-dir') out.outDir = path.resolve(argv[++i] || '');
    else if (argv[i] === '--chrome') out.chrome = argv[++i] || '';
    else if (argv[i] === '--help' || argv[i] === '-h') out.help = true;
    else throw new Error(`unknown option: ${argv[i]}`);
  }
  return out;
}

function findChrome(explicit) {
  const candidates = [
    explicit, process.env.CHROME_PATH,
    'C:\\Program Files\\Google\\Chrome\\Application\\chrome.exe',
    'C:\\Program Files (x86)\\Google\\Chrome\\Application\\chrome.exe',
    '/usr/bin/google-chrome', '/usr/bin/chromium',
    '/Applications/Google Chrome.app/Contents/MacOS/Google Chrome',
  ].filter(Boolean);
  for (const candidate of candidates) if (fs.existsSync(candidate)) return candidate;
  throw new Error('Chrome/Edge not found; pass --chrome <path>');
}

const sleep = (ms) => new Promise((resolve) => setTimeout(resolve, ms));

async function waitForDevToolsPort(dir, timeoutMs = 15000) {
  const file = path.join(dir, 'DevToolsActivePort');
  const start = Date.now();
  while (Date.now() - start < timeoutMs) {
    try {
      const port = Number(fs.readFileSync(file, 'utf8').split(/\r?\n/)[0]);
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
    const handlers = new Map();
    let id = 0;
    let opened = false;
    const api = {
      send(method, params = {}) {
        return new Promise((res, rej) => {
          const n = ++id;
          pending.set(n, { res, rej, method });
          try { ws.send(JSON.stringify({ id: n, method, params })); } catch (err) { pending.delete(n); rej(err); }
        });
      },
      on(method, handler) { const s = handlers.get(method) ?? new Set(); s.add(handler); handlers.set(method, s); return () => s.delete(handler); },
      waitEvent(method, timeoutMs = 15000) {
        return new Promise((res, rej) => {
          const h = (p) => { clearTimeout(timer); off(); res(p); };
          const off = api.on(method, h);
          const timer = setTimeout(() => { off(); rej(new Error(`timeout waiting for ${method}`)); }, timeoutMs);
        });
      },
      close() { try { ws.close(); } catch { /* ignore */ } },
    };
    ws.on('open', () => { opened = true; resolve(api); });
    ws.on('message', (data) => {
      let msg; try { msg = JSON.parse(String(data)); } catch { return; }
      if (msg.id !== undefined) {
        const p = pending.get(msg.id); if (!p) return; pending.delete(msg.id);
        if (msg.error) p.rej(new Error(`${p.method}: ${msg.error.message ?? JSON.stringify(msg.error)}`));
        else p.res(msg.result ?? {});
        return;
      }
      for (const h of [...(handlers.get(msg.method) ?? [])]) { try { h(msg.params); } catch { /* ignore */ } }
    });
    ws.on('error', (err) => { if (!opened) reject(new Error(`CDP connect failed: ${String(err?.message ?? err)}`)); });
    ws.on('close', () => { for (const p of pending.values()) p.rej(new Error('CDP closed')); pending.clear(); });
  });
}

async function evaluate(cdp, expression) {
  const res = await cdp.send('Runtime.evaluate', { expression, returnByValue: true, awaitPromise: true });
  if (res.exceptionDetails) throw new Error(`evaluate failed: ${res.exceptionDetails.exception?.description ?? res.exceptionDetails.text}`);
  return res.result?.value;
}

const SNAPSHOT = `(() => {
  const q = (s) => document.querySelector(s);
  const qa = (s) => [...document.querySelectorAll(s)];
  const t = (id) => q('[data-testid="' + id + '"]')?.textContent ?? '';
  const h = (id) => q('[data-testid="' + id + '"]')?.hidden ?? null;
  const points = qa('.board-point');
  const occupied = { black: 0, white: 0, empty: 0 };
  for (const p of points) { const c = p.dataset.color; if (c === 'black') occupied.black += 1; else if (c === 'white') occupied.white += 1; else occupied.empty += 1; }
  return {
    appState: q('[data-testid="app"]')?.getAttribute('data-app-state') ?? null,
    phase: q('[data-testid="app"]')?.dataset.phase ?? null,
    title: t('status-title'), sub: t('status-sub'), badge: t('status-badge'),
    moves: t('move-count'), occupied, points: points.length,
    appSession: q('[data-testid="app"]')?.dataset.session ?? null,
    stateVersion: q('[data-testid="app"]')?.dataset.stateVersion ?? null,
    serverInfo: t('server-info'), modelRowHidden: h('model-row'),
    noticeHidden: h('notice'), noticeKind: q('[data-testid="notice"]')?.dataset.kind ?? null,
    noticeText: t('notice-text'), noticeDetail: t('notice-detail'),
    searchHidden: h('search-card'), searchTitle: t('search-title'), searchSub: t('search-sub'),
    searchStats: t('search-stats'), searchDetailsHidden: h('search-details'), searchDetailsText: t('search-details-body'),
    resumeHidden: h('resume-ai-button'), resumeText: t('resume-ai-button'),
    lastAiHidden: h('last-ai'), lastAi: t('last-ai'),
    newGameText: t('new-game-button'), newGamePrimary: !!q('[data-testid="new-game-button"]')?.classList.contains('btn-primary'),
    undoPrimary: !!q('[data-testid="undo-button"]')?.classList.contains('btn-primary'),
    undoDisabled: q('[data-testid="undo-button"]')?.disabled ?? null,
    newGameDisabled: q('[data-testid="new-game-button"]')?.disabled ?? null,
    url: location.href, hash: location.hash, bodyText: document.body.innerText,
    readyState: document.readyState,
  };
})()`;

const snapshot = (cdp) => evaluate(cdp, SNAPSHOT);

async function waitFor(cdp, label, predicate, timeoutMs = 12000) {
  const start = Date.now();
  let last = null;
  while (Date.now() - start < timeoutMs) {
    try { last = await snapshot(cdp); if (predicate(last)) return last; } catch { /* navigating */ }
    await sleep(60);
  }
  throw new Error(`timeout waiting for ${label}; last=${JSON.stringify(last)}`);
}

function assert(condition, message) { if (!condition) throw new Error('ASSERT FAILED: ' + message); }
const clickTestId = (cdp, id) => evaluate(cdp, `(() => { const e = document.querySelector('[data-testid="${id}"]'); if (!e) return false; e.click(); return true; })()`);
const writeShot = (cdp, outDir, name) => cdp.send('Page.captureScreenshot', { format: 'png', fromSurface: true }).then((res) => {
  const file = path.join(outDir, name);
  fs.writeFileSync(file, Buffer.from(res.data, 'base64'));
  return file;
});

async function main() {
  const args = parseArgs(process.argv.slice(2));
  if (args.help) { console.log('Usage: npm run smoke:faults [-- --out-dir <dir> --chrome <path>]'); return; }
  if (!fs.existsSync(path.join(DIST_DIR, 'index.html'))) throw new Error('dist/index.html missing; run npm run build first');
  const chromePath = findChrome(args.chrome);
  fs.mkdirSync(args.outDir, { recursive: true });
  const logger = { log() {}, warn() {}, error() {} };
  const errors = [];
  let browser = null;
  let cdp = null;
  let profile = null;
  let faultGateway = null;
  let drawGateway = null;
  let perfGateway = null;
  let failure = null;
  try {
    profile = fs.mkdtempSync(path.join(os.tmpdir(), 'five-faults-'));
    browser = spawn(chromePath, [
      '--headless=new', '--disable-gpu', '--no-first-run', '--no-default-browser-check', '--disable-extensions',
      '--disable-background-networking', '--disable-sync', '--disable-component-update', '--metrics-recording-only',
      '--mute-audio', '--hide-scrollbars', '--window-size=1440,900', '--force-device-scale-factor=1',
      '--remote-debugging-port=0', `--user-data-dir=${profile}`, 'about:blank',
    ], { stdio: ['ignore', 'ignore', 'pipe'], windowsHide: true });
    let stderr = '';
    browser.stderr.on('data', (c) => { stderr = (stderr + String(c)).slice(-3000); });
    const port = await waitForDevToolsPort(profile);
    let targets = null;
    for (let i = 0; i < 50; i += 1) {
      try {
        targets = await (await fetch(`http://127.0.0.1:${port}/json/list`)).json();
        if (Array.isArray(targets) && targets.some((t) => t.type === 'page')) break;
      } catch { /* wait */ }
      await sleep(100);
    }
    const page = targets?.find((t) => t.type === 'page');
    assert(page?.webSocketDebuggerUrl, 'page target');
    cdp = await connectCdp(page.webSocketDebuggerUrl);
    cdp.on('Runtime.exceptionThrown', (p) => errors.push(p?.exceptionDetails?.exception?.description ?? p?.exceptionDetails?.text ?? 'exception'));
    cdp.on('Runtime.consoleAPICalled', (p) => { if (p?.type === 'error') errors.push((p.args ?? []).map((a) => a.value ?? a.description ?? '').join(' ')); });
    await cdp.send('Page.enable');
    await cdp.send('Runtime.enable');
    await cdp.send('Emulation.setDeviceMetricsOverride', { width: 1440, height: 900, deviceScaleFactor: 1, mobile: false });

    // ---------- scene 1: version_conflict + AI error + retry ----------
    faultGateway = await startGateway({
      distDir: DIST_DIR, serverBin: process.execPath, serverArgs: [FAKE_SERVER, '--scene', 'faults'],
      openBrowser: false, logger,
    });
    let loaded = cdp.waitEvent('Page.loadEventFired', 20000);
    await cdp.send('Page.navigate', { url: faultGateway.browserUrl });
    await loaded.catch(() => {});
    let s = await waitFor(cdp, 'fault scene ready', (x) => x.appState === 'ready' && x.phase === 'human_turn' && x.moves === '0'
      && x.points === 225 && x.serverInfo === '已连接' && x.readyState === 'complete');
    assert(s.stateVersion === '1' && s.modelRowHidden === true, 'fault scene starts at state v1 without model row');
    await evaluate(cdp, `(() => { const e = document.querySelector('.board-point[data-x="7"][data-y="7"]'); if (!e) return false; e.click(); return true; })()`);
    s = await waitFor(cdp, 'version conflict reconciled into AI error pause', (x) => x.appState === 'ready' && x.phase === 'ai_turn'
      && x.title === 'AI 暂时无法完成思考' && x.resumeHidden === false && x.resumeText === '重试思考'
      && x.moves === '1' && x.occupied.black === 1 && x.occupied.white === 0 && x.stateVersion === '4'
      && x.noticeHidden === false && x.noticeKind === 'error' && x.noticeText.includes('引擎错误'), 12000);
    assert(s.searchHidden === false && s.searchSub.includes('引擎未能给出合法落子，请重试。'), `AI error pause wording (${s.searchTitle} / ${s.searchSub})`);
    assert(s.noticeDetail.includes('engine_failed'), `AI error detail kept for diagnostics (${s.noticeDetail})`);
    const faultShot = await writeShot(cdp, args.outDir, 'p3a-fault-ai-error-a-ink.png');
    await clickTestId(cdp, 'resume-ai-button');
    s = await waitFor(cdp, 'AI retry completed', (x) => x.phase === 'human_turn' && x.moves === '2'
      && x.occupied.black === 1 && x.occupied.white === 1 && x.stateVersion === '6'
      && x.lastAiHidden === false && x.lastAi.startsWith('AI 已落子'), 12000);
    assert(s.searchHidden === true && s.resumeHidden === true, 'completed retry hides the search card');
    assert(s.noticeHidden === true, 'a successful manual retry clears the stale AI error notice');
    const retryNoticeHidden = s.noticeHidden;
    const faultSummary = {
      versionConflictReconciled: true, aiOutcomeErrorPaused: true, errorNotice: true,
      retryCompleted: true, retryStateVersion: s.stateVersion, retryNoticeHidden,
    };

    const faultToken = faultGateway.token;
    await faultGateway.close();
    faultGateway = null;

    // ---------- scene 2: canonical full-board draw ----------
    drawGateway = await startGateway({
      distDir: DIST_DIR, serverBin: process.execPath, serverArgs: [FAKE_SERVER, '--scene', 'draw'],
      openBrowser: false, logger,
    });
    loaded = cdp.waitEvent('Page.loadEventFired', 20000);
    await cdp.send('Page.navigate', { url: drawGateway.browserUrl });
    await loaded.catch(() => {});
    s = await waitFor(cdp, 'draw scene ready', (x) => x.appState === 'ready' && x.phase === 'game_over' && x.title === '和棋'
      && x.readyState === 'complete', 12000);
    const drawToken = drawGateway.token;
    assert(s.moves === '25' && s.points === 25 && s.occupied.black === 13 && s.occupied.white === 12, `draw board state (${s.moves} moves, ${s.points} points, ${JSON.stringify(s.occupied)})`);
    assert(s.sub.includes('和棋') && s.sub.includes('满盘和棋') && s.badge === '已结束', `draw wording (${s.title} / ${s.sub})`);
    assert(s.newGameText === '再来一局' && s.newGamePrimary === true && s.undoPrimary === false, 'draw game offers rematch as the primary action');
    const drawShot = await writeShot(cdp, args.outDir, 'p3a-draw-a-ink.png');
    assert(!s.bodyText.includes('model_not_found') && !s.bodyText.includes('nn-preview'), 'draw UI exposes no model registry/error codes');

    await drawGateway.close();
    drawGateway = null;

    // ---------- scene 3: 200-stone long game + 80 high-frequency (40Hz) thinking updates ----------
    perfGateway = await startGateway({
      distDir: DIST_DIR, serverBin: process.execPath, serverArgs: [FAKE_SERVER, '--scene', 'perf'],
      openBrowser: false, logger,
    });
    const perfToken = perfGateway.token;
    const perfStart = Date.now();
    loaded = cdp.waitEvent('Page.loadEventFired', 20000);
    await cdp.send('Page.navigate', { url: perfGateway.browserUrl });
    await loaded.catch(() => {});
    s = await waitFor(cdp, 'long game ready', (x) => x.appState === 'ready' && x.phase === 'human_turn' && x.moves === '200'
      && x.occupied.black === 100 && x.occupied.white === 100 && x.readyState === 'complete', 12000);
    const longGameLoadMs = Date.now() - perfStart;
    assert(s.points === 225 && s.title === '轮到你落子' && s.modelRowHidden === true, '200-stone long game renders from state');
    const longShot = await writeShot(cdp, args.outDir, 'p3a-longgame-a-ink.png');
    await evaluate(cdp, `(() => {
      const card = document.querySelector('[data-testid="search-card"]');
      const stats = document.querySelector('[data-testid="search-stats"]');
      const cand = document.querySelector('[data-testid="candidate-list"]');
      const detail = document.querySelector('[data-testid="search-details-body"]');
      const perf = { updates: 0, first: 0, last: 0, longTasks: 0, maxCandidates: 0 };
      window.__fivePerf = perf;
      try { new PerformanceObserver((list) => { perf.longTasks += list.getEntries().length; }).observe({ entryTypes: ['longtask'] }); } catch (e) { /* unsupported */ }
      const record = () => {
        if (!card || card.hidden) return;
        const now = performance.now();
        if (!perf.first) perf.first = now;
        perf.last = now;
        perf.updates += 1;
        const count = cand ? cand.querySelectorAll('li').length : 0;
        if (count > perf.maxCandidates) perf.maxCandidates = count;
      };
      window.__fivePerfObs = new MutationObserver(record);
      window.__fivePerfObs.observe(stats, { childList: true, subtree: true, characterData: true });
      window.__fivePerfObs.observe(cand, { childList: true, subtree: true });
      window.__fivePerfObs.observe(detail, { childList: true, subtree: true, characterData: true });
      const point = document.querySelector('.board-point[data-legal="true"]');
      if (point) point.click();
      return true;
    })()`);
    s = await waitFor(cdp, 'high-frequency search completes', (x) => x.phase === 'human_turn' && x.moves === '202'
      && x.occupied.black === 101 && x.occupied.white === 101, 15000);
    const perf = await evaluate(cdp, `(() => { window.__fivePerfObs && window.__fivePerfObs.disconnect(); return window.__fivePerf || {}; })()`);
    assert(perf.updates >= 50 && perf.maxCandidates === 5 && (perf.last - perf.first) > 500 && perf.longTasks <= 10,
      `high-frequency progress/long-game stress (${JSON.stringify({ ...perf, spanMs: Math.round((perf.last || 0) - (perf.first || 0)) })})`);
    assert(longGameLoadMs < 5000, `200-stone board ready within 5s (${longGameLoadMs}ms)`);
    await perfGateway.close();
    perfGateway = null;

    assert(errors.length === 0, `no browser console/runtime errors in fault/perf scenes: ${JSON.stringify(errors.slice(0, 5))}`);
    const storage = await evaluate(cdp, `(() => { try { return JSON.stringify(localStorage); } catch { return ''; } })()`);
    assert(!s.url.includes(faultToken) && !s.url.includes(drawToken) && !s.url.includes(perfToken), 'URL carries no bootstrap token');
    assert(!s.bodyText.includes(drawToken) && !s.bodyText.includes(faultToken) && !s.bodyText.includes(perfToken), 'body carries no bootstrap token');
    assert(!storage.includes(drawToken) && !storage.includes(faultToken) && !storage.includes(perfToken), 'localStorage carries no bootstrap token');

    console.log(`SMOKE_FAULTS faults=${JSON.stringify(faultSummary)}`);
    console.log('SMOKE_FAULTS draw winner=draw reason=full_board moves=25 points=25 title=和棋');
    console.log(`SMOKE_FAULTS perf updates=${perf.updates} spanMs=${Math.round(perf.last - perf.first)} maxCandidates=${perf.maxCandidates} longTasks=${perf.longTasks} longGameLoadMs=${longGameLoadMs}`);
    console.log(`SMOKE_FAULTS screenshots=${faultShot} | ${drawShot} | ${longShot}`);
    console.log('SMOKE_FAULTS PASS');
  } catch (err) {
    failure = err;
    console.error('SMOKE_FAULTS FAIL: ' + String(err?.stack ?? err));
    if (errors.length) console.error('SMOKE_FAULTS browser errors: ' + JSON.stringify(errors.slice(0, 8)));
  } finally {
    try { cdp?.close(); } catch { /* ignore */ }
    if (browser) { try { browser.kill(); } catch { /* ignore */ } await sleep(300); }
    try { await faultGateway?.close(); } catch { /* ignore */ }
    try { await drawGateway?.close(); } catch { /* ignore */ }
    try { await perfGateway?.close(); } catch { /* ignore */ }
    if (profile) { try { fs.rmSync(profile, { recursive: true, force: true, maxRetries: 5, retryDelay: 200 }); } catch { /* ignore */ } }
  }
  process.exit(failure ? 1 : 0);
}

main().catch((err) => { console.error('SMOKE_FAULTS FAIL: ' + String(err?.stack ?? err)); process.exit(1); });
