import { spawn } from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';
import os from 'node:os';
import { fileURLToPath, pathToFileURL } from 'node:url';

const here = path.dirname(fileURLToPath(import.meta.url));
const chromeCandidates = [
  process.env.CHROME_PATH,
  'C:/Program Files/Google/Chrome/Application/chrome.exe',
  'C:/Program Files (x86)/Google/Chrome/Application/chrome.exe',
  'C:/Program Files (x86)/Microsoft/Edge/Application/msedge.exe',
  'C:/Program Files/Microsoft/Edge/Application/msedge.exe'
].filter(Boolean);
const chrome = chromeCandidates.find((p) => fs.existsSync(p));
if (!chrome) {
  console.error('Chrome/Edge not found. Set CHROME_PATH to the browser executable.');
  process.exit(2);
}
const port = 9333;
const profile = fs.mkdtempSync(path.join(os.tmpdir(), 'five-cdp-'));
const base = pathToFileURL(path.resolve(here, '..') + path.sep).href;
const files = ['direction-a-ink.html', 'direction-b-studio.html', 'direction-c-instrument.html'];
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

const proc = spawn(chrome, [
  '--headless=new', '--disable-gpu', '--hide-scrollbars', '--no-first-run', '--no-default-browser-check',
  '--remote-debugging-port=' + port, '--user-data-dir=' + profile, '--window-size=1440,900', 'about:blank'
], { stdio: 'ignore' });

