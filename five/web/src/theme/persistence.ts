// Theme persistence helpers (pure; storage is injectable for tests).
// Contract §5: localStorage["five.theme_id"] stores only the theme_id; storage failures
// degrade to session-only behavior without blocking the UI.

import type { ThemeV1 } from './contract.ts';
import type { ThemeRegistry } from './theme-registry.ts';

export const THEME_STORAGE_KEY = 'five.theme_id';

export interface KeyValueStorage {
  getItem(key: string): string | null;
  setItem(key: string, value: string): void;
}

export function defaultStorage(): KeyValueStorage | null {
  try {
    if (typeof window === 'undefined') return null;
    return window.localStorage;
  } catch {
    return null;
  }
}

export function readStoredThemeId(storage: KeyValueStorage | null, key = THEME_STORAGE_KEY): string | null {
  if (!storage) return null;
  try {
    const value = storage.getItem(key);
    return typeof value === 'string' && value.length > 0 ? value : null;
  } catch {
    return null;
  }
}

export function writeStoredThemeId(storage: KeyValueStorage | null, themeId: string, key = THEME_STORAGE_KEY): boolean {
  if (!storage) return false;
  try {
    storage.setItem(key, themeId);
    return true;
  } catch {
    return false;
  }
}

export interface ThemeSelection {
  theme: ThemeV1;
  /** Stored value before validation, or null. */
  storedId: string | null;
  /** True when a stored value existed but was unknown/invalid and a-ink was used. */
  fallbackUsed: boolean;
  /** True when the fallback value was written back to storage (best effort). */
  persistedFallback: boolean;
}

export function resolveThemeSelection(registry: ThemeRegistry, storage: KeyValueStorage | null): ThemeSelection {
  const storedId = readStoredThemeId(storage);
  if (storedId !== null && registry.has(storedId)) {
    return { theme: registry.resolve(storedId), storedId, fallbackUsed: false, persistedFallback: false };
  }
  const fallbackUsed = storedId !== null;
  const theme = registry.getDefault();
  const persistedFallback = fallbackUsed ? writeStoredThemeId(storage, theme.theme_id) : false;
  return { theme, storedId, fallbackUsed, persistedFallback };
}
