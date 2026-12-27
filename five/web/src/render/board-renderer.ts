// Canvas 2D board renderer.
// Colours, materials, geometry parameters and marker styles come exclusively from
// CanvasThemeV1 (mapped from the active theme's tokens). Rendering is display-only:
// rules/legality/winning lines come from protocol state or recorded review data.

import type { Coord } from '../protocol/generated/protocol-v1.ts';
import type { CanvasThemeV1 } from '../theme/contract.ts';
import { computeGeometry, type BoardGeometry } from './geometry.ts';
import type { BoardView, StoneColor } from './board-model.ts';

export interface BoardRenderOptions {
  /** Animate the newly placed last stone (skipped for reduced-motion users). */
  animate?: boolean;
}

function mulberry32(seed: number): () => number {
  let a = seed >>> 0;
  return () => {
    a += 0x6d2b79f5;
    let t = a;
    t = Math.imul(t ^ (t >>> 15), t | 1);
    t ^= t + Math.imul(t ^ (t >>> 7), t | 61);
    return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
  };
}

function safeColor(value: string | null | undefined): string | null {
  return typeof value === 'string' && value.length > 0 ? value : null;
}

function easeOutCubic(t: number): number {
  const x = Math.min(1, Math.max(0, t));
  return 1 - (1 - x) ** 3;
}

function validCoord(point: Coord | null | undefined, size: number): point is Coord {
  return !!point && Number.isInteger(point.x) && Number.isInteger(point.y)
    && point.x >= 0 && point.y >= 0 && point.x < size && point.y < size;
}

function orderedWinningCells(cells: ReadonlyArray<Coord>, size: number): Coord[] {
  const valid = cells.filter((c) => validCoord(c, size));
  const sameX = valid.length > 1 && valid.every((c) => c.x === valid[0]?.x);
  return [...valid].sort((a, b) => (sameX ? a.y - b.y : a.x - b.x) || a.y - b.y);
}

export class BoardRenderer {
  private readonly canvas: HTMLCanvasElement;
  private readonly ctx: CanvasRenderingContext2D;
  private theme: CanvasThemeV1;
  private view: BoardView | null = null;
  private hover: Coord | null = null;
  private resizeObserver: ResizeObserver | null = null;
  private rafId: number | null = null;
  private disposed = false;
  private animateStart: number | null = null;
  private animateDuration = 220;
  private themeEpoch = 0;
  private staticCache: HTMLCanvasElement | null = null;
  private staticCacheKey = '';

  constructor(canvas: HTMLCanvasElement, theme: CanvasThemeV1) {
    const ctx = canvas.getContext('2d');
    if (!ctx) throw new Error('Canvas 2D is not available');
    this.canvas = canvas;
    this.ctx = ctx;
    this.theme = theme;
  }

  start(): void {
    if (this.disposed) return;
    if (typeof ResizeObserver !== 'undefined' && this.resizeObserver === null) {
      this.resizeObserver = new ResizeObserver(() => this.scheduleDraw());
      this.resizeObserver.observe(this.canvas);
    }
    window.addEventListener('resize', this.onWindowResize);
    this.draw();
  }

  dispose(): void {
    this.disposed = true;
    if (this.rafId !== null) cancelAnimationFrame(this.rafId);
    this.rafId = null;
    this.resizeObserver?.disconnect();
    this.resizeObserver = null;
    window.removeEventListener('resize', this.onWindowResize);
  }

  private readonly onWindowResize = (): void => {
    this.scheduleDraw();
  };

  setTheme(theme: CanvasThemeV1): void {
    this.theme = theme;
    this.themeEpoch += 1;
    this.scheduleDraw();
  }

  setView(view: BoardView | null, options: BoardRenderOptions = {}): void {
    const previous = this.view;
    if (
      options.animate !== false
      && previous !== null
      && view !== null
      && previous.boardSize === view.boardSize
      && view.moveCount === previous.moveCount + 1
      && validCoord(view.lastMove, view.boardSize)
      && (previous.lastMove?.x !== view.lastMove.x || previous.lastMove?.y !== view.lastMove.y)
      && !this.prefersReducedMotion()
    ) {
      this.animateStart = performance.now();
      this.animateDuration = Math.max(120, Math.min(360, Number(this.theme.motion?.durationMs?.base) || 220));
    } else {
      this.animateStart = null;
    }
    this.view = view;
    this.scheduleDraw();
  }

