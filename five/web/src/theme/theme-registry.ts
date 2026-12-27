// ThemeRegistry: built-in three themes, validated against UX Theme v1 schema at runtime.
// Unknown/invalid stored theme ids resolve to the default a-ink (contract §5).

import type { ThemeScheme, ThemeV1 } from './contract.ts';
import { DEFAULT_THEME_ID, THEMES, THEME_MANIFEST } from './themes.generated.ts';
import { THEME_SCHEMA } from './theme-schema.generated.ts';
import { validate } from '../protocol/validate-schema.ts';

export interface ThemeSummary {
  themeId: string;
  name: string;
  nameEn: string | null;
  version: string;
  scheme: ThemeScheme;
  isDefault: boolean;
  description: string | null;
}

export class ThemeRegistry {
  readonly defaultThemeId: string;
  readonly diagnostics: string[] = [];
  private readonly themes = new Map<string, ThemeV1>();

  constructor(themes: readonly ThemeV1[] = THEMES, schema: unknown = THEME_SCHEMA) {
    this.defaultThemeId = DEFAULT_THEME_ID;
    for (const theme of themes) {
      const result = validate(schema, theme);
      if (!result.valid) {
        const first = result.errors[0];
        this.diagnostics.push(`theme rejected: ${String(theme?.theme_id ?? 'unknown')} (${first ? `${first.path} ${first.keyword}: ${first.message}` : 'schema'})`);
        continue;
      }
      if (typeof theme.theme_id !== 'string' || theme.theme_id.length === 0) continue;
      if (theme.contract !== 'five.theme/v1' || theme.schema_version !== 1) continue;
      this.themes.set(theme.theme_id, theme);
    }
    if (!this.themes.has(this.defaultThemeId)) {
      throw new Error(`default theme ${this.defaultThemeId} missing or invalid`);
    }
  }

  has(themeId: string | null | undefined): boolean {
    return typeof themeId === 'string' && this.themes.has(themeId);
  }

  getDefault(): ThemeV1 {
    const theme = this.themes.get(this.defaultThemeId);
    if (!theme) throw new Error('default theme unavailable');
    return theme;
  }

  resolve(themeId: string | null | undefined): ThemeV1 {
    return (typeof themeId === 'string' ? this.themes.get(themeId) : undefined) ?? this.getDefault();
  }

  list(): ThemeSummary[] {
    return THEMES
      .filter((t) => this.themes.has(t.theme_id))
      .map((t) => ({
        themeId: t.theme_id,
        name: t.name,
        nameEn: t.name_en ?? null,
        version: t.version,
        scheme: t.preferred_scheme,
        isDefault: t.theme_id === this.defaultThemeId,
        description: t.description ?? null,
      }));
  }

  /** Provenance metadata copied from the UX theme manifest; useful for diagnostics/QA. */
  static provenance(): typeof THEME_MANIFEST {
    return THEME_MANIFEST;
  }
}
