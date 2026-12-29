// five · P3 skin-shell check (v0.3) — optional design-time self-check, zero npm dependencies.
// Verifies: same DOM/scene across skins, CSS var + Canvas render switch, localStorage persistence/fallback,
// settings skin picker, and saves a settings screenshot. Usage: node check-skin-shell.mjs
import { spawn } from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';
import os from 'node:os';
import { fileURLToPath, pathToFileURL } from 'node:url';

const here = path.dirname(fileURLToPath(import.meta.url));
const mockupsDir = path.resolve(here, '..');
const designDir = path.resolve(mockupsDir, '..');
const htmlUrl = pathToFileURL(path.join(mockupsDir, 'skin-shell-v0.3.html')).href;
const chromeCandidates = [
  process.env.CHROME_PATH,
  'C:/Program Files/Google/Chrome/Application/chrome.exe',
  'C:/Program Files (x86)/Google/Chrome/Application/chrome.exe',
  'C:/Program Files (x86)/Microsoft/Edge/Application/msedge.exe',
  'C:/Program Files/Microsoft/Edge/Application/msedge.exe'
].filter(Boolean);
const chrome = chromeCandidates.find((p) => fs.existsSync(p));
if (!chrome) { console.error('Chrome/Edge not found; set CHROME_PATH'); process.exit(2); }
const port = 9343;
const profile = fs.mkdtempSync(path.join(os.tmpdir(), 'five-skin-'));
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
let failures = 0;
const check = (name, cond, detail) => { console.log((cond ? 'OK   ' : 'FAIL ') + name + (detail !== undefined ? ' — ' + detail : '')); if (!cond) failures++; };

const proc = spawn(chrome, ['--headless=new', '--disable-gpu', '--hide-scrollbars', '--no-first-run',
  '--remote-debugging-port=' + port, '--user-data-dir=' + profile, '--window-size=1440,900', 'about:blank'], { stdio: 'ignore' });
