#!/usr/bin/env node
// five P3a · UX Theme v1 -> copied theme JSON sources + generated TS + pre-paint boot script.
// Source: five/docs/design/themes (UX-owned, not modified; copied into five/web with provenance).
// Usage:
//   node tools/sync-themes.mjs          # copy + generate
//   node tools/sync-themes.mjs --check  # verify copies/generated outputs are in sync, do not write

import { createHash } from 'node:crypto';
import { existsSync, mkdirSync, readFileSync, writeFileSync } from 'node:fs';
import { dirname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';

const ROOT = dirname(dirname(fileURLToPath(import.meta.url))); // five/web
const FIVE_ROOT = resolve(ROOT, '..'); // five
const SOURCE_DIR = resolve(process.env.FIVE_THEME_SOURCE || join(FIVE_ROOT, 'docs', 'design', 'themes'));
const THEME_IDS = ['a-ink', 'b-studio', 'c-instrument'];
const DEFAULT_THEME_ID = 'a-ink';
const SCHEMA_FILE = 'theme.v1.schema.json';
const OUT_THEME_DIR = join(ROOT, 'src', 'theme', 'themes');
const OUT_THEMES_TS = join(ROOT, 'src', 'theme', 'themes.generated.ts');
const OUT_SCHEMA_TS = join(ROOT, 'src', 'theme', 'theme-schema.generated.ts');
const OUT_CSS_TS = join(ROOT, 'src', 'theme', 'theme-css.generated.ts');
const OUT_BOOT = join(ROOT, 'public', 'theme-boot.js');
const OUT_MANIFEST = join(OUT_THEME_DIR, 'manifest.json');
const CHECK = process.argv.includes('--check');
// In check mode without the untracked UX design source (e.g. a clean clone), verify internal
// consistency using the committed copies in src/theme/themes as input. Normal sync always reads
// the UX source; `--check` with the source present still detects design drift.
const INPUT_DIR = existsSync(SOURCE_DIR) ? SOURCE_DIR : (CHECK && existsSync(OUT_THEME_DIR) ? OUT_THEME_DIR : SOURCE_DIR);
const USING_COMMITTED_COPIES = INPUT_DIR !== SOURCE_DIR;

function fail(message) {
  console.error('THEME_SYNC FAIL: ' + message);
  process.exit(1);
}
function sha256(text) {
  return createHash('sha256').update(text, 'utf8').digest('hex');
}
function kebab(name) {
  return String(name).replace(/([a-z0-9])([A-Z])/g, '$1-$2').toLowerCase();
}
function assertRecord(v, label) {
  if (v === null || typeof v !== 'object' || Array.isArray(v)) fail(`${label} must be an object`);
  return v;
}
function pushScalar(out, key, value) {
  if (value === null || value === undefined) return;
  if (Array.isArray(value)) out[key] = value.map((v) => String(v)).join(', ');
  else out[key] = String(value);
}

function cssVarsForTheme(theme) {
  const out = {};
  const tokens = assertRecord(theme.tokens, 'tokens');

  // color.* -> --five-color-<nested path>
  const walk = (obj, prefix, path, transform) => {
    for (const [key, value] of Object.entries(obj)) {
      const nextPath = [...path, kebab(key)];
      if (value !== null && typeof value === 'object' && !Array.isArray(value)) {
        walk(value, prefix, nextPath, transform);
      } else {
        const name = `${prefix}${nextPath.join('-')}`;
        if (Array.isArray(value)) {
          value.forEach((v, i) => { const tv = transform ? transform(v, key) : v; if (tv !== null && tv !== undefined) out[`${name}-${i}`] = String(tv); });
        } else {
          const tv = transform ? transform(value, key) : value;
          if (tv !== null && tv !== undefined) out[name] = String(tv);
        }
      }
    }
  };

  walk(assertRecord(tokens.color, 'tokens.color'), '--five-color-', [], null);

  // font
  const font = assertRecord(tokens.font, 'tokens.font');
  const families = assertRecord(font.families, 'tokens.font.families');
  for (const [role, value] of Object.entries(families)) out[`--five-font-family-${kebab(role)}`] = String(value);
  const scale = assertRecord(font.scale, 'tokens.font.scale');
  for (const [role, specRaw] of Object.entries(scale)) {
    const spec = assertRecord(specRaw, `tokens.font.scale.${role}`);
    const base = `--five-font-scale-${kebab(role)}`;
    if (typeof spec.sizePx === 'number') out[`${base}-size`] = `${spec.sizePx}px`;
    if (typeof spec.lineHeight === 'number') out[`${base}-line-height`] = String(spec.lineHeight);
    if (typeof spec.weight === 'number') out[`${base}-weight`] = String(spec.weight);
    if (spec.family !== undefined) out[`${base}-family`] = `var(--five-font-family-${kebab(spec.family)})`;
    if (spec.letterSpacing !== undefined) out[`${base}-letter-spacing`] = String(spec.letterSpacing);
  }
  if (font.numericVariant !== undefined) out['--five-font-numeric-variant'] = String(font.numericVariant);

  // spacing (numeric values are px in the contract files; unitless arrays stay px strings for direct CSS use)
  walk(assertRecord(tokens.spacing, 'tokens.spacing'), '--five-space-', [], (value) => (
    typeof value === 'number' ? `${value}px` : value
  ));

  // radius (px)
  for (const [key, value] of Object.entries(assertRecord(tokens.radius, 'tokens.radius'))) {
    out[`--five-radius-${kebab(key)}`] = typeof value === 'number' ? `${value}px` : String(value);
  }
  // shadow (CSS strings)
  for (const [key, value] of Object.entries(assertRecord(tokens.shadow, 'tokens.shadow'))) {
    out[`--five-shadow-${kebab(key)}`] = String(value);
  }
  // motion
  const motion = assertRecord(tokens.motion, 'tokens.motion');
  for (const [key, value] of Object.entries(assertRecord(motion.durationMs, 'tokens.motion.durationMs'))) {
    out[`--five-motion-${kebab(key)}`] = typeof value === 'number' ? `${value}ms` : String(value);
  }
  for (const [key, value] of Object.entries(assertRecord(motion.easing, 'tokens.motion.easing'))) {
    out[`--five-motion-easing-${kebab(key)}`] = Array.isArray(value) ? `cubic-bezier(${value.join(', ')})` : String(value);
  }
  if (motion.reducedMotion !== undefined) out['--five-motion-reduced-motion'] = String(motion.reducedMotion);
  // focus
  const focus = assertRecord(tokens.focus, 'tokens.focus');
  out['--five-focus-ring'] = String(focus.ringColor);
  out['--five-focus-halo'] = String(focus.haloColor);
  out['--five-focus-width'] = `${Number(focus.widthPx)}px`;
  out['--five-focus-offset'] = `${Number(focus.offsetPx)}px`;
  out['--five-focus-style'] = String(focus.style);
  // background
  const bg = assertRecord(tokens.background, 'tokens.background');
  for (const key of ['pattern', 'patternToken', 'opacity', 'fallback']) {
    if (bg[key] !== undefined) out[`--five-bg-${kebab(key)}`] = String(bg[key]);
  }
  if (bg.asset !== null && bg.asset !== undefined) out['--five-bg-asset'] = String(bg.asset);

  // board (recursive; fields ending Px become px values; arrays join)
  walk(assertRecord(tokens.board, 'tokens.board'), '--five-board-', [], (value, key) => {
    if (typeof value === 'number' && /Px$/.test(key)) return `${value}px`;
    return value;
  });
  // components (recursive; fields ending Px become px values)
  walk(assertRecord(tokens.components, 'tokens.components'), '--five-comp-', [], (value, key) => {
    if (typeof value === 'number' && /Px$/.test(key)) return `${value}px`;
    return value;
  });

  return out;
}

function jsString(value) {
  return JSON.stringify(value);
}

if (!existsSync(INPUT_DIR)) fail(`theme source dir not found: ${SOURCE_DIR} (run with the UX design/themes directory present, or keep the committed copies in ${OUT_THEME_DIR})`);
const schemaText = readFileSync(join(INPUT_DIR, SCHEMA_FILE), 'utf8');
let schema;
try { schema = JSON.parse(schemaText); } catch (err) { fail(`theme schema JSON invalid: ${String(err?.message ?? err)}`); }

const themes = [];
const entries = [];
const cssMaps = {};
const seenIds = new Set();
for (const id of THEME_IDS) {
  const rel = `${id}.theme.v1.json`;
  const src = join(INPUT_DIR, rel);
  if (!existsSync(src)) fail(`missing theme: ${rel}`);
  const text = readFileSync(src, 'utf8');
  let theme;
  try { theme = JSON.parse(text); } catch (err) { fail(`${rel} invalid JSON: ${String(err?.message ?? err)}`); }
  if (theme.contract !== 'five.theme/v1' || theme.schema_version !== 1) fail(`${rel} contract/schema_version mismatch`);
  if (theme.theme_id !== id) fail(`${rel} theme_id ${JSON.stringify(theme.theme_id)} != ${id}`);
  if (seenIds.has(theme.theme_id)) fail(`duplicate theme_id ${theme.theme_id}`);
  seenIds.add(theme.theme_id);
  if (typeof theme.version !== 'string' || !/^\d+\.\d+\.\d+$/.test(theme.version)) fail(`${rel} invalid version`);
  if (!['light', 'dark'].includes(theme.preferred_scheme)) fail(`${rel} invalid preferred_scheme`);
  if (typeof theme.name !== 'string' || theme.name.length === 0) fail(`${rel} missing name`);
  const cssVars = cssVarsForTheme(theme);
  cssMaps[id] = cssVars;
  themes.push(theme);
  entries.push({
    themeId: theme.theme_id,
    file: rel,
    name: theme.name,
    nameEn: theme.name_en ?? null,
    version: theme.version,
    contract: theme.contract,
    preferredScheme: theme.preferred_scheme,
    default: id === DEFAULT_THEME_ID,
    source: `five/docs/design/themes/${rel}`,
    sha256: sha256(text),
    bytes: Buffer.byteLength(text, 'utf8'),
    cssVarCount: Object.keys(cssVars).length,
  });
}
if (!seenIds.has(DEFAULT_THEME_ID)) fail(`default theme ${DEFAULT_THEME_ID} missing`);

const manifest = {
  source: 'five/docs/design/themes',
  note: 'Copied from UX Theme/Token Contract v1; docs/design is not modified or staged by this tool.',
  contract: 'five.theme/v1',
  defaultThemeId: DEFAULT_THEME_ID,
  schema: { file: SCHEMA_FILE, sha256: sha256(schemaText), bytes: Buffer.byteLength(schemaText, 'utf8') },
  themes: entries,
};

const themesTs = [
  '// AUTO-GENERATED — do not edit by hand.',
  '// Source: five/docs/design/themes/*.theme.v1.json (UX Theme/Token Contract v1, copied into five/web).',
  '// Generated by five/web/tools/sync-themes.mjs. Run `npm run sync:themes` after theme updates.',
  "import type { ThemeV1 } from './contract.ts';",
  '',
  `export const DEFAULT_THEME_ID = ${jsString(DEFAULT_THEME_ID)} as const;`,
  `export const THEMES: readonly ThemeV1[] = ${JSON.stringify(themes)} as unknown as readonly ThemeV1[];`,
  `export const THEME_MANIFEST = ${JSON.stringify(manifest)} as const;`,
  '',
].join('\n');

const schemaTs = [
  '// AUTO-GENERATED — do not edit by hand.',
  `// Source: five/docs/design/themes/${SCHEMA_FILE} | sha256: ${sha256(schemaText)}`,
  `export const THEME_SCHEMA_SHA256 = ${jsString(sha256(schemaText))};`,
  `export const THEME_SCHEMA: unknown = ${JSON.stringify(schema)};`,
  '',
].join('\n');

const cssTs = [
  '// AUTO-GENERATED — do not edit by hand.',
  '// CSS custom property table for the three built-in themes, generated from the same theme JSON',
  '// consumed by the registry/CanvasTheme adapter and embedded in public/theme-boot.js.',
  '// Naming follows Theme/Token Contract v1 §4.12 (`--five-*`).',
  `export const THEME_CSS_VARS: Readonly<Record<string, Readonly<Record<string, string>>>> = ${JSON.stringify(cssMaps)} as const;`,
  '',
].join('\n');

const bootThemes = {};
for (const e of entries) {
  const pattern = themes.find((t) => t.theme_id === e.themeId)?.tokens?.background?.pattern;
  bootThemes[e.themeId] = {
    scheme: e.preferredScheme,
    pattern: typeof pattern === 'string' && pattern.length > 0 ? pattern : 'none',
    vars: cssMaps[e.themeId],
  };
}
const bootJs = [
  '// AUTO-GENERATED — do not edit by hand.',
  '// Pre-paint theme bootstrap: reads localStorage["five.theme_id"], applies CSS variables and',
  '// data-theme/data-scheme before the page body renders. No remote resources, no token handling.',
  '(function () {',
  "  'use strict';",
  `  var STORAGE_KEY = 'five.theme_id';`,
  `  var DEFAULT_THEME_ID = ${jsString(DEFAULT_THEME_ID)};`,
  `  var THEMES = ${JSON.stringify(bootThemes)};`,
  '  var id = null;',
  '  try { id = window.localStorage.getItem(STORAGE_KEY); } catch (e) { id = null; }',
  '  if (!id || !Object.prototype.hasOwnProperty.call(THEMES, id)) id = DEFAULT_THEME_ID;',
  '  var selected = THEMES[id] || THEMES[DEFAULT_THEME_ID];',
  '  if (!selected) return;',
  '  var root = document.documentElement;',
  "  root.setAttribute('data-theme', id);",
  "  root.setAttribute('data-scheme', selected.scheme);",
  "  root.setAttribute('data-pattern', selected.pattern || 'none');",
  '  root.style.colorScheme = selected.scheme;',
  '  var vars = selected.vars;',
  '  for (var key in vars) {',
  '    if (Object.prototype.hasOwnProperty.call(vars, key)) root.style.setProperty(key, vars[key]);',
  '  }',
  '})();',
  '',
].join('\n');

const expectedFiles = new Map();
for (const id of THEME_IDS) {
  const rel = `${id}.theme.v1.json`;
  expectedFiles.set(join(OUT_THEME_DIR, rel), readFileSync(join(INPUT_DIR, rel), 'utf8'));
}
expectedFiles.set(join(OUT_THEME_DIR, SCHEMA_FILE), schemaText);
expectedFiles.set(OUT_MANIFEST, JSON.stringify(manifest, null, 2) + '\n');
expectedFiles.set(OUT_THEMES_TS, themesTs);
expectedFiles.set(OUT_SCHEMA_TS, schemaTs);
expectedFiles.set(OUT_CSS_TS, cssTs);
expectedFiles.set(OUT_BOOT, bootJs);

if (CHECK) {
  const mismatches = [];
  for (const [p, want] of expectedFiles) {
    if (!existsSync(p)) mismatches.push(`${p}: missing`);
    else if (readFileSync(p, 'utf8') !== want) mismatches.push(`${p}: out of date`);
  }
  if (mismatches.length) {
    for (const m of mismatches) console.error('THEME_SYNC MISMATCH: ' + m);
    console.error('Run `npm run sync:themes` and review the generated diff.');
    process.exit(1);
  }
  console.log(`THEME_CHECK PASS themes=${entries.map((e) => e.themeId).join(',')} default=${DEFAULT_THEME_ID} source=${USING_COMMITTED_COPIES ? 'committed-copies (design source absent)' : SOURCE_DIR}`);
} else {
  mkdirSync(OUT_THEME_DIR, { recursive: true });
  mkdirSync(dirname(OUT_BOOT), { recursive: true });
  for (const [p, text] of expectedFiles) writeFileSync(p, text, 'utf8');
  console.log(`THEME_SYNC wrote ${OUT_THEME_DIR}`);
  console.log(`THEME_SYNC themes=${entries.map((e) => `${e.themeId}@${e.version}(${e.preferredScheme})`).join(', ')} default=${DEFAULT_THEME_ID}`);
  console.log(`THEME_SYNC cssVars=${entries.map((e) => `${e.themeId}:${e.cssVarCount}`).join(', ')}`);
}
