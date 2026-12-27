import test from 'node:test';
import assert from 'node:assert/strict';
import { computeGeometry } from '../src/render/geometry.ts';
import {
  baseViewFromState,
  buildReplayView,
  candidatesFromVisits,
} from '../src/render/board-model.ts';

test('15×15 geometry uses the five design star points and parameterized spacing', () => {
  const geo = computeGeometry(700, 15, 0.08);
  assert.equal(geo.boardSize, 15);
  assert.equal(geo.margin, 56);
  assert.equal(geo.spacing, (700 - 112) / 14);
  assert.deepEqual(geo.stars, [
    { x: 3, y: 3 }, { x: 11, y: 3 },
    { x: 7, y: 7 },
    { x: 3, y: 11 }, { x: 11, y: 11 },
  ]);
  assert.deepEqual(geo.point(7, 7), { x: 350, y: 350 });
  // 9×9 keeps the same five-point pattern; 19×19 uses nine standard star points.
  assert.equal(computeGeometry(500, 9, 0.08).stars.length, 5);
  assert.equal(computeGeometry(700, 19, 0.08).stars.length, 9);
});

test('baseViewFromState maps display data without evaluating rules', () => {
  const winningCells = [{ x: 3, y: 7 }, { x: 4, y: 7 }, { x: 5, y: 7 }, { x: 6, y: 7 }, { x: 7, y: 7 }];
  const state = {
    session: 's1', state_version: 10, rule_id: 'freestyle-gomoku', rule_version: 1, rule_config: {},
    geometry: { size: 15, win_length: 5 },
    cells: Array(225).fill(null), side_to_move: 'black', phase: 'game_over',
    last_move: { x: 7, y: 7 }, move_history: [], legal_moves: [],
    forbidden_points: [{ x: 0, y: 0, reason_code: 'double_three' }],
    players: { black: { type: 'human' }, white: { type: 'ai', difficulty: 'medium' } },
    result: {
      state_version: 10, winner: 'black', reason: 'five', winning_cells: winningCells,
      foul: { player: 'white', move: { x: 1, y: 1 }, reason_code: 'overline' },
    },
    move_count: 5,
  };
  const view = baseViewFromState(state);
  assert.equal(view.boardSize, 15);
  assert.deepEqual(view.winningCells, winningCells);
  assert.deepEqual(view.foulMove, { x: 1, y: 1 });
  assert.deepEqual(view.forbiddenPoints, [{ x: 0, y: 0, reason_code: 'double_three' }]);
  assert.deepEqual(view.lastMove, { x: 7, y: 7 });
  assert.equal(view.showNumbers, false);

  const draw = baseViewFromState({ ...state, result: { state_version: 10, winner: 'draw', reason: 'draw', draw_reason: 'full_board' } });
  assert.deepEqual(draw.winningCells, []);
});

test('replay view rebuilds cells from recorded moves and shows result only at final step', () => {
  const moves = [
    { ply: 1, color: 'black', x: 7, y: 7, source: 'human' },
    { ply: 2, color: 'white', x: 8, y: 8, source: 'ai', visits: [[64, 2], [65, 2]] },
    { ply: 3, color: 'black', x: 8, y: 7, source: 'human' },
  ];
  const record = {
    schema_version: '1.0', protocol_version: '1.0', session: 's',
    rule_id: 'freestyle-gomoku', rule_version: 1, rule_config: {},
    players: { black: { type: 'human' }, white: { type: 'ai' } },
    first_player: 'black', moves, final_state_version: 4,
    result: { state_version: 4, winner: 'black', reason: 'five', winning_cells: [{ x: 7, y: 7 }, { x: 8, y: 7 }] },
  };
  const empty = buildReplayView(record, 0, 15);
  assert.equal(empty.moveCount, 0);
  assert.equal(empty.lastMove, null);
  assert.deepEqual(empty.winningCells, []);
  assert.equal(empty.cells.filter(Boolean).length, 0);

  const afterTwo = buildReplayView(record, 2, 15);
  assert.equal(afterTwo.moveCount, 2);
  assert.equal(afterTwo.cells[7 * 15 + 7], 'black');
  assert.equal(afterTwo.cells[8 * 15 + 8], 'white');
  assert.deepEqual(afterTwo.lastMove, { x: 8, y: 8 });
  assert.deepEqual(afterTwo.winningCells, []);
  assert.equal(afterTwo.showNumbers, true);

  const final = buildReplayView(record, 3, 15);
  assert.equal(final.moveCount, 3);
  assert.deepEqual(final.winningCells.length, 2);
  // Out-of-range steps clamp to the available recorded moves.
  assert.equal(buildReplayView(record, 99, 15).moveCount, 3);
});

test('recorded sparse visits decode to candidates sorted by visits then coordinate', () => {
  const toIndex = (x, y) => x + y * 15;
  const candidates = candidatesFromVisits([
    [toIndex(6, 7), 5],
    [toIndex(7, 7), 5],
    [toIndex(8, 7), 12],
    [toIndex(8, 7), 1],
    'bad', [9999, 2], [toIndex(1, 1), 0],
  ], 15);
  assert.deepEqual(candidates, [
    { x: 8, y: 7, visits: 12 },
    { x: 6, y: 7, visits: 5 },
    { x: 7, y: 7, visits: 5 },
    { x: 8, y: 7, visits: 1 },
  ]);
  // The repeated index appears twice (display layer does not merge/alter data).
  assert.equal(candidates.length, 4);
  assert.deepEqual(candidatesFromVisits(null, 15), []);
  assert.deepEqual(candidatesFromVisits([[0, 3]], 15), [{ x: 0, y: 0, visits: 3 }]);
});
