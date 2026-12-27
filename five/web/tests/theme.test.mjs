import test from 'node:test';
import assert from 'node:assert/strict';
import { createHash } from 'node:crypto';
import { readFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import { validate } from '../src/protocol/validate-schema.ts';
import { DEFAULT_THEME_ID, THEMES, THEME_MANIFEST } from '../src/theme/themes.generated.ts';
import { THEME_SCHEMA } from '../src/theme/theme-schema.generated.ts';
import { THEME_CSS_VARS } from '../src/theme/theme-css.generated.ts';
import { ThemeRegistry } from '../src/theme/theme-registry.ts';
import { ThemeController } from '../src/theme/theme-controller.ts';
import { themeToCanvasTheme } from '../src/theme/canvas-theme.ts';
import { DEFAULT_BRAND_GLYPH, resolveBrandGlyph } from '../src/theme/brand-mark.ts';
import { resolveComponentFontFamily, resolveRoleFamily } from '../src/theme/font-role.ts';
import {
  THEME_STORAGE_KEY,
  readStoredThemeId,
  resolveThemeSelection,
  writeStoredThemeId,
} from '../src/theme/persistence.ts';

const webRoot = fileURLToPath(new URL('../', import.meta.url));

function fakeStorage(initial = {}) {
  const map = new Map(Object.entries(initial));
  return {
    map,
    getItem(key) { return map.has(key) ? map.get(key) : null; },
    setItem(key, value) { map.set(key, String(value)); },
  };
}

test('three built-in themes are copied into five/web, hashed and valid against Theme v1 schema', () => {
  assert.equal(DEFAULT_THEME_ID, 'a-ink');
  assert.equal(THEME_MANIFEST.defaultThemeId, 'a-ink');
  assert.equal(THEME_MANIFEST.themes.length, 3);
  assert.equal(THEMES.length, 3);
  assert.deepEqual(THEMES.map((t) => t.theme_id), ['a-ink', 'b-studio', 'c-instrument']);
  assert.deepEqual(THEMES.map((t) => t.name), ['墨韵 Kaya', '澄明 Studio', '玄夜 Instrument']);
  assert.deepEqual(THEMES.map((t) => t.preferred_scheme), ['light', 'light', 'dark']);
  for (let i = 0; i < THEMES.length; i += 1) {
    assert.match(THEMES[i].version, /^\d+\.\d+\.\d+$/);
    assert.equal(THEMES[i].version, THEME_MANIFEST.themes[i].version);
  }
  assert.equal(THEME_MANIFEST.themes.filter((e) => e.default).length, 1);
  assert.equal(THEME_MANIFEST.themes.find((e) => e.default).themeId, 'a-ink');

  for (let i = 0; i < THEMES.length; i += 1) {
    const theme = THEMES[i];
    const entry = THEME_MANIFEST.themes[i];
    const copyPath = `${webRoot}src/theme/themes/${entry.file}`;
    const text = readFileSync(copyPath, 'utf8');
    const sha = createHash('sha256').update(text, 'utf8').digest('hex');
    assert.equal(sha, entry.sha256, `${entry.file} copied bytes match manifest sha256`);
    assert.equal(entry.source, `five/docs/design/themes/${entry.file}`);
    const copy = JSON.parse(text);
    assert.deepEqual(copy, theme, `${entry.file} is the app source embedded in generated TS`);
    const result = validate(THEME_SCHEMA, theme);
    assert.equal(result.valid, true, `${theme.theme_id} schema: ${JSON.stringify(result.errors.slice(0, 2))}`);
  }
  const schemaDisk = readFileSync(`${webRoot}src/theme/themes/theme.v1.schema.json`, 'utf8');
  assert.equal(createHash('sha256').update(schemaDisk, 'utf8').digest('hex'), THEME_MANIFEST.schema.sha256);
  assert.deepEqual(JSON.parse(schemaDisk), THEME_SCHEMA);
});

test('ThemeRegistry defaults to a-ink, rejects unknown ids, and validates against the schema', () => {
  const registry = new ThemeRegistry();
  assert.equal(registry.defaultThemeId, 'a-ink');
  assert.equal(registry.list().length, 3);
  assert.equal(registry.list()[0].name, '墨韵 Kaya');
  assert.equal(registry.resolve(undefined).theme_id, 'a-ink');
  assert.equal(registry.resolve(null).theme_id, 'a-ink');
  assert.equal(registry.resolve('does-not-exist').theme_id, 'a-ink');
  assert.equal(registry.resolve('c-instrument').theme_id, 'c-instrument');
  assert.equal(registry.has('b-studio'), true);
  assert.equal(registry.has('bogus'), false);

  const broken = { ...THEMES[1], theme_id: 'broken-theme', tokens: {} };
  const withBroken = new ThemeRegistry([...THEMES, broken]);
  assert.equal(withBroken.has('broken-theme'), false);
  assert.equal(withBroken.diagnostics.length, 1);
  assert.match(withBroken.diagnostics[0], /broken-theme/);

  assert.throws(() => new ThemeRegistry([THEMES[1]]), /default theme a-ink missing/);
});

test('generated CSS variables match the same token source and use --five-* names', () => {
  for (const theme of THEMES) {
    const vars = THEME_CSS_VARS[theme.theme_id];
    assert.ok(vars, `${theme.theme_id} CSS vars present`);
    assert.ok(Object.keys(vars).length >= 250, `${theme.theme_id} CSS var count`);
    assert.equal(vars['--five-color-accent-primary'], theme.tokens.color.accent.primary);
    assert.equal(vars['--five-space-sidebar-width'], `${theme.tokens.spacing.sidebarWidth}px`);
    assert.equal(vars['--five-radius-lg'], `${theme.tokens.radius.lg}px`);
    assert.equal(vars['--five-shadow-raised'], theme.tokens.shadow.raised);
    assert.equal(vars['--five-focus-ring'], theme.tokens.focus.ringColor);
    assert.equal(vars['--five-focus-halo'], theme.tokens.focus.haloColor);
    assert.equal(vars['--five-focus-width'], `${theme.tokens.focus.widthPx}px`);
    assert.equal(vars['--five-font-scale-display-size'], `${theme.tokens.font.scale.display.sizePx}px`);
    assert.equal(vars['--five-font-family-ui'], theme.tokens.font.families.ui);
    assert.equal(vars['--five-board-frame-padding-px'], `${theme.tokens.board.frame.paddingPx}px`);
    assert.equal(vars['--five-board-frame-radius-px'], `${theme.tokens.board.frame.radiusPx}px`);
    assert.equal(vars['--five-comp-card-background'], theme.tokens.components.card.background);
    assert.equal(vars['--five-comp-button-height-px'], `${theme.tokens.components.button.heightPx}px`);
    // No null/undefined stringification should leak into CSS values.
    for (const [key, value] of Object.entries(vars)) {
      assert.ok(key.startsWith('--five-'), `variable name ${key}`);
      assert.equal(typeof value, 'string');
      assert.equal(value.includes('undefined'), false, `${key} has no undefined`);
      assert.equal(value.includes('null'), false, `${key} has no null`);
    }
  }
  assert.equal(THEME_CSS_VARS['a-ink']['--five-board-wood-base'], THEMES[0].tokens.board.wood.base);
  assert.equal(THEME_CSS_VARS['a-ink']['--five-board-stones-black-edge-light'], undefined);
  assert.equal(THEME_CSS_VARS['b-studio']['--five-board-stones-black-edge-light'], undefined);
  assert.equal(
    THEME_CSS_VARS['c-instrument']['--five-board-stones-black-edge-light'],
    THEMES[2].tokens.board.stones.black.edgeLight,
  );
  assert.ok(THEME_CSS_VARS['c-instrument']['--five-board-frame-border-color']);
  // Distinct themes must not share the same accent.
  assert.notEqual(THEME_CSS_VARS['a-ink']['--five-color-accent-primary'], THEME_CSS_VARS['b-studio']['--five-color-accent-primary']);
  assert.notEqual(THEME_CSS_VARS['b-studio']['--five-color-accent-primary'], THEME_CSS_VARS['c-instrument']['--five-color-accent-primary']);
});

test('CanvasTheme adapter carries the same board tokens, including C edgeLight and A/B white stone strokes', () => {
  for (const theme of THEMES) {
    const canvasTheme = themeToCanvasTheme(theme);
    assert.equal(canvasTheme.themeId, theme.theme_id);
    assert.equal(canvasTheme.board, theme.tokens.board);
    assert.equal(canvasTheme.font, theme.tokens.font);
    assert.equal(canvasTheme.focus, theme.tokens.focus);
    assert.equal(canvasTheme.surfaceRaised, theme.tokens.color.surface.raised);
    assert.equal(canvasTheme.motion, theme.tokens.motion);
    assert.ok(canvasTheme.board.stones.white.stroke.length > 0);
  }
  assert.equal(themeToCanvasTheme(THEMES[0]).board.stones.black.edgeLight, null);
  assert.equal(themeToCanvasTheme(THEMES[1]).board.stones.black.edgeLight, null);
  assert.notEqual(themeToCanvasTheme(THEMES[2]).board.stones.black.edgeLight, null);
  assert.notEqual(themeToCanvasTheme(THEMES[2]).board.texture.type, themeToCanvasTheme(THEMES[0]).board.texture.type);
});

test('theme persistence key/fallback contract: five.theme_id, default a-ink, unknown fallback rewritten, storage failures non-blocking', () => {
  assert.equal(THEME_STORAGE_KEY, 'five.theme_id');
  const registry = new ThemeRegistry();

  const saved = fakeStorage({ 'five.theme_id': 'c-instrument' });
  const selection = resolveThemeSelection(registry, saved);
  assert.equal(selection.theme.theme_id, 'c-instrument');
  assert.equal(selection.storedId, 'c-instrument');
  assert.equal(selection.fallbackUsed, false);

  const unknown = fakeStorage({ 'five.theme_id': 'bogus-theme' });
  const fallback = resolveThemeSelection(registry, unknown);
  assert.equal(fallback.theme.theme_id, 'a-ink');
  assert.equal(fallback.storedId, 'bogus-theme');
  assert.equal(fallback.fallbackUsed, true);
  assert.equal(fallback.persistedFallback, true);
  assert.equal(unknown.getItem('five.theme_id'), 'a-ink');

  const empty = fakeStorage();
  assert.equal(resolveThemeSelection(registry, empty).theme.theme_id, 'a-ink');
  assert.equal(resolveThemeSelection(registry, empty).fallbackUsed, false);
  assert.equal(writeStoredThemeId(empty, 'b-studio'), true);
  assert.equal(readStoredThemeId(empty), 'b-studio');

  const throwing = {
    getItem() { throw new Error('storage unavailable'); },
    setItem() { throw new Error('storage unavailable'); },
  };
  assert.equal(readStoredThemeId(throwing), null);
  assert.equal(writeStoredThemeId(throwing, 'b-studio'), false);
  const degraded = resolveThemeSelection(registry, throwing);
  assert.equal(degraded.theme.theme_id, 'a-ink');
  assert.equal(degraded.fallbackUsed, false);
  assert.equal(resolveThemeSelection(registry, null).theme.theme_id, 'a-ink');
});

test('ThemeController switches skins without changing document.title or other copy', () => {
  const attrs = new Map();
  const props = new Map();
  const root = {
    style: {
      colorScheme: '',
      setProperty(key, value) { props.set(key, String(value)); },
      removeProperty(key) { props.delete(key); },
    },
    setAttribute(key, value) { attrs.set(key, String(value)); },
  };
  const fakeDocument = { title: 'five · 五子棋' };
  const previousDocument = globalThis.document;
  globalThis.document = fakeDocument;
  try {
    const storage = fakeStorage();
    const controller = new ThemeController(new ThemeRegistry(), root, storage);
    assert.equal(fakeDocument.title, 'five · 五子棋');
    assert.equal(attrs.get('data-theme'), 'a-ink');

    assert.equal(controller.switchTheme('b-studio'), true);
    assert.equal(fakeDocument.title, 'five · 五子棋');
    assert.equal(attrs.get('data-theme'), 'b-studio');
    assert.equal(attrs.get('data-scheme'), 'light');
    assert.equal(attrs.get('data-pattern'), 'dot-grid');
    assert.equal(storage.getItem('five.theme_id'), 'b-studio');
    assert.ok(props.has('--five-color-accent-primary'));

    assert.equal(controller.switchTheme('c-instrument'), true);
    assert.equal(fakeDocument.title, 'five · 五子棋');
    assert.equal(attrs.get('data-theme'), 'c-instrument');
    assert.equal(attrs.get('data-scheme'), 'dark');
    assert.equal(attrs.get('data-pattern'), 'blueprint-grid');
    assert.equal(root.style.colorScheme, 'dark');
    assert.equal(fakeDocument.title, 'five · 五子棋');
  } finally {
    if (previousDocument === undefined) delete globalThis.document;
    else globalThis.document = previousDocument;
  }
});

test('brand mark glyph comes from theme components.brandMark.glyph with 五 fallback for missing or invalid values', () => {
  assert.equal(DEFAULT_BRAND_GLYPH, '五');
  assert.deepEqual(THEMES.map((theme) => resolveBrandGlyph(theme)), ['五', '5', '5']);
  assert.equal(THEMES[0].tokens.components.brandMark.glyph, '五');
  assert.equal(THEMES[1].tokens.components.brandMark.glyph, '5');
  assert.equal(THEMES[2].tokens.components.brandMark.glyph, '5');
  assert.equal(THEME_CSS_VARS['a-ink']['--five-comp-brand-mark-glyph'], '五');
  assert.equal(THEME_CSS_VARS['b-studio']['--five-comp-brand-mark-glyph'], '5');

  const withGlyph = (glyph) => ({ tokens: { components: { brandMark: glyph === undefined ? {} : { glyph } } } });
  assert.equal(resolveBrandGlyph(withGlyph(undefined)), '五');
  assert.equal(resolveBrandGlyph({ tokens: { components: {} } }), '五');
  assert.equal(resolveBrandGlyph({ tokens: {} }), '五');
  assert.equal(resolveBrandGlyph(null), '五');
  assert.equal(resolveBrandGlyph(withGlyph('')), '五');
  assert.equal(resolveBrandGlyph(withGlyph('   ')), '五');
  assert.equal(resolveBrandGlyph(withGlyph('A B')), '五');
  assert.equal(resolveBrandGlyph(withGlyph('12345')), '五');
  assert.equal(resolveBrandGlyph(withGlyph(5)), '五');
  assert.equal(resolveBrandGlyph(withGlyph('黑')), '黑');
  assert.equal(resolveBrandGlyph(withGlyph('FIVE')), 'FIVE');
});

test('theme font roles map serif/display/ui/mono to the declared token families', () => {
  const a = THEMES[0];
  const b = THEMES[1];
  const c = THEMES[2];
  assert.equal(resolveComponentFontFamily(a, 'brandMark'), a.tokens.font.families.display);
  assert.equal(resolveComponentFontFamily(b, 'brandMark'), b.tokens.font.families.ui);
  assert.equal(resolveComponentFontFamily(c, 'brandMark'), c.tokens.font.families.mono);
  assert.equal(resolveComponentFontFamily(a, 'status', 'titleFontRole'), a.tokens.font.families.display);
  assert.equal(resolveComponentFontFamily(b, 'status', 'titleFontRole'), b.tokens.font.families.ui);
  assert.equal(resolveComponentFontFamily(c, 'status', 'titleFontRole'), c.tokens.font.families.ui);
  assert.equal(resolveRoleFamily(a, 'serif'), a.tokens.font.families.display);
  assert.equal(resolveRoleFamily(a, 'display'), a.tokens.font.families.display);
  assert.equal(resolveRoleFamily(a, 'unknown-role'), a.tokens.font.families.ui);
  assert.equal(resolveRoleFamily(a, undefined), a.tokens.font.families.ui);
});

test('pre-paint theme-boot.js is generated with the contract key/default and carries no token or remote URLs', () => {
  const boot = readFileSync(`${webRoot}public/theme-boot.js`, 'utf8');
  assert.match(boot, /five\.theme_id/);
  assert.match(boot, /DEFAULT_THEME_ID = "a-ink"/);
  assert.match(boot, /data-theme/);
  assert.match(boot, /data-scheme/);
  assert.match(boot, /data-pattern/);
  assert.match(boot, /--five-color-accent-primary/);
  assert.equal(boot.includes('five-token'), false);
  assert.equal(/https?:\/\//.test(boot), false);
  // Boot table for every theme matches the generated CSS variable table used at runtime.
  for (const theme of THEMES) {
    const vars = THEME_CSS_VARS[theme.theme_id];
    const needle = JSON.stringify(vars).slice(1, -1);
    assert.ok(boot.includes(needle), `${theme.theme_id} CSS var table embedded in boot script`);
  }
});
