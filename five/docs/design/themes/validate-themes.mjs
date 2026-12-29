#!/usr/bin/env node
// five · Theme/Token Contract v1 — zero-dependency design-time validator (docs/design, not production code)
// Usage: node validate-themes.mjs [--json]
// Checks: required fields/types, unique ids, fallbacks, assets, WCAG contrast for text/focus tokens,
// and reports stone/marker contrast vs board (white stones on light boards / black stones on dark board).
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const here = path.dirname(fileURLToPath(import.meta.url));
const files = ['a-ink.theme.v1.json', 'b-studio.theme.v1.json', 'c-instrument.theme.v1.json'];
// P3a F4: built-in skins ship the optional brandMark.glyph; clients fall back to 五 when absent.
const expectedGlyph = { 'a-ink': '五', 'b-studio': '5', 'c-instrument': '5' };
const jsonOut = process.argv.includes('--json');
const failures = [];
const report = [];

const fail = (theme, msg) => failures.push({ theme, msg });
const get = (o, p) => p.split('.').reduce((a, k) => (a == null ? undefined : a[k]), o);
const isObj = (v) => v && typeof v === 'object' && !Array.isArray(v);

// ---- color math ----
function parseColor(s) {
  if (typeof s !== 'string') return null;
  const t = s.trim();
  let m = /^#([0-9a-fA-F]{3,8})$/.exec(t);
  if (m) {
    let h = m[1];
    if (h.length === 3 || h.length === 4) h = h.split('').map((c) => c + c).join('');
    if (h.length !== 6 && h.length !== 8) return null;
    return [parseInt(h.slice(0, 2), 16), parseInt(h.slice(2, 4), 16), parseInt(h.slice(4, 6), 16), h.length === 8 ? parseInt(h.slice(6, 8), 16) / 255 : 1];
  }
  m = /^rgba?\(\s*([0-9.]+)\s*,\s*([0-9.]+)\s*,\s*([0-9.]+)(?:\s*,\s*([0-9.]+))?\s*\)$/.exec(t);
  if (m) return [+m[1], +m[2], +m[3], m[4] == null ? 1 : +m[4]];
  return null;
}
const over = (fg, bg) => {
  const a = fg[3];
  return [fg[0] * a + bg[0] * (1 - a), fg[1] * a + bg[1] * (1 - a), fg[2] * a + bg[2] * (1 - a), 1];
};
const lum = (c) => {
  const f = (v) => { v /= 255; return v <= 0.04045 ? v / 12.92 : Math.pow((v + 0.055) / 1.055, 2.4); };
  return 0.2126 * f(c[0]) + 0.7152 * f(c[1]) + 0.0722 * f(c[2]);
};
const contrast = (fg, bg) => {
  const a = parseColor(fg), b = parseColor(bg);
  if (!a || !b) return null;
  const base = b[3] < 1 ? over(b, [255, 255, 255, 1]) : b;
  const f = a[3] < 1 ? over(a, base) : a;
  const l1 = lum(f), l2 = lum(base);
  return (Math.max(l1, l2) + 0.05) / (Math.min(l1, l2) + 0.05);
};
const r2 = (n) => (n == null ? null : Math.round(n * 100) / 100);

// ---- required keys ----
const requiredTop = ['contract', 'schema_version', 'theme_id', 'version', 'name', 'preferred_scheme', 'tokens', 'assets', 'fallbacks'];
const requiredTokenGroups = ['color', 'font', 'spacing', 'radius', 'shadow', 'motion', 'focus', 'background', 'board', 'components'];
const requiredColor = ['bg.app.base', 'bg.app.glowTop', 'bg.app.glowBottom', 'bg.app.gradientStart', 'bg.app.gradientEnd', 'bg.titlebar', 'surface.panel', 'surface.panelTop', 'surface.panelBottom', 'surface.raised', 'surface.input', 'surface.scrim', 'text.primary', 'text.secondary', 'text.muted', 'text.onAccent', 'border.subtle', 'border.strong', 'border.dashed', 'accent.primary', 'accent.hover', 'accent.soft', 'accent.border', 'state.ok', 'state.okSoft', 'state.warning', 'state.warningSoft', 'state.warningBorder', 'state.warningText', 'state.danger', 'state.info', 'state.infoSoft', 'rowCurrent', 'selection'];
const requiredComponents = ['titlebar', 'brandMark', 'brandWord', 'brandTag', 'nav', 'card', 'status', 'chip', 'button', 'result', 'input', 'dialog', 'moves', 'switch', 'tag'];
const requiredBoard = ['margin', 'material', 'texture', 'wood', 'frame', 'grid', 'stars', 'coordinates', 'stones', 'shadow', 'lastMove', 'candidates', 'hint', 'win', 'foul', 'numbers'];
const requiredFontScale = ['display', 'title', 'heading', 'body', 'small', 'micro', 'data', 'dataSmall'];
const fallbackKeys = ['missingFont', 'missingTexture', 'missingAsset', 'missingTheme', 'reducedMotion'];

