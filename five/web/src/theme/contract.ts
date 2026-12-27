// five Theme/Token Contract v1 (consumer-side types).
// Source spec: five/docs/design/theme-contract-v1.md and themes/theme.v1.schema.json.
// Theme packages are data only; they never change layout structure, interaction, protocol or state.

export type ThemeScheme = 'light' | 'dark';

export interface ThemeFontScale {
  sizePx: number;
  lineHeight: number;
  weight: number;
  family: string;
  letterSpacing?: string;
  [extra: string]: unknown;
}

export interface ThemeFontTokens {
  families: { display: string; ui: string; mono: string };
  scale: Record<string, ThemeFontScale>;
  numericVariant: string;
  [extra: string]: unknown;
}

export interface ThemeFocusTokens {
  ringColor: string;
  haloColor: string;
  widthPx: number;
  offsetPx: number;
  style: string;
  [extra: string]: unknown;
}

export interface ThemeStoneBlack {
  highlight: string;
  mid: string;
  low: string;
  rim?: string | null;
  edgeLight?: string | null;
}

export interface ThemeStoneWhite {
  highlight: string;
  mid: string;
  low: string;
  stroke: string;
}

export interface ThemeBoardTokens {
  margin: number;
  material: string;
  texture: { type: string; generator: string; seed: number; asset: string | null; fallback: string };
  wood: {
    base: string;
    highlight: string;
    shadow: string;
    lightAt: [number, number];
    grainDark: string;
    grainLight: string;
    vignette: string;
  };
  frame: {
    background: string;
    borderColor: string;
    inlayColor: string;
    paddingPx: number;
    radiusPx: number;
    canvasRadiusPx: number;
    shadow: string;
  };
  grid: { color: string; width: number; outerBold: boolean };
  stars: { color: string; radius: number };
  coordinates: { color: string; font: string; weight: number; scale: number };
  stones: { radius: number; black: ThemeStoneBlack; white: ThemeStoneWhite };
  shadow: { color: string; blur: number; dy: number };
  lastMove: { color: string; ring: string; radius: number };
  candidates: { color: string; soft: string; fillStrong: string; text: string; softText: string };
  hint: { color: string; halo: string };
  win: { color: string; glow: string; ring: string };
  foul: { color: string; halo: string };
  numbers: { font: string; onBlack: string; onWhite: string };
}

export interface ThemeV1 {
  contract: 'five.theme/v1';
  schema_version: 1;
  theme_id: string;
  version: string;
  name: string;
  name_en?: string;
  preferred_scheme: ThemeScheme;
  status?: string;
  tags?: string[];
  description?: string;
  tokens: {
    color: Record<string, unknown>;
    font: ThemeFontTokens;
    spacing: Record<string, unknown>;
    radius: Record<string, number>;
    shadow: Record<string, string>;
    motion: {
      durationMs: Record<string, number>;
      easing: Record<string, number[]>;
      reducedMotion: string;
      [extra: string]: unknown;
    };
    focus: ThemeFocusTokens;
    background: Record<string, unknown>;
    board: ThemeBoardTokens;
    components: Record<string, Record<string, unknown>>;
    [extra: string]: unknown;
  };
  assets: {
    textures: unknown[];
    fonts: Array<Record<string, unknown>>;
    [extra: string]: unknown;
  };
  fallbacks: {
    missingFont: string;
    missingTexture: string;
    missingAsset: string;
    missingTheme: string;
    reducedMotion: string;
    [extra: string]: unknown;
  };
  [extra: string]: unknown;
}

export interface CanvasThemeV1 {
  themeId: string;
  version: string;
  name: string;
  scheme: ThemeScheme;
  font: ThemeFontTokens;
  focus: ThemeFocusTokens;
  board: ThemeBoardTokens;
  /** tokens.color.surface.raised — used as the win-line/win-ring HALO colour. */
  surfaceRaised: string;
  motion: ThemeV1['tokens']['motion'];
}
