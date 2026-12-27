// Brand mark glyph: the only copy that may vary with the active theme.
// Contract: optional tokens.components.brandMark.glyph (1-4 non-whitespace characters);
// missing or invalid values fall back to "五".

import type { ThemeV1 } from './contract.ts';

export const DEFAULT_BRAND_GLYPH = '五';

const GLYPH_PATTERN = /^\S{1,4}$/u;

export function resolveBrandGlyph(theme: Pick<ThemeV1, 'tokens'> | null | undefined): string {
  const brandMark = theme?.tokens?.components?.brandMark;
  const glyph = brandMark && typeof brandMark === 'object' ? brandMark.glyph : undefined;
  return typeof glyph === 'string' && GLYPH_PATTERN.test(glyph) ? glyph : DEFAULT_BRAND_GLYPH;
}
