import test from 'node:test';
import assert from 'node:assert/strict';
import {
  buildGameSpec,
  cloneSettings,
  configurableRuleFields,
  difficultySearchBase,
  humanSideFromState,
  searchLimits,
  settingsFromGameSpec,
} from '../src/game/settings.ts';

function fakeHello() {
  return {
    protocol_version: '1.0',
    server: { name: 'five', version: '0.2.0' },
    capabilities: ['thinking_candidates', 'search_stats', 'legal_moves', 'winning_cells', 'undo', 'hint', 'record'],
    rules: [{
      rule_id: 'freestyle-gomoku', rule_version: 1, display_name: 'Freestyle Gomoku',
      capabilities: { min_board_size: 15, max_board_size: 15, min_win_length: 5, max_win_length: 5, draw_modes: ['full_board'], first_players: ['black'], forbidden_modes: ['none'], openings: ['none'] },
      config_schema: {
        type: 'object', additionalProperties: false,
        properties: {
          schema_version: { const: 1, default: 1, type: 'integer' },
          board_size: { type: 'integer', minimum: 15, maximum: 15, default: 15, title: 'Board size' },
          win_length: { type: 'integer', minimum: 5, maximum: 5, default: 5, title: 'Win length' },
          overline_win: { type: 'boolean', default: false, title: 'Overline wins' },
          draw: { type: 'string', enum: ['full_board'], default: 'full_board' },
          first_player: { type: 'string', enum: ['black'], default: 'black' },
          opening: { type: 'string', enum: ['none'], default: 'none' },
          forbidden: { type: 'string', enum: ['none'], default: 'none' },
        },
      },
      default_config: { schema_version: 1, board_size: 15, win_length: 5, overline_win: false, draw: 'full_board', first_player: 'black', opening: 'none', forbidden: 'none' },
    }],
    engines: [{ engine_id: 'classic-mcts', engine_version: '1.0.0', display_name: 'Classic MCTS', capabilities: { depth_semantics: 'upper_bound', supports_cancel: true }, defaults: { engine_id: 'classic-mcts', schema_version: 1, time_limit_ms: 1000 } }],
    models: [],
    difficulties: [
      { difficulty_id: 'easy', display_name: 'Easy', engine_id: 'classic-mcts', search: { engine_id: 'classic-mcts', schema_version: 1, difficulty: 'easy', time_limit_ms: 200, max_simulations: 300, max_depth: 16, threads: 1, max_candidates: 8 } },
      { difficulty_id: 'medium', display_name: 'Medium', engine_id: 'classic-mcts', search: { engine_id: 'classic-mcts', schema_version: 1, difficulty: 'medium', time_limit_ms: 800, max_simulations: 1500, max_depth: 32, threads: 2, max_candidates: 8 } },
      { difficulty_id: 'hard', display_name: 'Hard', engine_id: 'classic-mcts', search: { engine_id: 'classic-mcts', schema_version: 1, difficulty: 'hard', time_limit_ms: 2500, max_simulations: 6000, max_depth: 64, threads: 4, max_candidates: 8 } },
    ],
    default_game: {
      schema_version: 1, rule_id: 'freestyle-gomoku', rule_version: 1, rule_config: {},
      players: { black: { type: 'human' }, white: { type: 'ai', difficulty: 'medium' } }, first_player: 'black',
      search: { difficulty: 'medium', engine_id: 'classic-mcts' },
    },
    limits: {
      time_ms: { min: 1, max: 60000, default: 1000 },
      max_simulations: { min: 1, max: 5000000 },
      max_depth: { min: 1, max: 64 },
      threads: { min: 1, max: 4 },
      max_candidates: { min: 1, max: 225 },
    },
  };
}

test('settingsFromGameSpec reads default_game, diffs and limits from hello', () => {
  const hello = fakeHello();
  const settings = settingsFromGameSpec(hello, hello.default_game);
  assert.equal(settings.ruleId, 'freestyle-gomoku');
  assert.deepEqual(settings.ruleConfig, hello.rules[0].default_config);
  assert.equal(settings.humanSide, 'black');
  assert.equal(settings.difficulty, 'medium');
  assert.deepEqual(settings.overrides, {});
  assert.deepEqual(searchLimits(hello, 'time_limit_ms'), { min: 1, max: 60000, default: 1000 });
  assert.deepEqual(searchLimits(hello, 'max_candidates'), { min: 1, max: 225 });
  assert.equal(difficultySearchBase(hello, 'hard').max_simulations, 6000);
  // Clone is deep enough for edits.
  const copy = cloneSettings(settings);
  copy.ruleConfig.overline_win = true;
  copy.overrides.time_limit_ms = 123;
  assert.equal(settings.ruleConfig.overline_win, false);
  assert.equal(settings.overrides.time_limit_ms, undefined);
});

