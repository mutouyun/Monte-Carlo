// Canvas 2D view of the same theme token source (board/font/focus).
// The renderer must consume this object instead of hard-coding colours or materials.

import type { CanvasThemeV1, ThemeV1 } from './contract.ts';

function surfaceRaisedFor(theme: ThemeV1): string {
  const color = theme.tokens.color as Record<string, unknown>;
  const surface = color.surface;
  if (surface && typeof surface === 'object') {
    const raised = (surface as Record<string, unknown>).raised;
    if (typeof raised === 'string' && raised.length > 0) return raised;
  }
  throw new Error(`theme ${theme.theme_id} is missing tokens.color.surface.raised`);
}

export function themeToCanvasTheme(theme: ThemeV1): CanvasThemeV1 {
  return {
    themeId: theme.theme_id,
    version: theme.version,
    name: theme.name,
    scheme: theme.preferred_scheme,
    font: theme.tokens.font,
    focus: theme.tokens.focus,
    board: theme.tokens.board,
    surfaceRaised: surfaceRaisedFor(theme),
    motion: theme.tokens.motion,
  };
}