  setHover(point: Coord | null): void {
    if (this.hover?.x === point?.x && this.hover?.y === point?.y) return;
    this.hover = point;
    this.scheduleDraw();
  }

  private scheduleDraw(): void {
    if (this.disposed || this.rafId !== null) return;
    this.rafId = requestAnimationFrame(() => {
      this.rafId = null;
      this.draw();
    });
  }

  private prefersReducedMotion(): boolean {
    try {
      return typeof window.matchMedia === 'function' && window.matchMedia('(prefers-reduced-motion: reduce)').matches;
    } catch {
      return false;
    }
  }

  private animationProgress(): number {
    if (this.animateStart === null) return 1;
    const elapsed = performance.now() - this.animateStart;
    const t = elapsed / this.animateDuration;
    if (!Number.isFinite(t) || t >= 1) {
      this.animateStart = null;
      return 1;
    }
    return Math.max(0, t);
  }

  /** Draw immediately (also used for the first paint and screenshots). */
  draw(): void {
    if (this.disposed) return;
    const rect = this.canvas.getBoundingClientRect();
    const cssSize = Math.min(rect.width, rect.height);
    if (!Number.isFinite(cssSize) || cssSize < 2) return;
    const dpr = Math.min(window.devicePixelRatio || 1, 2.5);
    const target = Math.max(2, Math.round(cssSize * dpr));
    if (this.canvas.width !== target || this.canvas.height !== target) {
      this.canvas.width = target;
      this.canvas.height = target;
    }
    const ctx = this.ctx;
    ctx.setTransform(target / cssSize, 0, 0, target / cssSize, 0, 0);
    ctx.clearRect(0, 0, cssSize, cssSize);

    const board = this.theme.board;
    const view = this.view;
    const boardSize = view?.boardSize ?? 0;
    const n = boardSize >= 2 ? boardSize : 0;

    if (n === 0 || !view) {
      this.drawSurface(ctx, cssSize);
      this.staticCacheKey = '';
      return;
    }

    const geo = computeGeometry(cssSize, n, board.margin);
    const progress = this.animationProgress();
    const cacheKey = progress >= 1 ? this.staticCacheKeyFor(view, cssSize, target) : '';
    if (cacheKey) {
      if (!this.staticCache || this.staticCacheKey !== cacheKey) {
        this.rebuildStaticCache(cacheKey, cssSize, target, view, geo);
      }
      if (this.staticCache) {
        // Thinking/candidate updates only change overlays: reuse the cached
        // surface + grid + stones layer instead of rebuilding every gradient.
        ctx.drawImage(this.staticCache, 0, 0, cssSize, cssSize);
        this.drawCandidates(ctx, geo, view);
        this.drawHint(ctx, geo, view);
        this.drawHover(ctx, geo, view);
        return;
      }
    }

    this.drawStatic(ctx, cssSize, geo, view, progress);
    this.drawCandidates(ctx, geo, view);
    this.drawHint(ctx, geo, view);
    this.drawHover(ctx, geo, view);
    if (this.animateStart !== null) this.scheduleDraw();
  }

  private staticCacheKeyFor(view: BoardView, cssSize: number, target: number): string {
    return JSON.stringify([
      this.themeEpoch, target, cssSize, view.boardSize,
      view.cells, view.lastMove, view.winningCells, view.forbiddenPoints, view.foulMove,
      view.showNumbers ? view.showNumbers : false,
      view.showNumbers ? view.moveHistory : null,
    ]);
  }

