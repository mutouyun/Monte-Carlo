// DOM mirror of the Canvas board: one real button per intersection with
// roving tabindex, arrow-key navigation and accessible labels. It also carries
// pointer clicks so mouse/touch and keyboard hit the exact same points.

import { computeGeometry } from '../render/geometry.ts';

export interface MirrorCell {
  color: 'black' | 'white' | null;
  legal: boolean;
  forbidden?: string;
  lastMove?: boolean;
}

export interface BoardMirrorOptions {
  onActivate(x: number, y: number): void;
  onHover?(point: { x: number; y: number } | null): void;
}

function columnName(x: number): string {
  let n = x;
  let out = '';
  for (;;) {
    out = String.fromCharCode(65 + (n % 26)) + out;
    n = Math.floor(n / 26) - 1;
    if (n < 0) break;
  }
  return out;
}

export class BoardMirror {
  private readonly container: HTMLElement;
  private readonly options: BoardMirrorOptions;
  private readonly observer: ResizeObserver | null = null;
  private readonly buttons = new Map<string, HTMLButtonElement>();
  private readonly info = new Map<string, MirrorCell>();
  private boardSize = 0;
  private marginRatio = 0.08;
  private interactive = false;
  private cursorX = 0;
  private cursorY = 0;
  private hoveredKey: string | null = null;

  constructor(container: HTMLElement, options: BoardMirrorOptions) {
    this.container = container;
    this.options = options;
    this.container.addEventListener('keydown', this.onKeyDown);
    this.container.addEventListener('pointerover', this.onPointerOver);
    this.container.addEventListener('pointerout', this.onPointerOut);
    if (typeof ResizeObserver !== 'undefined') {
      this.observer = new ResizeObserver(() => this.layout());
      this.observer.observe(this.container);
    }
    window.addEventListener('resize', this.onResize);
  }

  dispose(): void {
    this.observer?.disconnect();
    window.removeEventListener('resize', this.onResize);
    this.container.removeEventListener('keydown', this.onKeyDown);
    this.container.removeEventListener('pointerover', this.onPointerOver);
    this.container.removeEventListener('pointerout', this.onPointerOut);
  }

  private readonly onResize = (): void => {
    this.layout();
  };

  setMarginRatio(ratio: number): void {
    this.marginRatio = Number.isFinite(ratio) ? ratio : 0.08;
    this.layout();
  }

  /**
   * Update labels, legality and enabled state. Rebuilds buttons only when the
   * board size changes so theme/state updates preserve focus.
   */
  update(boardSize: number, cells: ReadonlyArray<'black' | 'white' | null>, interactive: boolean, describe: (x: number, y: number) => MirrorCell): void {
    const size = Math.max(2, Math.floor(boardSize));
    if (size !== this.boardSize) {
      this.rebuild(size);
      this.boardSize = size;
      this.cursorX = Math.floor((size - 1) / 2);
      this.cursorY = Math.floor((size - 1) / 2);
    }
    this.interactive = interactive;
    this.container.setAttribute('aria-hidden', 'false');
    for (let y = 0; y < size; y += 1) {
      for (let x = 0; x < size; x += 1) {
        const key = `${x},${y}`;
        const button = this.buttons.get(key);
        if (!button) continue;
        const cell = describe(x, y);
        const effectiveLegal = interactive && cell.legal;
        this.info.set(key, { ...cell, legal: effectiveLegal });
        const color = cells[y * size + x] ?? cell.color;
        const state = color === 'black' ? '黑子' : color === 'white' ? '白子' : '空点';
        const extra: string[] = [];
        if (cell.lastMove) extra.push('末手');
        if (cell.forbidden) extra.push(`禁手：${cell.forbidden}`);
        else if (color === null && interactive) extra.push(effectiveLegal ? '可落子' : '不可落子');
        const label = `${columnName(x)}${y + 1}，${state}${extra.length ? `，${extra.join('，')}` : ''}`;
        button.setAttribute('aria-label', label);
        button.setAttribute('aria-disabled', effectiveLegal ? 'false' : 'true');
        button.dataset.legal = effectiveLegal ? 'true' : 'false';
        button.dataset.color = color ?? 'empty';
        button.tabIndex = x === this.cursorX && y === this.cursorY ? 0 : -1;
      }
    }
    this.layout();
  }