let ws;
let seq = 0;
const pending = new Map();
const events = [];
try {
  let wsUrl = null;
  for (let i = 0; i < 60 && !wsUrl; i++) {
    try {
      const r = await fetch('http://127.0.0.1:' + port + '/json/list');
      const list = await r.json();
      const page = list.find((t) => t.type === 'page');
      if (page) wsUrl = page.webSocketDebuggerUrl;
    } catch (e) { /* retry */ }
    if (!wsUrl) await sleep(250);
  }
  if (!wsUrl) throw new Error('no devtools page target');

  ws = new WebSocket(wsUrl);
  await new Promise((res, rej) => { ws.onopen = res; ws.onerror = rej; });
  ws.onmessage = (ev) => {
    const msg = JSON.parse(ev.data);
    if (msg.id) {
      const p = pending.get(msg.id);
      if (p) { pending.delete(msg.id); if (msg.error) p.reject(new Error(msg.error.message)); else p.resolve(msg.result); }
    } else {
      events.push(msg);
    }
  };
  const send = (method, params = {}) => new Promise((resolve, reject) => {
    const id = ++seq;
    pending.set(id, { resolve, reject });
    ws.send(JSON.stringify({ id, method, params }));
  });
  const evaluate = async (expression) => {
    const r = await send('Runtime.evaluate', { expression, returnByValue: true, awaitPromise: true });
    if (r.exceptionDetails) throw new Error('page exception: ' + JSON.stringify(r.exceptionDetails.exception || r.exceptionDetails));
    return r.result.value;
  };

  await send('Runtime.enable');
  await send('Page.enable');
  await send('Log.enable');

  const pageChecks = [
    ['scenes', `
      (() => {
        const res = {};
        for (const b of document.querySelectorAll('[data-scene-btn]')) {
          b.click();
          const s = document.body.dataset.scene;
          const vis = (sel) => { const el = document.querySelector(sel); return !!el && !el.hidden && getComputedStyle(el).display !== 'none'; };
          res[s] = {
            sceneBtn: b.dataset.sceneBtn,
            modal: vis('.modal-backdrop'),
            thinking: vis('.thinking-card'),
            result: vis('.result-card'),
            analysis: vis('.analysis-card'),
            notice: vis('.notice'),
            undoDisabled: document.querySelector('#btnUndo') ? document.querySelector('#btnUndo').disabled : null,
            nav: Array.from(document.querySelectorAll('.nav-item')).filter(x => x.classList.contains('active')).map(x => x.dataset.nav).join(','),
            moves: document.querySelectorAll('#movesList .move-row').length,
            candidates: document.querySelectorAll('#candsThinking .cand-row').length + '+' + document.querySelectorAll('#candsReview .cand-row').length
          };
        }
        return res;
      })()
    `],
    ['flows', `
      (() => {
        const log = [];
        document.querySelector('[data-scene-btn="turn"]').click();
        document.querySelector('[data-action="settings"]').click();
        log.push(['newgame->settings', document.body.dataset.scene]);
        document.querySelector('.stab[data-tab="general"]').click();
        log.push(['tab-general', document.querySelector('[data-pane="general"]').hidden, document.querySelector('[data-pane="game"]').hidden]);
        document.querySelector('.stab[data-tab="ai"]').click();
        log.push(['tab-ai', document.querySelector('[data-pane="ai"]').hidden, document.querySelector('[data-pane="general"]').hidden]);
        const seg = document.querySelector('[data-pane="game"] .seg');
        const before = Array.from(seg.querySelectorAll('button')).findIndex(x => x.classList.contains('on'));
        document.querySelector('.stab[data-tab="game"]').click();
        seg.querySelectorAll('button')[1].click();
        const after = Array.from(seg.querySelectorAll('button')).findIndex(x => x.classList.contains('on'));
        log.push(['seg-on', before, after]);
        document.querySelector('#dlgCancel').click();
        log.push(['cancel->', document.body.dataset.scene]);
        document.querySelector('[data-scene-btn="won"]').click();
        document.querySelector('.result-actions [data-action="review"]').click();
        log.push(['reviewBtn->', document.body.dataset.scene]);
        document.querySelector('[data-nav="play"]').click();
        log.push(['nav-play->', document.body.dataset.scene]);
        document.querySelector('[data-scene-btn="thinking"]').click();
        document.querySelector('#btnCancel').click();
        log.push(['cancelThink->', document.body.dataset.scene]);
        document.querySelector('[data-scene-btn="turn"]').click();
        return log;
      })()
    `],
    ['canvas', `
      (() => {
        const c = document.querySelector('#board');
        const ctx = c.getContext('2d');
        const d = ctx.getImageData(Math.floor(c.width * 0.5), Math.floor(c.height * 0.5), 1, 1).data;
        const d2 = ctx.getImageData(Math.floor(c.width * 0.15), Math.floor(c.height * 0.15), 1, 1).data;
        return { size: c.width, center: Array.from(d), corner: Array.from(d2), controls: document.querySelectorAll('.wctl i').length };
      })()
    `]
  ];

  let failed = 0;
  for (const f of files) {
    events.length = 0;
    await send('Page.navigate', { url: base + f + '?scene=turn' });
    await sleep(1600);
    const title = await evaluate('document.title');
    console.log('\n=== ' + f + ' — ' + title);
    for (const [label, expr] of pageChecks) {
      const out = await evaluate(expr);
      console.log('[' + label + '] ' + JSON.stringify(out));
    }
    const bad = events.filter((m) =>
      m.method === 'Runtime.exceptionThrown' ||
      (m.method === 'Runtime.consoleAPICalled' && m.params.type === 'error') ||
      (m.method === 'Log.entryAdded' && ['error'].includes(m.params.entry.level))
    );
    console.log('runtimeErrors=' + bad.length);
    if (bad.length) { failed++; console.log(JSON.stringify(bad.map((m) => m.params), null, 2).slice(0, 2000)); }
  }
  console.log('\nFAILED_FILES=' + failed);
  process.exitCode = failed ? 1 : 0;
} catch (err) {
  console.error('TEST ERROR', err);
  process.exitCode = 2;
} finally {
  try { if (ws) ws.close(); } catch (e) {}
  try { proc.kill(); } catch (e) {}
  await sleep(300);
  try { fs.rmSync(profile, { recursive: true, force: true }); } catch (e) {}
}