  private rebuildStaticCache(key: string, cssSize: number, target: number, view: BoardView, geo: BoardGeometry): void {
    let cache = this.staticCache;
    if (!cache || cache.width !== target || cache.height !== target) {
      cache = document.createElement('canvas');
      cache.width = target;
      cache.height = target;
      this.staticCache = cache;
    }
    const cacheCtx = cache.getContext('2d');
    if (!cacheCtx) {
      this.staticCache = null;
      this.staticCacheKey = '';
      return;
    }
    cacheCtx.setTransform(target / cssSize, 0, 0, target / cssSize, 0, 0);
    cacheCtx.clearRect(0, 0, cssSize, cssSize);
    this.drawStatic(cacheCtx, cssSize, geo, view, 1);
    this.staticCacheKey = key;
  }

  private drawStatic(ctx: CanvasRenderingContext2D, cssSize: number, geo: BoardGeometry, view: BoardView, progress: number): void {
    this.drawSurface(ctx, cssSize);
    this.drawGrid(ctx, geo);
    this.drawCoordinates(ctx, geo);
    this.drawStars(ctx, geo);
    if (view.winningCells && view.winningCells.length >= 2) this.drawWinningLine(ctx, geo, view.winningCells);
    this.drawStones(ctx, geo, view, progress);
    if (view.showNumbers) this.drawMoveNumbers(ctx, geo, view);
    this.drawForbidden(ctx, geo, view);
    if (view.winningCells && view.winningCells.length >= 1) this.drawWinningRings(ctx, geo, view.winningCells);
    if (validCoord(view.foulMove, view.boardSize)) this.drawX(ctx, geo.point(view.foulMove.x, view.foulMove.y), geo.spacing * 0.3, view.boardSize);
    if (!view.showNumbers) this.drawLastMove(ctx, geo, view);
  }

  private drawSurface(ctx: CanvasRenderingContext2D, size: number): void {
    const b = this.theme.board;
    const [lx, ly] = b.wood.lightAt;
    const grad = ctx.createRadialGradient(size * lx, size * ly, size * 0.04, size * 0.5, size * 0.5, size * 0.86);
    grad.addColorStop(0, b.wood.highlight);
    grad.addColorStop(0.5, b.wood.base);
    grad.addColorStop(1, b.wood.shadow);
    ctx.fillStyle = grad;
    ctx.fillRect(0, 0, size, size);

    const random = mulberry32((Number(b.texture.seed) || 1) >>> 0);
    const isSlate = b.texture.type === 'slate';
    if (isSlate) {
      const count = Math.min(420, Math.max(120, Math.round(size * 0.55)));
      for (let i = 0; i < count; i += 1) {
        const x = random() * size;
        const y = random() * size;
        const r = (0.25 + random() * 1.1) * (size / 720);
        ctx.globalAlpha = 0.25 + random() * 0.35;
        ctx.fillStyle = i % 3 === 0 ? b.wood.grainLight : b.wood.grainDark;
        ctx.beginPath();
        ctx.arc(x, y, Math.max(0.3, r), 0, Math.PI * 2);
        ctx.fill();
      }
      ctx.globalAlpha = 1;
    } else {
      const lines = 30;
      ctx.lineCap = 'round';
      for (let i = 0; i < lines; i += 1) {
        const baseY = ((i + 0.4) / lines) * size;
        const amp = (4 + random() * 12) * (size / 720);
        const phase = random() * Math.PI * 2;
        const alpha = 0.45 + random() * 0.55;
        ctx.globalAlpha = alpha;
        ctx.strokeStyle = i % 2 === 0 ? b.wood.grainDark : b.wood.grainLight;
        ctx.lineWidth = Math.max(0.5, (0.6 + random() * 1.3) * (size / 720));
        ctx.beginPath();
        for (let step = 0; step <= 32; step += 1) {
          const x = (step / 32) * size;
          const y = baseY
            + Math.sin((step / 32) * Math.PI * 2 + phase) * amp
            + Math.sin((step / 32) * Math.PI * 5 + phase * 0.7) * amp * 0.25;
          if (step === 0) ctx.moveTo(x, y);
          else ctx.lineTo(x, y);
        }
        ctx.stroke();
      }
      ctx.globalAlpha = 1;
    }

    const vignette = ctx.createRadialGradient(size * 0.5, size * 0.48, size * 0.25, size * 0.5, size * 0.5, size * 0.75);
    vignette.addColorStop(0, 'transparent');
    vignette.addColorStop(0.55, 'transparent');
    vignette.addColorStop(1, b.wood.vignette);
    ctx.fillStyle = vignette;
    ctx.fillRect(0, 0, size, size);
  }