  private rebuild(size: number): void {
    this.buttons.clear();
    this.info.clear();
    this.container.replaceChildren();
    const fragment = document.createDocumentFragment();
    for (let y = 0; y < size; y += 1) {
      for (let x = 0; x < size; x += 1) {
        const button = document.createElement('button');
        button.type = 'button';
        button.className = 'board-point';
        button.dataset.testid = 'board-point';
        button.dataset.x = String(x);
        button.dataset.y = String(y);
        button.tabIndex = -1;
        button.addEventListener('click', () => this.activate(x, y));
        button.addEventListener('focus', () => this.moveCursor(x, y, false));
        this.buttons.set(`${x},${y}`, button);
        fragment.append(button);
      }
    }
    this.container.append(fragment);
  }

  private activate(x: number, y: number): void {
    this.moveCursor(x, y, false);
    const cell = this.info.get(`${x},${y}`);
    if (!cell || !this.interactive || !cell.legal) return;
    this.options.onActivate(x, y);
  }

  private moveCursor(x: number, y: number, focus: boolean): void {
    if (x < 0 || y < 0 || x >= this.boardSize || y >= this.boardSize) return;
    const previous = `${this.cursorX},${this.cursorY}`;
    this.cursorX = x;
    this.cursorY = y;
    const prevButton = this.buttons.get(previous);
    if (prevButton) prevButton.tabIndex = -1;
    const button = this.buttons.get(`${x},${y}`);
    if (button) {
      button.tabIndex = 0;
      if (focus) button.focus();
    }
    if (focus) this.setHover(x, y);
  }

  private setHover(x: number | null, y: number | null): void {
    const key = x === null || y === null ? null : `${x},${y}`;
    if (this.hoveredKey === key) return;
    this.hoveredKey = key;
    if (!this.options.onHover) return;
    if (key === null) {
      this.options.onHover(null);
    } else {
      const cell = this.info.get(key);
      this.options.onHover(cell && cell.legal && this.interactive ? { x: x as number, y: y as number } : null);
    }
  }

  private readonly onKeyDown = (event: KeyboardEvent): void => {
    if (this.boardSize < 2) return;
    const target = event.target as HTMLElement | null;
    if (!target?.classList.contains('board-point')) return;
    let dx = 0;
    let dy = 0;
    switch (event.key) {
      case 'ArrowLeft': dx = -1; break;
      case 'ArrowRight': dx = 1; break;
      case 'ArrowUp': dy = -1; break;
      case 'ArrowDown': dy = 1; break;
      case 'Home': dx = -this.cursorX; break;
      case 'End': dx = this.boardSize - 1 - this.cursorX; break;
      default: return;
    }
    event.preventDefault();
    event.stopPropagation();
    const nx = Math.min(this.boardSize - 1, Math.max(0, this.cursorX + dx));
    const ny = Math.min(this.boardSize - 1, Math.max(0, this.cursorY + dy));
    this.moveCursor(nx, ny, true);
  };

  private readonly onPointerOver = (event: PointerEvent): void => {
    const target = event.target as HTMLElement | null;
    if (!target?.classList.contains('board-point')) return;
    const x = Number(target.dataset.x);
    const y = Number(target.dataset.y);
    if (Number.isInteger(x) && Number.isInteger(y)) this.setHover(x, y);
  };

  private readonly onPointerOut = (event: PointerEvent): void => {
    const related = event.relatedTarget as HTMLElement | null;
    if (related?.classList.contains('board-point')) return;
    this.setHover(null, null);
  };

  layout(): void {
    if (this.boardSize < 2 || this.buttons.size === 0) return;
    const width = this.container.clientWidth;
    if (!Number.isFinite(width) || width < 2) return;
    const geo = computeGeometry(width, this.boardSize, this.marginRatio);
    const sizePx = Math.max(10, geo.spacing);
    for (const [key, button] of this.buttons) {
      const [xs, ys] = key.split(',');
      const x = Number(xs);
      const y = Number(ys);
      const p = geo.point(x, y);
      button.style.left = `${p.x}px`;
      button.style.top = `${p.y}px`;
      button.style.width = `${sizePx}px`;
      button.style.height = `${sizePx}px`;
    }
  }
}