// text/focus contrast pairs (WCAG 2.x): [fg, bg, min, name]
const contrastPairs = [
  ['text.primary', 'surface.panel', 4.5, '正文主色 / 面板'],
  ['text.primary', 'bg.app.base', 4.5, '正文主色 / 应用底色'],
  ['text.secondary', 'surface.panel', 4.5, '辅助文字 / 面板'],
  ['text.secondary', 'bg.app.base', 4.5, '辅助文字 / 应用底色'],
  ['accent.primary', 'surface.panel', 4.5, '强调色文字/图标 / 面板'],
  ['text.onAccent', 'accent.primary', 4.5, '强调色上的文字 / 强调色'],
  ['state.warningText', 'surface.panel', 4.5, '警示文字 / 面板'],
  ['state.ok', 'surface.panel', 3.0, '成功指示 / 面板'],
  ['state.danger', 'surface.panel', 3.0, '危险指示 / 面板'],
  ['state.info', 'surface.panel', 3.0, '信息指示 / 面板'],
  ['focus.ringColor', 'surface.panel', 3.0, '焦点环 / 面板'],
  ['focus.ringColor', 'bg.app.base', 3.0, '焦点环 / 应用底色']
];

const themes = [];
for (const f of files) {
  const p = path.join(here, f);
  let t;
  try { t = JSON.parse(fs.readFileSync(p, 'utf8').replace(/^\uFEFF/, '')); } catch (e) { failures.push({ theme: f, msg: 'JSON parse: ' + e.message }); continue; }
  themes.push(t);
  const id = t.theme_id || f;
  for (const k of requiredTop) if (!(k in t)) fail(id, 'missing top-level: ' + k);
  if (t.contract !== 'five.theme/v1') fail(id, 'contract must be five.theme/v1');
  if (t.schema_version !== 1) fail(id, 'schema_version must be 1');
  if (!/^[a-z0-9][a-z0-9-]{1,31}$/.test(t.theme_id || '')) fail(id, 'theme_id format');
  if (!/^[0-9]+\.[0-9]+\.[0-9]+$/.test(t.version || '')) fail(id, 'version must be semver');
  if (!t.name) fail(id, 'name required');
  if (!['light', 'dark'].includes(t.preferred_scheme)) fail(id, 'preferred_scheme must be light|dark');
  if (!isObj(t.tokens)) fail(id, 'tokens object required'); else {
    for (const g of requiredTokenGroups) if (!isObj(t.tokens[g])) fail(id, 'missing token group: ' + g);
    const tok = t.tokens;
    for (const k of requiredColor) if (typeof get(tok, 'color.' + k) !== 'string') fail(id, 'missing color token: ' + k);
    for (const k of requiredFontScale) {
      const s = get(tok, 'font.scale.' + k);
      if (!isObj(s) || typeof s.sizePx !== 'number' || typeof s.weight !== 'number' || typeof s.family !== 'string') fail(id, 'font.scale.' + k + ' invalid');
    }
    if (!isObj(tok.font.families) || !tok.font.families.display || !tok.font.families.ui || !tok.font.families.mono) fail(id, 'font.families incomplete');
    for (const k of ['unit', 'scale', 'titlebarHeight', 'workspaceGap', 'workspaceGapCompact', 'sidebarWidth', 'sidebarWidthCompact', 'workspacePadding', 'cardPaddingX', 'cardPaddingY', 'sidebarGap', 'controlHeight']) if (tok.spacing[k] === undefined) fail(id, 'missing spacing.' + k);
    for (const k of ['xs', 'sm', 'md', 'lg', 'xl', 'boardFrame', 'boardCanvas', 'pill']) if (typeof tok.radius[k] !== 'number') fail(id, 'missing radius.' + k);
    for (const k of ['flat', 'raised', 'overlay', 'board']) if (typeof tok.shadow[k] !== 'string') fail(id, 'missing shadow.' + k);
    for (const k of ['instant', 'fast', 'base', 'emphasis', 'thinkingPulse']) if (typeof get(tok, 'motion.durationMs.' + k) !== 'number') fail(id, 'missing motion.durationMs.' + k);
    if (!Array.isArray(tok.motion.easing.standard) || !Array.isArray(tok.motion.easing.decelerate)) fail(id, 'motion.easing arrays required');
    if (tok.motion.reducedMotion !== 'collapse') fail(id, 'motion.reducedMotion must be collapse');
    if (typeof tok.focus.ringColor !== 'string' || typeof tok.focus.haloColor !== 'string' || !(tok.focus.widthPx >= 2)) fail(id, 'focus tokens invalid');
    for (const k of ['pattern', 'patternToken', 'opacity', 'asset', 'fallback']) if (tok.background[k] === undefined) fail(id, 'missing background.' + k);
    for (const k of requiredBoard) if (tok.board[k] === undefined) fail(id, 'missing board.' + k);
    for (const k of ['black', 'white']) for (const c of (k === 'black' ? ['highlight', 'mid', 'low', 'rim'] : ['highlight', 'mid', 'low', 'stroke'])) if (get(tok, 'board.stones.' + k + '.' + c) === undefined) fail(id, 'missing board.stones.' + k + '.' + c);
    if (!('edgeLight' in (tok.board.stones.black || {}))) fail(id, 'missing board.stones.black.edgeLight (may be null)');
    for (const k of ['color', 'ring', 'radius']) if (get(tok, 'board.lastMove.' + k) === undefined) fail(id, 'missing board.lastMove.' + k);
    for (const k of ['color', 'soft', 'fillStrong', 'text', 'softText']) if (get(tok, 'board.candidates.' + k) === undefined) fail(id, 'missing board.candidates.' + k);
    for (const k of ['color', 'halo']) if (get(tok, 'board.hint.' + k) === undefined) fail(id, 'missing board.hint.' + k);
    for (const k of ['color', 'glow', 'ring']) if (get(tok, 'board.win.' + k) === undefined) fail(id, 'missing board.win.' + k);
    for (const k of ['color', 'halo']) if (get(tok, 'board.foul.' + k) === undefined) fail(id, 'missing board.foul.' + k);
    for (const k of requiredComponents) if (!isObj(tok.components[k])) fail(id, 'missing components.' + k);
    const brandMark = tok.components.brandMark;
    if (isObj(brandMark) && 'glyph' in brandMark) {
      if (typeof brandMark.glyph !== 'string' || !/^\S{1,4}$/.test(brandMark.glyph)) fail(id, 'components.brandMark.glyph must be 1-4 non-whitespace characters');
      else if (brandMark.glyph !== expectedGlyph[id]) fail(id, 'components.brandMark.glyph must be ' + JSON.stringify(expectedGlyph[id]) + ' for built-in skin');
    } else {
      fail(id, 'components.brandMark.glyph missing in built-in skin (Theme v1 field is optional and falls back to 五; built-ins must ship it)');
    }
  }
  if (!isObj(t.assets) || !Array.isArray(t.assets.textures) || !Array.isArray(t.assets.fonts)) fail(id, 'assets.textures/fonts required');
  if (!isObj(t.fallbacks)) fail(id, 'fallbacks object required'); else for (const k of fallbackKeys) if (typeof t.fallbacks[k] !== 'string' || !t.fallbacks[k]) fail(id, 'fallbacks.' + k + ' required');
}

