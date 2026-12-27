// Canvas 2D board shell renderer (M0-M2 foundation).
// Colours/materials/fonts come exclusively from CanvasThemeV1 (mapped from the active theme's
// board/font tokens). M3 extends this with full markers/candidate/hint/win rendering.

import type { StateSnapshot } from '../protocol/generated/protocol-v1.ts';
import type { CanvasThemeV1 } from '../theme/contract.ts';
import { computeGeometry } from './geometry.ts';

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

export class BoardRenderer {
  private readonly canvas: HTMLCanvasElement;
  private readonly ctx: CanvasRenderingContext2D;
  private theme: CanvasThemeV1;
  private state: StateSnapshot | null = null;
  private resizeObserver: ResizeObserver | null = null;
  private rafId: number | null = null;
  private disposed = false;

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
    this.scheduleDraw();
  }

  setState(state: StateSnapshot | null): void {
    this.state = state;
    this.scheduleDraw();
  }

  private scheduleDraw(): void {
    if (this.disposed || this.rafId !== null) return;
    this.rafId = requestAnimationFrame(() => {
      this.rafId = null;
      this.draw();
    });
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
    const state = this.state;
    const boardSize = state?.geometry?.size ?? 0;
    const n = boardSize >= 2 ? boardSize : 0;

    this.drawSurface(ctx, cssSize);
    if (n === 0) return;

    const geo = computeGeometry(cssSize, n, board.margin);
    this.drawGrid(ctx, geo);
    this.drawCoordinates(ctx, geo);
    this.drawStars(ctx, geo);
    if (state) {
      this.drawStones(ctx, geo, state);
      this.drawLastMove(ctx, geo, state);
    }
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

    // Deterministic procedural texture (M3 can refine the look; must stay token-driven).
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
          const y = baseY + Math.sin((step / 32) * Math.PI * 2 + phase) * amp + Math.sin((step / 32) * Math.PI * 5 + phase * 0.7) * amp * 0.25;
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

  private drawGrid(ctx: CanvasRenderingContext2D, geo: ReturnType<typeof computeGeometry>): void {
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

  private drawStars(ctx: CanvasRenderingContext2D, geo: ReturnType<typeof computeGeometry>): void {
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

  private drawCoordinates(ctx: CanvasRenderingContext2D, geo: ReturnType<typeof computeGeometry>): void {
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

  private drawStones(ctx: CanvasRenderingContext2D, geo: ReturnType<typeof computeGeometry>, state: StateSnapshot): void {
    const b = this.theme.board;
    const cells = state.cells;
    const n = geo.boardSize;
    const radius = Math.max(2, b.stones.radius * geo.spacing);
    for (let y = 0; y < n; y += 1) {
      for (let x = 0; x < n; x += 1) {
        const color = cells[y * n + x];
        if (color !== 'black' && color !== 'white') continue;
        const p = geo.point(x, y);
        this.drawStone(ctx, p.x, p.y, radius, color, geo.spacing);
      }
    }
  }

  private drawStone(ctx: CanvasRenderingContext2D, cx: number, cy: number, r: number, color: 'black' | 'white', spacing: number): void {
    const b = this.theme.board;
    const spec = color === 'black' ? b.stones.black : b.stones.white;
    ctx.save();
    ctx.shadowColor = b.shadow.color;
    ctx.shadowBlur = Math.max(0, b.shadow.blur * spacing);
    ctx.shadowOffsetY = b.shadow.dy * spacing;
    ctx.shadowOffsetX = 0;
    const grad = ctx.createRadialGradient(cx - r * 0.32, cy - r * 0.36, Math.max(0.5, r * 0.08), cx, cy, r * 1.02);
    grad.addColorStop(0, spec.highlight);
    grad.addColorStop(0.48, spec.mid);
    grad.addColorStop(1, spec.low);
    ctx.fillStyle = grad;
    ctx.beginPath();
    ctx.arc(cx, cy, r, 0, Math.PI * 2);
    ctx.fill();
    ctx.restore();

    if (color === 'black') {
      const edge = safeColor(b.stones.black.edgeLight);
      if (edge) {
        ctx.save();
        ctx.strokeStyle = edge;
        ctx.lineWidth = Math.max(1.2, spacing * 0.065);
        ctx.beginPath();
        ctx.arc(cx, cy, r * 0.97, 0, Math.PI * 2);
        ctx.stroke();
        ctx.restore();
      }
      const rim = safeColor(b.stones.black.rim);
      if (rim) {
        ctx.save();
        ctx.strokeStyle = rim;
        ctx.lineWidth = Math.max(1, spacing * 0.028);
        ctx.beginPath();
        ctx.arc(cx, cy, r * 0.92, 0, Math.PI * 2);
        ctx.stroke();
        ctx.restore();
      }
    } else {
      const stroke = safeColor(b.stones.white.stroke);
      if (stroke) {
        ctx.save();
        ctx.strokeStyle = stroke;
        ctx.lineWidth = Math.max(1, spacing * 0.034);
        ctx.beginPath();
        ctx.arc(cx, cy, r * 0.97, 0, Math.PI * 2);
        ctx.stroke();
        ctx.restore();
      }
    }
  }

  private drawLastMove(ctx: CanvasRenderingContext2D, geo: ReturnType<typeof computeGeometry>, state: StateSnapshot): void {
    const last = state.last_move;
    if (!last) return;
    const b = this.theme.board;
    const p = geo.point(last.x, last.y);
    const dotR = Math.max(2, b.lastMove.radius * 1.2 * geo.spacing);
    const ringR = Math.max(dotR + 2, b.lastMove.radius * 3.2 * geo.spacing);
    ctx.save();
    ctx.fillStyle = b.lastMove.color;
    ctx.beginPath();
    ctx.arc(p.x, p.y, dotR, 0, Math.PI * 2);
    ctx.fill();
    ctx.strokeStyle = b.lastMove.ring;
    ctx.lineWidth = Math.max(1.1, geo.spacing * 0.035);
    ctx.beginPath();
    ctx.arc(p.x, p.y, ringR, 0, Math.PI * 2);
    ctx.stroke();
    ctx.restore();
  }
}