  private drawGrid(ctx: CanvasRenderingContext2D, geo: BoardGeometry): void {
    const b = this.theme.board;
    const lineWidth = Math.max(0.75, b.grid.width * geo.spacing);
    ctx.save();
    ctx.strokeStyle = b.grid.color;
    ctx.lineWidth = lineWidth;
    ctx.beginPath();
    for (let i = 0; i < geo.boardSize; i += 1) {
      const p = geo.point(i, i);
      ctx.moveTo(geo.margin, p.y);
      ctx.lineTo(geo.canvasSize - geo.margin, p.y);
      ctx.moveTo(p.x, geo.margin);
      ctx.lineTo(p.x, geo.canvasSize - geo.margin);
    }
    ctx.stroke();
    if (b.grid.outerBold) {
      ctx.lineWidth = lineWidth * 1.7;
      ctx.strokeRect(geo.margin, geo.margin, geo.canvasSize - geo.margin * 2, geo.canvasSize - geo.margin * 2);
    }
    ctx.restore();
  }

  private drawStars(ctx: CanvasRenderingContext2D, geo: BoardGeometry): void {
    const b = this.theme.board;
    const r = Math.max(1.5, b.stars.radius * geo.spacing);
    ctx.save();
    ctx.fillStyle = b.stars.color;
    for (const star of geo.stars) {
      const p = geo.point(star.x, star.y);
      ctx.beginPath();
      ctx.arc(p.x, p.y, r, 0, Math.PI * 2);
      ctx.fill();
    }
    ctx.restore();
  }

  private drawCoordinates(ctx: CanvasRenderingContext2D, geo: BoardGeometry): void {
    const b = this.theme.board;
    const coord = b.coordinates;
    const fontSize = Math.max(7, coord.scale * geo.spacing);
    ctx.save();
    ctx.fillStyle = coord.color;
    ctx.font = `${coord.weight} ${fontSize}px ${coord.font}`;
    ctx.textAlign = 'center';
    ctx.textBaseline = 'middle';
    const topY = geo.margin * 0.48;
    const leftX = geo.margin * 0.42;
    for (let i = 0; i < geo.boardSize; i += 1) {
      const p = geo.point(i, i);
      const label = i < 26 ? String.fromCharCode(65 + i) : String(i + 1);
      ctx.fillText(label, p.x, topY);
      ctx.fillText(String(i + 1), leftX, p.y);
    }
    ctx.restore();
  }

