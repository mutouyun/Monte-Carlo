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

function starPoints(n: number): Array<{ x: number; y: number }> {
  const mid = Math.floor((n - 1) / 2);
  if (n >= 19) {
    const lo = 3;
    const hi = n - 4;
    return [
      { x: lo, y: lo }, { x: mid, y: lo }, { x: hi, y: lo },
      { x: lo, y: mid }, { x: mid, y: mid }, { x: hi, y: mid },
      { x: lo, y: hi }, { x: mid, y: hi }, { x: hi, y: hi },
    ];
  }
  if (n >= 9) {
    const lo = n >= 13 ? 3 : 2;
    const hi = n - 1 - lo;
    return [
      { x: lo, y: lo }, { x: hi, y: lo },
      { x: mid, y: mid },
      { x: lo, y: hi }, { x: hi, y: hi },
    ];
  }
  return [];
}

export function computeGeometry(canvasSize: number, boardSize: number, marginRatio: number): BoardGeometry {
  const n = Math.max(2, Math.floor(boardSize));
  const size = Math.max(1, canvasSize);
  const ratio = Math.min(0.2, Math.max(0, Number.isFinite(marginRatio) ? marginRatio : 0.08));
  const margin = size * ratio;
  const spacing = (size - margin * 2) / (n - 1);
  return {
    canvasSize: size,
    boardSize: n,
    margin,
    spacing,
    point(x: number, y: number) {
      return { x: margin + x * spacing, y: margin + y * spacing };
    },
    stars: starPoints(n),
  };
}
