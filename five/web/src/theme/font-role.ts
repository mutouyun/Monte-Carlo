// Resolve theme font roles ("serif" | "display" | "ui" | "mono") to the
// declared font-family stacks. Theme v1 uses "serif" in component roles while
// tokens.font.families keys are display/ui/mono; mapping serif -> display keeps
// the shared design vocabulary without inventing a font family.

import type { ThemeV1 } from './contract.ts';

const ROLE_TO_FAMILY: Readonly<Record<string, string>> = {
  serif: 'display',
  display: 'display',
  ui: 'ui',
  mono: 'mono',
};

export function resolveRoleFamily(theme: Pick<ThemeV1, 'tokens'>, role: unknown): string {
  const families = theme.tokens.font.families as Readonly<Record<string, string>>;
  const familyKey = typeof role === 'string' ? ROLE_TO_FAMILY[role] : undefined;
  if (familyKey) {
    const value = families[familyKey];
    if (typeof value === 'string' && value.length > 0) return value;
  }
  return families.ui ?? '';
}

export function resolveComponentFontFamily(theme: Pick<ThemeV1, 'tokens'>, component: string, field = 'fontFamilyRole'): string {
  const groups = theme.tokens.components as Record<string, Record<string, unknown>>;
  const role = groups[component]?.[field];
  return resolveRoleFamily(theme, role);
}