  private drawStone(
    ctx: CanvasRenderingContext2D,
    cx: number,
    cy: number,
    r: number,
    color: StoneColor,
    spacing: number,
    scale = 1,
  ): void {
    const b = this.theme.board;
    const spec = color === 'black' ? b.stones.black : b.stones.white;
    ctx.save();
    if (scale !== 1) {
      ctx.translate(cx, cy);
      ctx.scale(scale, scale);
      ctx.translate(-cx, -cy);
    }
    ctx.shadowColor = b.shadow.color;
    ctx.shadowBlur = Math.max(0, b.shadow.blur * spacing);
    ctx.shadowOffsetY = b.shadow.dy * spacing;
    ctx.shadowOffsetX = 0.035 * spacing;
    const grad = ctx.createRadialGradient(cx - r * 0.32, cy - r * 0.36, Math.max(0.5, r * 0.08), cx, cy, r * 1.02);
    grad.addColorStop(0, spec.highlight);
    grad.addColorStop(0.48, spec.mid);
    grad.addColorStop(1, spec.low);
    ctx.fillStyle = grad;
    ctx.beginPath();
    ctx.arc(cx, cy, r, 0, Math.PI * 2);
    ctx.fill();
    ctx.shadowColor = 'transparent';
    ctx.shadowBlur = 0;
    ctx.shadowOffsetX = 0;
    ctx.shadowOffsetY = 0;

    if (color === 'black') {
      const rim = safeColor(b.stones.black.rim);
      if (rim) {
        ctx.save();
        ctx.strokeStyle = rim;
        ctx.lineWidth = Math.max(1.25, spacing * 0.03);
        ctx.beginPath();
        ctx.arc(cx, cy, r - spacing * 0.02, 0, Math.PI * 2);
        ctx.stroke();
        ctx.restore();
      }
      const edge = safeColor(b.stones.black.edgeLight);
      if (edge) {
        ctx.save();
        const edgeGrad = ctx.createLinearGradient(cx - r * 0.8, cy - r * 0.8, cx + r * 0.8, cy + r * 0.8);
        edgeGrad.addColorStop(0, 'transparent');
        edgeGrad.addColorStop(1, edge);
        ctx.strokeStyle = edgeGrad;
        ctx.lineWidth = Math.max(1.8, spacing * 0.06);
        ctx.lineCap = 'round';
        ctx.beginPath();
        ctx.arc(cx, cy, r - spacing * 0.025, Math.PI * 0.05, Math.PI * 0.95);
        ctx.stroke();
        ctx.restore();
      }
    } else {
      const stroke = safeColor(b.stones.white.stroke);
      if (stroke) {
        ctx.save();
        ctx.strokeStyle = stroke;
        ctx.lineWidth = Math.max(1.5, spacing * 0.04);
        ctx.beginPath();
        ctx.arc(cx, cy, r - spacing * 0.015, 0, Math.PI * 2);
        ctx.stroke();
        ctx.restore();
      }
    }
    ctx.restore();
  }

  private drawStones(ctx: CanvasRenderingContext2D, geo: BoardGeometry, view: BoardView, progress: number): void {
    const b = this.theme.board;
    const cells = view.cells;
    const n = geo.boardSize;
    const radius = Math.max(2, b.stones.radius * geo.spacing);
    const last = validCoord(view.lastMove, view.boardSize) ? view.lastMove : null;
    for (let y = 0; y < n; y += 1) {
      for (let x = 0; x < n; x += 1) {
        const color = cells[y * n + x];
        if (color !== 'black' && color !== 'white') continue;
        const p = geo.point(x, y);
        const isAnimatingLast = progress < 1 && last && last.x === x && last.y === y;
        const scale = isAnimatingLast ? 0.78 + 0.22 * easeOutCubic(progress) : 1;
        this.drawStone(ctx, p.x, p.y, radius, color, geo.spacing, scale);
      }
    }
  }

  private drawMoveNumbers(ctx: CanvasRenderingContext2D, geo: BoardGeometry, view: BoardView): void {
    const b = this.theme.board;
    const n = geo.boardSize;
    const fontSize = Math.max(9, geo.spacing * 0.32);
    ctx.save();
    ctx.font = `600 ${fontSize}px ${b.numbers.font}`;
    ctx.textAlign = 'center';
    ctx.textBaseline = 'middle';
    for (const move of view.moveHistory ?? []) {
      if (!validCoord(move, n)) continue;
      const color = view.cells[move.y * n + move.x];
      if (!color) continue;
      const p = geo.point(move.x, move.y);
      ctx.fillStyle = color === 'black' ? b.numbers.onBlack : b.numbers.onWhite;
      ctx.fillText(String(move.ply), p.x, p.y);
    }
    ctx.restore();
  }

  private drawWinningLine(ctx: CanvasRenderingContext2D, geo: BoardGeometry, winningCells: ReadonlyArray<Coord>): void {
    const cells = orderedWinningCells(winningCells, geo.boardSize);
    if (cells.length < 2) return;
    const b = this.theme.board;
    const core = Math.max(2.5, 0.085 * geo.spacing);
    const halo = core + 2 * Math.max(1.5, 0.04 * geo.spacing);
    ctx.save();
    ctx.lineCap = 'round';
    ctx.lineJoin = 'round';
    ctx.beginPath();
    cells.forEach((cell, index) => {
      const p = geo.point(cell.x, cell.y);
      if (index === 0) ctx.moveTo(p.x, p.y);
      else ctx.lineTo(p.x, p.y);
    });
    ctx.strokeStyle = this.theme.surfaceRaised;
    ctx.lineWidth = halo;
    ctx.stroke();
    ctx.strokeStyle = b.win.color;
    ctx.lineWidth = core;
    ctx.stroke();
    ctx.restore();
  }