let ws; let seq = 0; const pending = new Map(); const events = [];
try {
  let wsUrl = null;
  for (let i = 0; i < 60 && !wsUrl; i++) {
    try {
      const list = await (await fetch('http://127.0.0.1:' + port + '/json/list')).json();
      const page = list.find((t) => t.type === 'page');
      if (page) wsUrl = page.webSocketDebuggerUrl;
    } catch (e) {}
    if (!wsUrl) await sleep(250);
  }
  if (!wsUrl) throw new Error('no devtools page target');
  ws = new WebSocket(wsUrl);
  await new Promise((res, rej) => { ws.onopen = res; ws.onerror = rej; });
  ws.onmessage = (ev) => {
    const m = JSON.parse(ev.data);
    if (m.id) { const p = pending.get(m.id); if (p) { pending.delete(m.id); m.error ? p.reject(new Error(m.error.message)) : p.resolve(m.result); } }
    else events.push(m);
  };
  const send = (method, params = {}) => new Promise((resolve, reject) => { const id = ++seq; pending.set(id, { resolve, reject }); ws.send(JSON.stringify({ id, method, params })); });
  const ev = async (expression) => {
    const r = await send('Runtime.evaluate', { expression, returnByValue: true, awaitPromise: true });
    if (r.exceptionDetails) throw new Error(JSON.stringify(r.exceptionDetails));
    return r.result.value;
  };
  const nav = async (url, wait = 1500) => { await send('Page.navigate', { url }); await sleep(wait); };
  await send('Runtime.enable'); await send('Page.enable'); await send('Log.enable');

  await nav(htmlUrl + '?scene=turn&theme=a-ink');
  const snapshot = () => ev(`(() => {
    const c = document.querySelector('#board'); const ctx = c.getContext('2d');
    const px = Array.from(ctx.getImageData(Math.floor(c.width * 0.12), Math.floor(c.height * 0.12), 1, 1).data);
    const cs = getComputedStyle(document.body);
    return {
      skin: document.body.dataset.skin, scene: document.body.dataset.scene,
      accent: cs.getPropertyValue('--accent').trim(), muted: cs.getPropertyValue('--muted').trim(),
      mark: document.querySelector('.brand-mark').textContent.trim(),
      stored: localStorage.getItem('five.theme_id'),
      domNodes: document.querySelectorAll('.app *').length,
      cards: document.querySelectorAll('.app .card').length, buttons: document.querySelectorAll('button').length,
      navActive: (document.querySelector('.nav-item.active') || {}).textContent,
      canvasPixel: px
    };
  })()`);

  const expected = { 'a-ink': ['#B23A2C', '五', '#746858'], 'b-studio': ['#2F5BFF', '5', '#667080'], 'c-instrument': ['#6FD3E8', '5', '#8595A8'] };
  const snaps = {};
  for (const id of ['a-ink', 'b-studio', 'c-instrument']) {
    await ev(`document.querySelector('[data-skin-btn="${id}"]').click()`);
    await sleep(450);
    const s = await snapshot();
    snaps[id] = s;
    check('skin switch ' + id + ' → data-skin', s.skin === id, s.skin);
    check('skin switch ' + id + ' → brand mark ' + expected[id][1], s.mark === expected[id][1], s.mark);
    check('skin switch ' + id + ' → CSS var --accent', s.accent.toLowerCase() === expected[id][0].toLowerCase(), s.accent);
    check('skin switch ' + id + ' → CSS var --muted', s.muted.toLowerCase() === expected[id][2].toLowerCase(), s.muted);
    check('skin switch ' + id + ' → persisted five.theme_id', s.stored === id, s.stored);
    check('skin switch ' + id + ' → scene unchanged', s.scene === 'turn', s.scene);
  }
  check('same DOM node count across skins', snaps['a-ink'].domNodes === snaps['b-studio'].domNodes && snaps['b-studio'].domNodes === snaps['c-instrument'].domNodes, snaps['a-ink'].domNodes + '/' + snaps['b-studio'].domNodes + '/' + snaps['c-instrument'].domNodes);
  check('same card/button counts across skins', snaps['a-ink'].cards === snaps['c-instrument'].cards && snaps['a-ink'].buttons === snaps['c-instrument'].buttons, 'cards=' + snaps['a-ink'].cards + ' buttons=' + snaps['a-ink'].buttons);
  check('canvas render differs across skins', JSON.stringify(snaps['a-ink'].canvasPixel) !== JSON.stringify(snaps['c-instrument'].canvasPixel), snaps['a-ink'].canvasPixel.join(',') + ' vs ' + snaps['c-instrument'].canvasPixel.join(','));

  // persistence: reload without ?theme → last skin (c-instrument) from localStorage
  await nav(htmlUrl + '?scene=turn');
  let s = await snapshot();
  check('reload uses persisted skin', s.skin === 'c-instrument', s.skin);
  check('reload keeps scene query', s.scene === 'turn', s.scene);

  // invalid theme in URL (and no stored skin) → fallback a-ink
  await ev(`localStorage.removeItem('five.theme_id')`);
  await nav(htmlUrl + '?scene=turn&theme=bogus');
  s = await snapshot();
  check('unknown theme falls back to default a-ink', s.skin === 'a-ink', s.skin);

  // settings → 通用与外观 skin picker, plus capture screenshot with c-instrument selected
  await nav(htmlUrl + '?clean=1&scene=settings&theme=c-instrument');
  await ev(`document.querySelector('.stab[data-tab="general"]').click()`);
  await sleep(500);
  const picker = await ev(`(() => {
    const pane = document.querySelector('[data-pane="general"]');
    const seg = document.querySelector('#skinSeg');
    return { paneVisible: !!pane && !pane.hidden, options: Array.from(seg.querySelectorAll('button')).map(b => b.dataset.skinChoice + ':' + b.classList.contains('on')) };
  })()`);
  check('settings general pane visible', picker.paneVisible === true);
  check('skin picker has 3 options, c selected', picker.options.join('|') === 'a-ink:false|b-studio:false|c-instrument:true', picker.options.join('|'));
  const shot = await send('Page.captureScreenshot', { format: 'png', clip: { x: 0, y: 0, width: 1440, height: 900, scale: 1 }, captureBeyondViewport: false });
  const pickerPath = path.join(designDir, 'screenshots', 'skin-v0.3-skin-picker.png');
  fs.writeFileSync(pickerPath, Buffer.from(shot.data, 'base64'));
  console.log('saved ' + pickerPath + ' (' + fs.statSync(pickerPath).size + ' B)');
  await ev(`document.querySelector('[data-skin-choice="a-ink"]').click()`);
  await sleep(450);
  s = await snapshot();
  check('settings skin picker switches to a-ink', s.skin === 'a-ink' && s.stored === 'a-ink', s.skin + '/' + s.stored);

  const bad = events.filter((m) => m.method === 'Runtime.exceptionThrown' || (m.method === 'Log.entryAdded' && m.params.entry.level === 'error') || (m.method === 'Runtime.consoleAPICalled' && m.params.type === 'error'));
  check('runtime errors = 0', bad.length === 0, String(bad.length));
  if (bad.length) console.log(JSON.stringify(bad.map((b) => b.params), null, 2).slice(0, 1500));
  console.log('SKIN_SHELL ' + (failures === 0 ? 'PASS' : 'FAIL') + ' failures=' + failures);
  process.exitCode = failures ? 1 : 0;
} catch (e) {
  console.error('CHECK ERROR', e);
  process.exitCode = 2;
} finally {
  try { if (ws) ws.close(); } catch (e) {}
  try { proc.kill(); } catch (e) {}
  await sleep(300);
  try { fs.rmSync(profile, { recursive: true, force: true }); } catch (e) {}
}
