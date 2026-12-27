// Pure board geometry used by both drawing and (future) hit testing.
// Board size and win length come from protocol state.geometry — never hard-coded 15×5.

export interface BoardGeometry {
  /** Canvas CSS size (square). */
  canvasSize: number;
  /** Board rule size (number of intersections along one edge). */
  boardSize: number;
  /** Margin from canvas edge to the outer grid line, in CSS pixels. */
  margin: number;
  /** Distance between adjacent grid lines, in CSS pixels. */
  spacing: number;
  /** Intersection centre for column x (0-based) and row y (0-based). */
  point(x: number, y: number): { x: number; y: number };
  /** Decorative star points (visual only; derived from board size, never from win rules). */
  stars: ReadonlyArray<{ x: number; y: number }>;
}

function starIndices(n: number): number[] {
  if (n >= 13) return [3, Math.floor((n - 1) / 2), n - 4];
  if (n >= 9) return [2, Math.floor((n - 1) / 2), n - 3];
  return [];
}

export function computeGeometry(canvasSize: number, boardSize: number, marginRatio: number): BoardGeometry {
  const n = Math.max(2, Math.floor(boardSize));
  const size = Math.max(1, canvasSize);
  const ratio = Math.min(0.2, Math.max(0, Number.isFinite(marginRatio) ? marginRatio : 0.08));
  const margin = size * ratio;
  const spacing = (size - margin * 2) / (n - 1);
  const indices = [...new Set(starIndices(n))];
  const stars: Array<{ x: number; y: number }> = [];
  for (const y of indices) {
    for (const x of indices) stars.push({ x, y });
  }
  return {
    canvasSize: size,
    boardSize: n,
    margin,
    spacing,
    point(x: number, y: number) {
      return { x: margin + x * spacing, y: margin + y * spacing };
    },
    stars,
  };
}