test('configurable rule fields come from config_schema and skip fixed/const fields', () => {
  const hello = fakeHello();
  const fields = configurableRuleFields(hello.rules[0]);
  assert.deepEqual(fields.map((f) => f.name), ['overline_win']);
  assert.equal(fields[0].kind, 'boolean');
  assert.equal(fields[0].label, '长连（六连及以上）算胜');
});

test('buildGameSpec builds a human-vs-AI game with difficulty defaults and explicit overrides', () => {
  const hello = fakeHello();
  const settings = settingsFromGameSpec(hello, hello.default_game);
  settings.ruleConfig.overline_win = true;
  settings.difficulty = 'hard';
  settings.overrides = { time_limit_ms: 1234, threads: 2, max_simulations: 10000 };
  const { game, errors } = buildGameSpec(hello, settings);
  assert.deepEqual(errors, []);
  assert.ok(game);
  assert.equal(game.rule_id, 'freestyle-gomoku');
  assert.equal(game.rule_version, 1);
  assert.equal(game.rule_config.overline_win, true);
  assert.equal(game.rule_config.board_size, 15);
  assert.equal(game.first_player, 'black');
  assert.deepEqual(game.players, { black: { type: 'human' }, white: { type: 'ai', difficulty: 'hard' } });
  assert.equal(game.search.engine_id, 'classic-mcts');
  assert.equal(game.search.difficulty, 'hard');
  assert.equal(game.search.time_limit_ms, 1234);
  assert.equal(game.search.threads, 2);
  assert.equal(game.search.max_simulations, 10000);
  assert.equal(game.search.max_depth, 64);
});

test('buildGameSpec supports playing white (AI first) and local two-human play', () => {
  const hello = fakeHello();
  const white = settingsFromGameSpec(hello, hello.default_game);
  white.humanSide = 'white';
  white.difficulty = 'easy';
  const whiteGame = buildGameSpec(hello, white).game;
  assert.deepEqual(whiteGame.players, { black: { type: 'ai', difficulty: 'easy' }, white: { type: 'human' } });
  assert.equal(whiteGame.search.difficulty, 'easy');
  assert.equal(whiteGame.search.time_limit_ms, 200);

  const local = settingsFromGameSpec(hello, hello.default_game);
  local.humanSide = 'local';
  local.overrides = { time_limit_ms: 999999 }; // ignored for local play
  const result = buildGameSpec(hello, local);
  assert.deepEqual(result.errors, []);
  assert.deepEqual(result.game.players, { black: { type: 'human' }, white: { type: 'human' } });
  assert.equal(result.game.search, undefined);
});

test('settings validation rejects invalid rules, enum values and out-of-limit overrides without clamping', () => {
  const hello = fakeHello();
  const settings = settingsFromGameSpec(hello, hello.default_game);
  settings.ruleId = 'missing-rule';
  assert.equal(buildGameSpec(hello, settings).game, null);
  const badType = settingsFromGameSpec(hello, hello.default_game);
  badType.ruleConfig.overline_win = 'yes';
  assert.equal(buildGameSpec(hello, badType).errors[0].field, 'rule_config.overline_win');
  const out = settingsFromGameSpec(hello, hello.default_game);
  out.overrides = { time_limit_ms: 0, max_depth: 65, threads: 5, max_simulations: 5000001, max_candidates: 226 };
  const errors = buildGameSpec(hello, out).errors;
  assert.equal(errors.length, 5);
  for (const e of errors) assert.match(e.field, /^search\./);
  assert.equal(humanSideFromState({ players: { black: { type: 'human' }, white: { type: 'human' } } }), 'local');
  assert.equal(humanSideFromState({ players: { black: { type: 'ai' }, white: { type: 'human' } } }), 'white');
});