  private drawWinningRings(ctx: CanvasRenderingContext2D, geo: BoardGeometry, winningCells: ReadonlyArray<Coord>): void {
    const cells = orderedWinningCells(winningCells, geo.boardSize);
    if (cells.length === 0) return;
    const b = this.theme.board;
    const coreWidth = Math.max(1.6, 0.055 * geo.spacing);
    const haloWidth = coreWidth + 2 * Math.max(1.2, 0.03 * geo.spacing);
    const radius = geo.spacing * (b.stones.radius + 0.06);
    ctx.save();
    ctx.lineCap = 'round';
    for (const cell of cells) {
      const p = geo.point(cell.x, cell.y);
      ctx.beginPath();
      ctx.arc(p.x, p.y, radius, 0, Math.PI * 2);
      ctx.strokeStyle = this.theme.surfaceRaised;
      ctx.lineWidth = haloWidth;
      ctx.stroke();
      ctx.strokeStyle = b.win.ring;
      ctx.lineWidth = coreWidth;
      ctx.stroke();
    }
    const endpoints = [cells[0], cells[cells.length - 1]];
    const pointR = 0.095 * geo.spacing;
    const haloR = pointR + Math.max(1.25, 0.035 * geo.spacing);
    for (const endpoint of endpoints) {
      if (!endpoint) continue;
      const p = geo.point(endpoint.x, endpoint.y);
      ctx.beginPath();
      ctx.arc(p.x, p.y, haloR, 0, Math.PI * 2);
      ctx.fillStyle = this.theme.surfaceRaised;
      ctx.fill();
      ctx.beginPath();
      ctx.arc(p.x, p.y, pointR, 0, Math.PI * 2);
      ctx.fillStyle = b.win.color;
      ctx.fill();
    }
    ctx.restore();
  }

  private drawCandidates(ctx: CanvasRenderingContext2D, geo: BoardGeometry, view: BoardView): void {
    const candidates = view.candidates ?? [];
    if (candidates.length === 0) return;
    const b = this.theme.board;
    const n = geo.boardSize;
    const fontSize = Math.max(12, geo.spacing * 0.34);
    ctx.save();
    ctx.textAlign = 'center';
    ctx.textBaseline = 'middle';
    candidates.forEach((candidate, index) => {
      if (!validCoord(candidate, n)) return;
      if (view.cells[candidate.y * n + candidate.x] !== null) return;
      const first = index === 0;
      const p = geo.point(candidate.x, candidate.y);
      const fillR = Math.max(4, geo.spacing * 0.34);
      const ringR = Math.max(5, geo.spacing * (first ? 0.37 : 0.33));
      if (first) {
        ctx.beginPath();
        ctx.arc(p.x, p.y, fillR, 0, Math.PI * 2);
        ctx.fillStyle = b.candidates.fillStrong;
        ctx.fill();
      }
      ctx.beginPath();
      ctx.arc(p.x, p.y, ringR, 0, Math.PI * 2);
      ctx.strokeStyle = first ? b.candidates.color : b.candidates.soft;
      ctx.lineWidth = Math.max(first ? 1.8 : 1.3, geo.spacing * (first ? 0.07 : 0.045));
      ctx.stroke();
      ctx.font = `600 ${fontSize}px ${b.numbers.font}`;
      ctx.fillStyle = first ? b.candidates.text : b.candidates.softText;
      ctx.fillText(String(index + 1), p.x, p.y);
    });
    ctx.restore();
  }

