// Canvas 2D view of the same theme token source (board/font/focus).
// The renderer must consume this object instead of hard-coding colours or materials.

import type { CanvasThemeV1, ThemeV1 } from './contract.ts';

export function themeToCanvasTheme(theme: ThemeV1): CanvasThemeV1 {
  return {
    themeId: theme.theme_id,
    version: theme.version,
    name: theme.name,
    scheme: theme.preferred_scheme,
    font: theme.tokens.font,
    focus: theme.tokens.focus,
    board: theme.tokens.board,
  };
}
