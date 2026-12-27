// Pure settings model and GameSpec builder.
// Everything (rules, schema fields, difficulties, limits, models/engines) is read from hello.

import type {
  DifficultyInfo,
  GameSpec,
  HelloResponseData,
  PlayerSpec,
  RuleInfo,
  SearchConfig,
  ServerLimits,
  StateSnapshot,
} from '../protocol/generated/protocol-v1.ts';

export type HumanSide = 'black' | 'white' | 'local';

export interface SearchOverrides {
  time_limit_ms?: number;
  max_simulations?: number;
  max_depth?: number;
  threads?: number;
  max_candidates?: number;
}

export const SEARCH_OVERRIDE_KEYS = ['time_limit_ms', 'max_simulations', 'max_depth', 'threads', 'max_candidates'] as const;
export type SearchOverrideKey = (typeof SEARCH_OVERRIDE_KEYS)[number];

export interface GameSettings {
  ruleId: string;
  ruleConfig: Record<string, unknown>;
  humanSide: HumanSide;
  difficulty: string | null;
  overrides: SearchOverrides;
}

export interface SettingsError {
  field: string;
  message: string;
}

export interface RuleFieldDef {
  name: string;
  kind: 'boolean' | 'enum' | 'integer' | 'number' | 'string';
  label: string;
  options?: string[];
  min?: number;
  max?: number;
  defaultValue: unknown;
}

const FIELD_LABELS: Readonly<Record<string, string>> = {
  board_size: '棋盘大小',
  win_length: '连珠长度',
  overline_win: '长连（六连及以上）算胜',
  draw: '和棋规则',
  first_player: '先手',
  forbidden: '禁手规则',
  opening: '开局规则',
};

const FIELD_VALUE_LABELS: Readonly<Record<string, Readonly<Record<string, string>>>> = {
  draw: { full_board: '满盘和棋' },
  forbidden: { none: '无禁手' },
  opening: { none: '无开局规则' },
  first_player: { black: '黑方先手', white: '白方先手' },
};

function isRecord(value: unknown): value is Record<string, unknown> {
  return !!value && typeof value === 'object' && !Array.isArray(value);
}

function cloneConfig(config: Record<string, unknown> | undefined): Record<string, unknown> {
  return config ? { ...config } : {};
}

export function findRule(hello: HelloResponseData | null, ruleId: string | null | undefined): RuleInfo | undefined {
  if (!hello || !ruleId) return undefined;
  return hello.rules.find((rule) => rule.rule_id === ruleId);
}

export function findDifficulty(hello: HelloResponseData | null, difficultyId: string | null | undefined): DifficultyInfo | undefined {
  if (!hello || !difficultyId) return undefined;
  return hello.difficulties?.find((d) => d.difficulty_id === difficultyId);
}

export function humanSideFromState(state: Pick<StateSnapshot, 'players'>): HumanSide {
  const blackHuman = state.players.black.type === 'human';
  const whiteHuman = state.players.white.type === 'human';
  if (blackHuman && whiteHuman) return 'local';
  if (whiteHuman && !blackHuman) return 'white';
  return 'black';
}

export function settingsFromGameSpec(hello: HelloResponseData | null, game: GameSpec | undefined): GameSettings {
  const rule = findRule(hello, game?.rule_id) ?? hello?.rules[0];
  const ruleConfig = {
    ...(cloneConfig(rule?.default_config)),
    ...cloneConfig(game?.rule_config),
  };
  let humanSide: HumanSide = 'black';
  const black = game?.players?.black;
  const white = game?.players?.white;
  if (black?.type === 'human' && white?.type === 'human') humanSide = 'local';
  else if (white?.type === 'human' && black?.type === 'ai') humanSide = 'white';
  const difficulty = hello?.difficulties?.[0]?.difficulty_id ?? null;
  const gameDifficulty = black?.difficulty ?? white?.difficulty ?? game?.search?.difficulty ?? difficulty;
  const search = game?.search;
  const base = findDifficulty(hello, gameDifficulty)?.search ?? {};
  const overrides: SearchOverrides = {};
  for (const key of SEARCH_OVERRIDE_KEYS) {
    const value = search?.[key];
    if (typeof value === 'number' && value !== base[key]) overrides[key] = value;
  }
  return {
    ruleId: rule?.rule_id ?? game?.rule_id ?? '',
    ruleConfig,
    humanSide,
    difficulty: humanSide === 'local' ? null : (gameDifficulty ?? null),
    overrides,
  };
}

export function cloneSettings(settings: GameSettings): GameSettings {
  return {
    ruleId: settings.ruleId,
    ruleConfig: cloneConfig(settings.ruleConfig),
    humanSide: settings.humanSide,
    difficulty: settings.difficulty,
    overrides: { ...settings.overrides },
  };
}

