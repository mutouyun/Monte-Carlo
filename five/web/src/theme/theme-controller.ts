// Runtime theme switching: CSS variables from the generated token table + data-theme/data-scheme.
// Theme switching is local UI state only: no protocol message, no state_version change, no reload.

import type { ThemeV1 } from './contract.ts';
import { THEME_CSS_VARS } from './theme-css.generated.ts';
import { resolveThemeSelection, writeStoredThemeId, type KeyValueStorage, defaultStorage } from './persistence.ts';
import type { ThemeRegistry } from './theme-registry.ts';

export type ThemeChangeHandler = (theme: ThemeV1) => void;

export class ThemeController {
  private readonly registry: ThemeRegistry;
  private readonly root: HTMLElement;
  private readonly storage: KeyValueStorage | null;
  private readonly cssVarsByTheme: Readonly<Record<string, Readonly<Record<string, string>>>>;
  private currentTheme: ThemeV1;
  private readonly appliedKeys = new Set<string>();
  private readonly handlers = new Set<ThemeChangeHandler>();

  constructor(
    registry: ThemeRegistry,
    root: HTMLElement = document.documentElement,
    storage: KeyValueStorage | null = defaultStorage(),
    cssVarsByTheme: Readonly<Record<string, Readonly<Record<string, string>>>> = THEME_CSS_VARS,
  ) {
    this.registry = registry;
    this.root = root;
    this.storage = storage;
    this.cssVarsByTheme = cssVarsByTheme;
    const selection = resolveThemeSelection(registry, storage);
    this.currentTheme = selection.theme;
    this.applyToDom(selection.theme);
  }

  get current(): ThemeV1 {
    return this.currentTheme;
  }

  onChange(handler: ThemeChangeHandler): () => void {
    this.handlers.add(handler);
    return () => this.handlers.delete(handler);
  }

  /** Switch to a known built-in theme immediately; unknown ids are ignored. */
  switchTheme(themeId: string): boolean {
    if (!this.registry.has(themeId)) return false;
    if (themeId === this.currentTheme.theme_id) return true;
    const next = this.registry.resolve(themeId);
    this.currentTheme = next;
    this.applyToDom(next);
    writeStoredThemeId(this.storage, next.theme_id);
    for (const handler of [...this.handlers]) {
      try { handler(next); } catch { /* a UI listener must not break theme switching */ }
    }
    return true;
  }

  private applyToDom(theme: ThemeV1): void {
    const vars = this.cssVarsByTheme[theme.theme_id] ?? {};
    const nextKeys = new Set<string>(Object.keys(vars));
    for (const key of this.appliedKeys) {
      if (!nextKeys.has(key)) this.root.style.removeProperty(key);
    }
    for (const [key, value] of Object.entries(vars)) this.root.style.setProperty(key, value);
    this.appliedKeys.clear();
    for (const key of nextKeys) this.appliedKeys.add(key);

    this.root.setAttribute('data-theme', theme.theme_id);
    this.root.setAttribute('data-scheme', theme.preferred_scheme);
    this.root.style.colorScheme = theme.preferred_scheme;
    const pattern = (theme.tokens.background as Record<string, unknown>).pattern;
    this.root.setAttribute('data-pattern', typeof pattern === 'string' && pattern.length > 0 ? pattern : 'none');
  }
}
