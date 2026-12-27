import test from 'node:test';
import assert from 'node:assert/strict';
import {
  candidateText,
  candidateSummaryText,
  columnLabel,
  coordLabel,
  describeError,
  difficultyLabel,
  effectiveModelLabels,
  formatMs,
  resultReason,
  resultSummary,
  resultTitle,
  searchStatItems,
} from '../src/ui/text.ts';

test('coordinates and difficulty labels are localized and deterministic', () => {
  assert.equal(columnLabel(0), 'A');
  assert.equal(columnLabel(14), 'O');
  assert.equal(columnLabel(25), 'Z');
  assert.equal(columnLabel(26), 'AA');
  assert.equal(coordLabel({ x: 7, y: 7 }), 'H8');
  assert.equal(coordLabel(null), '—');
  assert.equal(difficultyLabel('easy'), '入门');
  assert.equal(difficultyLabel('medium'), '中级');
  assert.equal(difficultyLabel('hard'), '高级');
  assert.equal(difficultyLabel('custom', { difficulty_id: 'custom', display_name: '自定义' }), '自定义');
});

test('result wording uses protocol result fields and tolerates unknown reasons', () => {
  const win = {
    state_version: 9, winner: 'black', reason: 'five',
    winning_cells: [{ x: 3, y: 7 }, { x: 4, y: 7 }],
  };
  assert.equal(resultTitle(win), '黑方获胜');
  assert.equal(resultReason(win), '五连');
  assert.equal(resultSummary(win), '黑方获胜 · 五连');
  assert.equal(resultSummary({ state_version: 9, winner: 'draw', reason: 'draw', draw_reason: 'full_board' }), '和棋 · 满盘和棋');
  assert.equal(resultSummary({ state_version: 9, winner: 'white', reason: 'foul', foul: { player: 'black', move: { x: 0, y: 0 }, reason_code: 'overline', reason_text: '黑方长连禁手' } }), '白方获胜 · 禁手：黑方长连禁手');
  assert.equal(resultSummary({ state_version: 9, winner: 'white', reason: 'future_rule', reason_text: '未来规则判负' }), '白方获胜 · 未来规则判负');
  assert.equal(resultSummary({ state_version: 9, winner: 'white', reason: 'future_rule' }), '白方获胜 · future_rule');
  assert.equal(resultTitle(null), '对局结束');
});

test('error descriptions map stable codes and server details to readable Chinese', () => {
  const noHuman = describeError({ code: 'invalid_request', message: 'no human move', retryable: false, details: { reason: 'no_human_move' } });
  assert.equal(noHuman.title, '请求无效');
  assert.equal(noHuman.message, '还没有你的落子可以悔棋。');
  assert.equal(noHuman.detail, '错误码：invalid_request');
  const range = describeError({ code: 'out_of_range', message: 'too big', retryable: false, details: { field: 'search.time_limit_ms' } });
  assert.match(range.message, /search\.time_limit_ms/);
  const illegal = describeError({ code: 'illegal_move', message: 'occupied', retryable: false });
  assert.equal(illegal.title, '不能落子');
  const unknown = describeError({ code: 'future_error', message: 'server explanation', retryable: true });
  assert.equal(unknown.message, 'server explanation');
  assert.equal(unknown.code, 'future_error');
  assert.equal(unknown.retryable, true);
  const transport = describeError({ code: 'gateway_unavailable', message: '', retryable: true });
  assert.equal(transport.title, '无法连接本机引擎');
  assert.match(transport.message, /本地启动器/);
});

test('search stats show real fields only and label Q as Q (never win rate)', () => {
  const stats = { elapsed_ms: 800, simulations: 1500, depth: 32, nodes: 42, nps: 12000, threads_effective: 2, engine_id: 'classic-mcts' };
  const items = searchStatItems(stats, { depthSemantics: 'upper_bound' });
  assert.deepEqual(items.map((i) => i.key), ['elapsed', 'simulations', 'depth', 'nps', 'threads']);
  assert.equal(items.find((i) => i.key === 'depth').label, '搜索深度（上限）');
  assert.equal(items.find((i) => i.key === 'elapsed').value, '800 ms');
  assert.equal(formatMs(2500), '2.50 s');
  assert.deepEqual(searchStatItems(null), []);
  assert.equal(candidateText({ x: 7, y: 7, visits: 1500 }), 'H8 · 1,500 次访问');
  assert.equal(candidateText({ x: 7, y: 7, q: 0.25 }), 'H8 · Q 0.250');
  assert.equal(candidateSummaryText({ x: 7, y: 7, visits: 1500, q: 0.25, score: 1.5 }), 'H8 · 1,500 次访问');
  assert.deepEqual(
    searchStatItems(stats, { depthSemantics: 'upper_bound', detail: false }).map((i) => i.key),
    ['elapsed', 'simulations', 'depth', 'nps'],
  );
});

test('game info only names the model/evaluator actually configured for this game', () => {
  const models = [
    { model_id: 'nn-preview', model_version: '0.0.0', display_name: 'NN model slot', available: false, unavailable_reason: 'model_not_found' },
    { model_id: 'uniform-v1', model_version: '1.0.0', display_name: 'Uniform Evaluator', available: true },
  ];
  assert.deepEqual(effectiveModelLabels({ black: { type: 'human' }, white: { type: 'ai', difficulty: 'medium' } }, models), []);
  assert.deepEqual(
    effectiveModelLabels({ black: { type: 'human' }, white: { type: 'ai', search: { model_id: 'uniform-v1', evaluator_id: 'ignored-when-model-present' } } }, models),
    ['Uniform Evaluator v1.0.0'],
  );
  assert.deepEqual(
    effectiveModelLabels({ black: { type: 'ai', search: { evaluator_id: 'uniform-v1' } }, white: { type: 'ai', search: { model_id: 'custom-model' } } }, models),
    ['Uniform Evaluator v1.0.0', 'custom-model'],
  );
  assert.equal(effectiveModelLabels(null, models).length, 0);
  assert.ok(!effectiveModelLabels({ black: { type: 'human' }, white: { type: 'ai' } }, models).join(' ').includes('model_not_found'));
});