export function configurableRuleFields(rule: RuleInfo | undefined): RuleFieldDef[] {
  if (!rule || !isRecord(rule.config_schema)) return [];
  const schema = rule.config_schema;
  const properties = isRecord(schema.properties) ? schema.properties : null;
  if (!properties) return [];
  const defaults = isRecord(rule.default_config) ? rule.default_config : {};
  const fields: RuleFieldDef[] = [];
  for (const [name, raw] of Object.entries(properties)) {
    if (!isRecord(raw)) continue;
    if (name === 'schema_version' || raw.const !== undefined) continue;
    const enumValues = Array.isArray(raw.enum) ? raw.enum.map((v) => String(v)) : null;
    const defaultValue = defaults[name] ?? raw.default;
    if (enumValues) {
      if (enumValues.length <= 1) continue;
      fields.push({ name, kind: 'enum', label: FIELD_LABELS[name] ?? (typeof raw.title === 'string' ? raw.title : name), options: enumValues, defaultValue });
      continue;
    }
    if (raw.type === 'boolean') {
      fields.push({ name, kind: 'boolean', label: FIELD_LABELS[name] ?? (typeof raw.title === 'string' ? raw.title : name), defaultValue: defaultValue ?? false });
      continue;
    }
    if (raw.type === 'integer' || raw.type === 'number') {
      const min = typeof raw.minimum === 'number' ? raw.minimum : undefined;
      const max = typeof raw.maximum === 'number' ? raw.maximum : undefined;
      if (min !== undefined && max !== undefined && min === max) continue;
      fields.push({ name, kind: raw.type === 'integer' ? 'integer' : 'number', label: FIELD_LABELS[name] ?? (typeof raw.title === 'string' ? raw.title : name), min, max, defaultValue });
      continue;
    }
    if (raw.type === 'string') {
      fields.push({ name, kind: 'string', label: FIELD_LABELS[name] ?? (typeof raw.title === 'string' ? raw.title : name), defaultValue: defaultValue ?? '' });
    }
  }
  return fields;
}

export function ruleFieldValueLabel(field: RuleFieldDef, value: unknown): string {
  const text = String(value);
  return FIELD_VALUE_LABELS[field.name]?.[text] ?? text;
}

export function ruleFixedSummary(rule: RuleInfo | undefined): string {
  if (!rule) return '';
  const cfg = rule.default_config;
  const board = typeof cfg.board_size === 'number' ? cfg.board_size : undefined;
  const win = typeof cfg.win_length === 'number' ? cfg.win_length : undefined;
  const parts: string[] = [];
  if (board) parts.push(`${board} × ${board}`);
  if (win) parts.push(`连 ${win}`);
  if (cfg.first_player === 'black') parts.push('黑方先手');
  else if (cfg.first_player === 'white') parts.push('白方先手');
  return parts.join(' · ');
}

export function difficultySearchBase(hello: HelloResponseData | null, difficultyId: string | null | undefined): SearchConfig {
  const info = findDifficulty(hello, difficultyId);
  const fallback = hello?.engines?.[0]?.defaults;
  return { ...(info?.search ?? fallback ?? {}) };
}

export function searchLimits(hello: HelloResponseData, key: SearchOverrideKey): { min: number; max: number } | null {
  const limits = hello.limits as ServerLimits & Record<string, unknown>;
  if (key === 'time_limit_ms') return limits.time_ms ?? null;
  if (key === 'max_simulations') return limits.max_simulations ?? null;
  if (key === 'max_depth') return limits.max_depth ?? null;
  if (key === 'threads') return limits.threads ?? null;
  if (key === 'max_candidates') {
    const raw = limits.max_candidates;
    if (isRecord(raw) && typeof raw.min === 'number' && typeof raw.max === 'number') return { min: raw.min, max: raw.max };
    return null;
  }
  return null;
}