  private drawHint(ctx: CanvasRenderingContext2D, geo: BoardGeometry, view: BoardView): void {
    if (!validCoord(view.hint, geo.boardSize)) return;
    const b = this.theme.board;
    const p = geo.point(view.hint.x, view.hint.y);
    const radius = Math.max(5, geo.spacing * 0.3);
    ctx.save();
    ctx.beginPath();
    ctx.arc(p.x, p.y, radius, 0, Math.PI * 2);
    ctx.strokeStyle = safeColor(b.hint.halo) ?? this.theme.surfaceRaised;
    ctx.lineWidth = Math.max(4.5, geo.spacing * 0.11);
    ctx.stroke();
    ctx.beginPath();
    ctx.arc(p.x, p.y, radius, 0, Math.PI * 2);
    ctx.strokeStyle = b.hint.color;
    ctx.lineWidth = Math.max(2.4, geo.spacing * 0.065);
    ctx.stroke();
    ctx.restore();
  }

  private drawForbidden(ctx: CanvasRenderingContext2D, geo: BoardGeometry, view: BoardView): void {
    for (const forbidden of view.forbiddenPoints ?? []) {
      if (!validCoord(forbidden, geo.boardSize)) continue;
      this.drawX(ctx, geo.point(forbidden.x, forbidden.y), geo.spacing * 0.27, geo.boardSize);
    }
  }

  private drawX(ctx: CanvasRenderingContext2D, point: { x: number; y: number }, size: number, _boardSize: number): void {
    const b = this.theme.board;
    const halo = safeColor(b.foul.halo) ?? this.theme.surfaceRaised;
    ctx.save();
    ctx.lineCap = 'round';
    ctx.beginPath();
    ctx.moveTo(point.x - size, point.y - size);
    ctx.lineTo(point.x + size, point.y + size);
    ctx.moveTo(point.x + size, point.y - size);
    ctx.lineTo(point.x - size, point.y + size);
    ctx.strokeStyle = halo;
    ctx.lineWidth = Math.max(4, size * 0.42);
    ctx.stroke();
    ctx.strokeStyle = b.foul.color;
    ctx.lineWidth = Math.max(2, size * 0.22);
    ctx.stroke();
    ctx.restore();
  }

  private drawLastMove(ctx: CanvasRenderingContext2D, geo: BoardGeometry, view: BoardView): void {
    if (!validCoord(view.lastMove, geo.boardSize)) return;
    const b = this.theme.board;
    const p = geo.point(view.lastMove.x, view.lastMove.y);
    const dotR = Math.max(2, b.lastMove.radius * geo.spacing);
    const ringR = dotR + Math.max(2, geo.spacing * 0.06);
    ctx.save();
    ctx.beginPath();
    ctx.arc(p.x, p.y, ringR, 0, Math.PI * 2);
    ctx.strokeStyle = b.lastMove.ring;
    ctx.lineWidth = Math.max(1.5, geo.spacing * 0.035);
    ctx.stroke();
    ctx.beginPath();
    ctx.arc(p.x, p.y, dotR, 0, Math.PI * 2);
    ctx.fillStyle = b.lastMove.color;
    ctx.fill();
    ctx.restore();
  }

  private drawHover(ctx: CanvasRenderingContext2D, geo: BoardGeometry, view: BoardView): void {
    if (!validCoord(this.hover, geo.boardSize)) return;
    const n = geo.boardSize;
    if (view.cells[this.hover.y * n + this.hover.x] !== null) return;
    const p = geo.point(this.hover.x, this.hover.y);
    const radius = Math.max(4, geo.spacing * 0.26);
    const core = Math.max(2, Number(this.theme.focus.widthPx) || 2);
    const halo = core + 2 * Math.max(1.5, geo.spacing * 0.035);
    ctx.save();
    ctx.beginPath();
    ctx.arc(p.x, p.y, radius, 0, Math.PI * 2);
    ctx.strokeStyle = this.theme.focus.haloColor;
    ctx.lineWidth = halo;
    ctx.stroke();
    ctx.beginPath();
    ctx.arc(p.x, p.y, radius, 0, Math.PI * 2);
    ctx.strokeStyle = this.theme.focus.ringColor;
    ctx.lineWidth = core;
    ctx.stroke();
    ctx.restore();
  }
}
