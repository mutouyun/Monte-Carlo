// Pure board view model shared by live play, review replay and the Canvas renderer.
// It only reshapes protocol data for display; it never evaluates rules or winning lines.

import type {
  Candidate,
  Coord,
  ForbiddenPoint,
  GameRecord,
  MoveRecord,
  StateSnapshot,
} from '../protocol/generated/protocol-v1.ts';

export type StoneColor = 'black' | 'white';

export interface BoardView {
  boardSize: number;
  cells: ReadonlyArray<StoneColor | null>;
  lastMove: Coord | null;
  moveCount: number;
  moveHistory: ReadonlyArray<MoveRecord>;
  candidates?: ReadonlyArray<Candidate>;
  hint?: Coord | null;
  winningCells?: ReadonlyArray<Coord>;
  forbiddenPoints?: ReadonlyArray<ForbiddenPoint>;
  foulMove?: Coord | null;
  showNumbers?: boolean;
}

function clampInt(value: number, min: number, max: number): number {
  return Math.min(max, Math.max(min, Math.floor(value)));
}

function inBoard(coord: Coord | null | undefined, size: number): boolean {
  return !!coord && Number.isInteger(coord.x) && Number.isInteger(coord.y)
    && coord.x >= 0 && coord.y >= 0 && coord.x < size && coord.y < size;
}

/** Live board model directly from the authoritative protocol state. */
export function baseViewFromState(state: StateSnapshot): BoardView {
  const size = clampInt(state.geometry.size, 2, 99);
  const result = state.result;
  const hasWin = !!result && result.winner !== 'draw' && Array.isArray(result.winning_cells);
  return {
    boardSize: size,
    cells: state.cells,
    lastMove: state.last_move ?? null,
    moveCount: state.move_count,
    moveHistory: state.move_history,
    winningCells: hasWin ? result.winning_cells ?? [] : [],
    forbiddenPoints: state.forbidden_points ?? [],
    foulMove: result?.foul?.move ?? null,
    showNumbers: false,
    candidates: [],
    hint: null,
  };
}

/**
 * Read-only replay board at step k (0 = empty, k = first k moves of the record).
 * The final result's winning cells / foul marker are shown only at the final step.
 */
export function buildReplayView(record: GameRecord, step: number, boardSize: number): BoardView {
  const size = clampInt(boardSize, 2, 99);
  const cells: Array<StoneColor | null> = Array(size * size).fill(null);
  const moves = Array.isArray(record.moves) ? record.moves : [];
  const applied = clampInt(step, 0, moves.length);
  const history = moves.slice(0, applied);
  for (const move of history) {
    if (!inBoard(move, size)) continue;
    const color = move.color === 'black' || move.color === 'white' ? move.color : null;
    if (color) cells[move.y * size + move.x] = color;
  }
  const last = history.length > 0 ? history[history.length - 1] : null;
  const atEnd = applied === moves.length;
  const result = atEnd ? record.result : null;
  const hasWin = !!result && result.winner !== 'draw' && Array.isArray(result.winning_cells);
  return {
    boardSize: size,
    cells,
    lastMove: last ? { x: last.x, y: last.y } : null,
    moveCount: history.length,
    moveHistory: history,
    candidates: [],
    hint: null,
    winningCells: hasWin ? result.winning_cells ?? [] : [],
    forbiddenPoints: [],
    foulMove: result?.foul?.move ?? null,
    showNumbers: true,
  };
}

/** Convert sparse recorded visit pairs [[actionIndex, visits], ...] to drawable candidates. */
export function candidatesFromVisits(visits: unknown, boardSize: number): Candidate[] {
  if (!Array.isArray(visits)) return [];
  const size = clampInt(boardSize, 2, 99);
  const out: Candidate[] = [];
  for (const pair of visits) {
    if (!Array.isArray(pair) || pair.length < 2) continue;
    const index = Number(pair[0]);
    const count = Number(pair[1]);
    if (!Number.isInteger(index) || index < 0 || index >= size * size) continue;
    if (!Number.isFinite(count) || count <= 0) continue;
    out.push({ x: index % size, y: Math.floor(index / size), visits: count });
  }
  return out.sort((a, b) => (Number(b.visits) || 0) - (Number(a.visits) || 0)
    || (a.y - b.y) || (a.x - b.x));
}