export function validateSettings(hello: HelloResponseData, settings: GameSettings): SettingsError[] {
  const errors: SettingsError[] = [];
  const rule = findRule(hello, settings.ruleId);
  if (!rule) {
    errors.push({ field: 'rule_id', message: '找不到所选规则，请重新选择。' });
    return errors;
  }
  for (const field of configurableRuleFields(rule)) {
    const value = settings.ruleConfig[field.name];
    if (field.kind === 'boolean') {
      if (typeof value !== 'boolean') errors.push({ field: `rule_config.${field.name}`, message: `${field.label} 必须是布尔值。` });
    } else if (field.kind === 'enum') {
      if (!field.options?.includes(String(value))) errors.push({ field: `rule_config.${field.name}`, message: `${field.label} 不在允许的选项中。` });
    } else if (field.kind === 'integer' || field.kind === 'number') {
      const numeric = typeof value === 'number' ? value : Number.NaN;
      if (!Number.isFinite(numeric) || (field.kind === 'integer' && !Number.isInteger(numeric))) {
        errors.push({ field: `rule_config.${field.name}`, message: `${field.label} 必须是${field.kind === 'integer' ? '整数' : '数字'}。` });
      } else if ((field.min !== undefined && numeric < field.min) || (field.max !== undefined && numeric > field.max)) {
        errors.push({ field: `rule_config.${field.name}`, message: `${field.label} 超出允许范围。` });
      }
    } else if (field.kind === 'string' && typeof value !== 'string') {
      errors.push({ field: `rule_config.${field.name}`, message: `${field.label} 必须是文本。` });
    }
  }
  for (const key of settings.humanSide === 'local' ? [] : SEARCH_OVERRIDE_KEYS) {
    const value = settings.overrides[key];
    if (value === undefined) continue;
    if (!Number.isFinite(value) || !Number.isInteger(value)) {
      errors.push({ field: `search.${key}`, message: '必须是整数。' });
      continue;
    }
    const bounds = searchLimits(hello, key);
    if (bounds && (value < bounds.min || value > bounds.max)) {
      errors.push({ field: `search.${key}`, message: `超出允许范围（${bounds.min}–${bounds.max}）。` });
    }
  }
  return errors;
}

function clampConfigValue(field: RuleFieldDef, value: unknown): unknown {
  if (field.kind === 'boolean') return typeof value === 'boolean' ? value : field.defaultValue;
  if (field.kind === 'enum') {
    const text = String(value);
    return field.options?.includes(text) ? text : field.defaultValue;
  }
  if (field.kind === 'integer' || field.kind === 'number') {
    const number = typeof value === 'number' ? value : Number(value);
    return Number.isFinite(number) ? number : field.defaultValue;
  }
  return typeof value === 'string' ? value : (typeof value === 'number' ? String(value) : field.defaultValue);
}

export function buildGameSpec(hello: HelloResponseData, settings: GameSettings): { game: GameSpec | null; errors: SettingsError[] } {
  const errors = validateSettings(hello, settings);
  if (errors.length > 0) return { game: null, errors };
  const rule = findRule(hello, settings.ruleId);
  if (!rule) return { game: null, errors: [{ field: 'rule_id', message: '找不到所选规则，请重新选择。' }] };
  const fields = configurableRuleFields(rule);
  const ruleConfig: Record<string, unknown> = {
    ...cloneConfig(rule.default_config),
    ...cloneConfig(settings.ruleConfig),
  };
  for (const field of fields) ruleConfig[field.name] = clampConfigValue(field, ruleConfig[field.name]);

  const difficulties = hello.difficulties ?? [];
  const difficultyId = settings.difficulty ?? difficulties[0]?.difficulty_id ?? null;
  const difficulty = difficulties.find((d) => d.difficulty_id === difficultyId);
  const human: PlayerSpec = { type: 'human' };
  const aiDifficulty = difficultyId ?? undefined;
  const ai: PlayerSpec = aiDifficulty ? { type: 'ai', difficulty: aiDifficulty } : { type: 'ai' };
  let players: GameSpec['players'];
  if (settings.humanSide === 'white') players = { black: ai, white: human };
  else if (settings.humanSide === 'local') players = { black: human, white: human };
  else players = { black: human, white: ai };

  let search: SearchConfig | undefined;
  if (settings.humanSide !== 'local') {
    search = { ...difficultySearchBase(hello, difficultyId) };
    if (difficulty) search.difficulty = difficulty.difficulty_id;
    const engineId = difficulty?.engine_id ?? search.engine_id ?? hello.engines?.[0]?.engine_id;
    if (engineId) search.engine_id = engineId;
    if (difficulty && difficulty.model_id !== undefined) search.model_id = difficulty.model_id;
    for (const key of SEARCH_OVERRIDE_KEYS) {
      const value = settings.overrides[key];
      if (value !== undefined) search[key] = value;
    }
  }

  const firstPlayerRaw = ruleConfig.first_player;
  const firstPlayer: GameSpec['first_player'] = firstPlayerRaw === 'white' ? 'white' : 'black';
  const game: GameSpec = {
    schema_version: 1,
    rule_id: rule.rule_id,
    rule_version: rule.rule_version,
    rule_config: ruleConfig,
    players,
    first_player: firstPlayer,
  };
  if (search) game.search = search;
  return { game, errors: [] };
}

export function ruleLabel(rule: RuleInfo | undefined, fallback: string): string {
  return rule?.display_name || fallback;
}