// uniqueness
const ids = themes.map((t) => t.theme_id);
const dup = ids.filter((x, i) => ids.indexOf(x) !== i);
if (dup.length) failures.push({ theme: '*', msg: 'duplicate theme_id: ' + dup.join(',') });
if (!ids.includes('a-ink')) failures.push({ theme: '*', msg: 'default theme a-ink missing' });

// ---- per-theme checks / contrast tables ----
for (const t of themes) {
  const id = t.theme_id;
  const tok = t.tokens || {};
  // contrast pairs use short color paths (e.g. "text.primary") or explicit group paths (e.g. "focus.ringColor")
  const pairValue = (p) => {
    const direct = get(tok, p);
    return direct !== undefined ? direct : get(tok, 'color.' + p);
  };
  const rows = [];
  for (const [fgP, bgP, min, label] of contrastPairs) {
    const fg = pairValue(fgP), bg = pairValue(bgP);
    const c = contrast(fg, bg);
    const ok = c != null && c >= min;
    if (!ok) fail(id, `contrast ${fgP} on ${bgP} = ${r2(c)} < ${min}`);
    rows.push({ pair: fgP + ' / ' + bgP, label, ratio: r2(c), min, ok });
  }
  const mutedPanel = contrast(tok.color.text.muted, tok.color.surface.panel);
  const board = {
    '黑子中调 / 盘面基色': r2(contrast(tok.board.stones.black.mid, tok.board.wood.base)),
    '黑子中调 / 盘面亮部': r2(contrast(tok.board.stones.black.mid, tok.board.wood.highlight)),
    '白子中调 / 盘面基色': r2(contrast(tok.board.stones.white.mid, tok.board.wood.base)),
    '白子中调 / 盘面亮部': r2(contrast(tok.board.stones.white.mid, tok.board.wood.highlight)),
    '黑子边缘光 / 盘面亮部': r2(contrast(tok.board.stones.black.edgeLight, tok.board.wood.highlight)),
    '网格 / 盘面基色': r2(contrast(tok.board.grid.color, tok.board.wood.base)),
    '末手点 / 盘面基色': r2(contrast(tok.board.lastMove.color, tok.board.wood.base)),
    '候选环 / 盘面基色': r2(contrast(tok.board.candidates.color, tok.board.wood.base)),
    '胜利线 / 盘面基色': r2(contrast(tok.board.win.color, tok.board.wood.base)),
    '提示环 / 盘面基色': r2(contrast(tok.board.hint.color, tok.board.wood.base)),
    '禁手 × / 盘面基色': r2(contrast(tok.board.foul.color, tok.board.wood.base))
  };
  // mandatory non-color redundancy checks for stones/markers
  const blackBody = contrast(tok.board.stones.black.mid, tok.board.wood.highlight);
  const whiteBody = contrast(tok.board.stones.white.mid, tok.board.wood.highlight);
  if (blackBody != null && blackBody < 3 && !tok.board.stones.black.edgeLight) fail(id, 'dark/low-contrast black stone requires non-null edgeLight');
  if (whiteBody != null && whiteBody < 3 && !(tok.board.stones.white.stroke && tok.board.stones.white.stroke !== 'transparent')) fail(id, 'low-contrast white stone requires stroke');
  if (!tok.board.stones.black.rim) fail(id, 'black rim required');
  // marker contrast advisory threshold: main markers must be visually distinguishable OR carry a halo/shape
  const markerChecks = [
    ['lastMove', tok.board.lastMove.color, tok.board.lastMove.ring],
    ['candidates', tok.board.candidates.color, tok.board.candidates.fillStrong],
    ['win', tok.board.win.color, tok.board.win.ring],
    ['hint', tok.board.hint.color, tok.board.hint.halo],
    ['foul', tok.board.foul.color, tok.board.foul.halo]
  ];
  const markers = markerChecks.map(([name, color, halo]) => ({ name, color, halo: halo || null, vsBase: r2(contrast(color, tok.board.wood.base)) }));
  report.push({ theme_id: id, name: t.name, preferred_scheme: t.preferred_scheme, version: t.version, glyph: tok.components?.brandMark?.glyph ?? null, contrast: rows, mutedOnPanel: r2(mutedPanel), mutedNote: mutedPanel != null && mutedPanel < 4.5 ? 'muted 仅可用于非必要信息（契约规定）' : 'muted ≥ 4.5', board, markers });
}

// ---- print ----
if (jsonOut) {
  console.log(JSON.stringify({ ok: failures.length === 0, failures, report }, null, 2));
} else {
  for (const r of report) {
    console.log('\n=== ' + r.theme_id + ' · ' + r.name + ' (' + r.preferred_scheme + ') v' + r.version + ' ===');
    for (const c of r.contrast) console.log('  [' + (c.ok ? 'PASS' : 'FAIL') + '] ' + c.ratio + ' : ' + c.label + ' (min ' + c.min + ')');
    console.log('  [info] brandMark.glyph = ' + JSON.stringify(r.glyph));
    console.log('  [info] muted / panel = ' + r.mutedOnPanel + ' — ' + r.mutedNote);
    console.log('  board/marker contrast (advisory):');
    for (const [k, v] of Object.entries(r.board)) console.log('    ' + k + ' = ' + v);
    console.log('  markers: ' + r.markers.map((m) => m.name + '=' + m.vsBase + (m.halo ? ' (halo)' : '')).join(' | '));
  }
  console.log('\nSUMMARY themes=' + themes.length + ' failures=' + failures.length);
  for (const f of failures) console.log('  FAIL [' + f.theme + '] ' + f.msg);
}
process.exitCode = failures.length ? 1 : 0;
