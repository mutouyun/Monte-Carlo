// five P3a browser application: local gateway transport, real protocol play, settings,
// accessible board mirror, AI progress/cancel, and (incrementally) undo/hint/review.
// Rules live exclusively in the engine: this module only consumes protocol state/events.

import './styles/app.css';
import { DEFAULT_CAPABILITIES, GameClient } from './protocol/client.ts';
import { PROTOCOL_SCHEMA } from './protocol/generated/protocol-schema.generated.ts';
import type {
  Candidate,
  GameRecord,
  GameSpec,
  HelloResponseData,
  SearchStats,
  SearchFinishedPayload,
  StateSnapshot,
  ThinkingPayload,
} from './protocol/generated/protocol-v1.ts';
import { consumeGatewayTokenFromLocation } from './transport/token.ts';
import { WebSocketTransport } from './transport/websocket.ts';
import { ThemeRegistry } from './theme/theme-registry.ts';
import { ThemeController } from './theme/theme-controller.ts';
import { themeToCanvasTheme } from './theme/canvas-theme.ts';
import { resolveBrandGlyph } from './theme/brand-mark.ts';
import { resolveComponentFontFamily } from './theme/font-role.ts';
import type { ThemeV1 } from './theme/contract.ts';
import { BoardRenderer } from './render/board-renderer.ts';
import { baseViewFromState, buildReplayView, candidatesFromVisits, type BoardView } from './render/board-model.ts';
import { BoardMirror } from './a11y/board-mirror.ts';
import {
  SEARCH_OVERRIDE_KEYS,
  buildGameSpec,
  cloneSettings,
  configurableRuleFields,
  difficultySearchBase,
  findDifficulty,
  findRule,
  ruleFieldValueLabel,
  ruleFixedSummary,
  ruleLabel,
  searchLimits,
  settingsFromGameSpec,
  type GameSettings,
  type RuleFieldDef,
  type SearchOverrideKey,
  type SettingsError,
} from './game/settings.ts';
import {
  candidateSummaryText,
  candidateText,
  coordLabel,
  describeError,
  difficultyLabel,
  effectiveModelLabels,
  fallbackReasonLabel,
  formatInt,
  formatMs,
  formatQ,
  playerLabel,
  resultSummary,
  resultTitle,
  searchStatItems,
  stopReasonLabel,
  type StatItem,
  type UiError,
} from './ui/text.ts';

const CLIENT_INFO = { name: 'five-web', version: '0.4.0-p3a' };
const STORAGE_HINT = '本机连接 · 127.0.0.1';

function getEl<T extends HTMLElement>(testId: string, root: ParentNode = document): T {
  const el = root.querySelector<T>(`[data-testid="${testId}"]`);
  if (!el) throw new Error(`missing UI element: data-testid=${testId}`);
  return el;
}

function isRecord(value: unknown): value is Record<string, unknown> {
  return !!value && typeof value === 'object' && !Array.isArray(value);
}

// ---------------- DOM ----------------
const app = getEl<HTMLDivElement>('app');
const statusEl = getEl<HTMLElement>('status');
const statusTitle = getEl<HTMLElement>('status-title');
const statusSub = getEl<HTMLElement>('status-sub');
const statusBadge = getEl<HTMLElement>('status-badge');
const statusHint = getEl<HTMLElement>('status-hint');
const placeholder = getEl<HTMLElement>('board-placeholder');
const placeholderText = getEl<HTMLElement>('placeholder-text');
const placeholderSub = getEl<HTMLElement>('placeholder-sub');
const reloadButton = getEl<HTMLButtonElement>('reload-button');
const reconnectButton = getEl<HTMLButtonElement>('reconnect-button');
const boardFrame = getEl<HTMLElement>('board-frame');
const boardCanvas = getEl<HTMLCanvasElement>('board');
const boardPoints = getEl<HTMLElement>('board-points');
const boardLock = getEl<HTMLElement>('board-lock');
const boardLockTitle = getEl<HTMLElement>('board-lock-title');
const boardLockSub = getEl<HTMLElement>('board-lock-sub');
const serverInfo = getEl<HTMLElement>('server-info');
const brandMark = getEl<HTMLElement>('brand-mark');
const brandWord = getEl<HTMLElement>('brand-word');
const openSettingsButton = getEl<HTMLButtonElement>('open-settings');
const openReviewButton = getEl<HTMLButtonElement>('open-review');
const ruleInfo = getEl<HTMLElement>('rule-info');
const geometryInfo = getEl<HTMLElement>('geometry-info');
const moveCount = getEl<HTMLElement>('move-count');
const playersInfo = getEl<HTMLElement>('players-info');
const engineInfo = getEl<HTMLElement>('engine-info');
const modelInfo = getEl<HTMLElement>('model-info');
const modelRow = getEl<HTMLElement>('model-row');
const sessionInfo = getEl<HTMLElement>('session-info');
const newGameButton = getEl<HTMLButtonElement>('new-game-button');
const actionsCard = getEl<HTMLElement>('actions-card');
const undoButton = getEl<HTMLButtonElement>('undo-button');
const hintButton = getEl<HTMLButtonElement>('hint-button');
const lastAiNote = getEl<HTMLElement>('last-ai');
const forbiddenInfo = getEl<HTMLElement>('forbidden-info');
const detailsCard = getEl<HTMLElement>('details-card');
const hintUnavailable = getEl<HTMLElement>('hint-unavailable');
const noticeCard = getEl<HTMLElement>('notice');
const noticeText = getEl<HTMLElement>('notice-text');
const noticeDetail = getEl<HTMLElement>('notice-detail');
const noticeClose = getEl<HTMLButtonElement>('notice-close');
const searchCard = getEl<HTMLElement>('search-card');
const searchTitle = getEl<HTMLElement>('search-title');
const searchTimer = getEl<HTMLElement>('search-timer');
const searchSub = getEl<HTMLElement>('search-sub');
const searchStats = getEl<HTMLElement>('search-stats');
const candidateList = getEl<HTMLOListElement>('candidate-list');
const searchDetails = getEl<HTMLDetailsElement>('search-details');
const searchDetailsBody = getEl<HTMLElement>('search-details-body');
const cancelButton = getEl<HTMLButtonElement>('cancel-button');
const resumeAiButton = getEl<HTMLButtonElement>('resume-ai-button');
const hintCard = getEl<HTMLElement>('hint-card');
const hintTitle = getEl<HTMLElement>('hint-title');
const hintMeta = getEl<HTMLElement>('hint-meta');
const hintSub = getEl<HTMLElement>('hint-sub');
const hintStats = getEl<HTMLElement>('hint-stats');
const hintCandidates = getEl<HTMLOListElement>('hint-candidates');
const hintDetails = getEl<HTMLDetailsElement>('hint-details');
const hintDetailsBody = getEl<HTMLElement>('hint-details-body');
const hintApplyButton = getEl<HTMLButtonElement>('hint-apply-button');
const hintIgnoreButton = getEl<HTMLButtonElement>('hint-ignore-button');
const hintCancelButton = getEl<HTMLButtonElement>('hint-cancel-button');
const liveRegion = getEl<HTMLElement>('live-region');
const alertRegion = getEl<HTMLElement>('alert-region');
const currentThemeLabel = getEl<HTMLElement>('current-theme');
const themeSwitcher = getEl<HTMLDivElement>('theme-switcher');

// Settings dialog
const settingsDialog = getEl<HTMLDialogElement>('settings-dialog');
const settingsClose = getEl<HTMLButtonElement>('settings-close');
const settingsCancel = getEl<HTMLButtonElement>('settings-cancel');
const settingsApply = getEl<HTMLButtonElement>('settings-apply');
const settingsRule = getEl<HTMLSelectElement>('setting-rule');
const settingsSide = getEl<HTMLSelectElement>('setting-side');
const settingsDifficulty = getEl<HTMLSelectElement>('setting-difficulty');
const settingsDifficultyField = getEl<HTMLElement>('difficulty-field');
const ruleSummary = getEl<HTMLElement>('rule-summary');
const ruleFields = getEl<HTMLElement>('rule-fields');
const settingsMessage = getEl<HTMLElement>('settings-message');

const overrideInputs: Record<SearchOverrideKey, HTMLInputElement> = {
  time_limit_ms: getEl<HTMLInputElement>('setting-time'),
  max_simulations: getEl<HTMLInputElement>('setting-simulations'),
  max_depth: getEl<HTMLInputElement>('setting-depth'),
  threads: getEl<HTMLInputElement>('setting-threads'),
  max_candidates: getEl<HTMLInputElement>('setting-candidates'),
};
const overrideHints: Record<SearchOverrideKey, HTMLElement> = {
  time_limit_ms: getEl<HTMLElement>('hint-time'),
  max_simulations: getEl<HTMLElement>('hint-simulations'),
  max_depth: getEl<HTMLElement>('hint-depth'),
  threads: getEl<HTMLElement>('hint-threads'),
  max_candidates: getEl<HTMLElement>('hint-candidates-limit'),
};

// Confirm dialog
const confirmDialog = getEl<HTMLDialogElement>('confirm-dialog');
const confirmText = getEl<HTMLElement>('confirm-text');
const confirmAccept = getEl<HTMLButtonElement>('confirm-accept');
const confirmCancel = getEl<HTMLButtonElement>('confirm-cancel');

// Review dialog
const reviewDialog = getEl<HTMLDialogElement>('review-dialog');
const reviewClose = getEl<HTMLButtonElement>('review-close');
const reviewCanvas = getEl<HTMLCanvasElement>('review-canvas');
const reviewFirst = getEl<HTMLButtonElement>('review-first');
const reviewPrev = getEl<HTMLButtonElement>('review-prev');
const reviewNext = getEl<HTMLButtonElement>('review-next');
const reviewLast = getEl<HTMLButtonElement>('review-last');
const reviewStep = getEl<HTMLElement>('review-step');
const reviewSummary = getEl<HTMLElement>('review-summary');
const reviewSourceRow = getEl<HTMLElement>('review-source-row');
const reviewToggleSource = getEl<HTMLButtonElement>('review-toggle-source');
const reviewMoves = getEl<HTMLOListElement>('review-moves');
const reviewDetail = getEl<HTMLElement>('review-detail');
const reviewAnalysisNote = getEl<HTMLElement>('review-analysis-note');

// ---------------- theme ----------------
const themeRegistry = new ThemeRegistry();
const themeController = new ThemeController(themeRegistry);
const boardRenderer = new BoardRenderer(boardCanvas, themeToCanvasTheme(themeController.current));
const reviewRenderer = new BoardRenderer(reviewCanvas, themeToCanvasTheme(themeController.current));

const themeButtons = new Map<string, HTMLButtonElement>();
for (const summary of themeRegistry.list()) {
  const button = document.createElement('button');
  button.type = 'button';
  button.className = 'skin-option';
  button.setAttribute('role', 'radio');
  button.setAttribute('aria-checked', 'false');
  button.setAttribute('data-testid', `theme-option-${summary.themeId}`);
  button.dataset.themeId = summary.themeId;
  const check = document.createElement('span');
  check.className = 'skin-check';
  check.setAttribute('aria-hidden', 'true');
  check.textContent = '✓';
  const text = document.createElement('span');
  text.className = 'skin-option-text';
  const name = document.createElement('span');
  name.className = 'skin-option-name';
  name.textContent = summary.name;
  const meta = document.createElement('span');
  meta.className = 'skin-option-meta';
  meta.textContent = `${summary.themeId} · ${summary.scheme}${summary.isDefault ? ' · 默认' : ''}`;
  text.append(name, meta);
  button.append(check, text);
  button.addEventListener('click', () => {
    themeController.switchTheme(summary.themeId);
  });
  themeSwitcher.append(button);
  themeButtons.set(summary.themeId, button);
}

function syncThemeUi(theme: ThemeV1): void {
  currentThemeLabel.textContent = `${theme.name} · v${theme.version}`;
  brandMark.textContent = resolveBrandGlyph(theme);
  brandMark.style.fontFamily = resolveComponentFontFamily(theme, 'brandMark');
  brandWord.style.fontFamily = resolveComponentFontFamily(theme, 'brandWord');
  statusTitle.style.fontFamily = resolveComponentFontFamily(theme, 'status', 'titleFontRole');
  app.dataset.theme = theme.theme_id;
  for (const [themeId, button] of themeButtons) {
    button.setAttribute('aria-checked', themeId === theme.theme_id ? 'true' : 'false');
  }
  boardRenderer.setTheme(themeToCanvasTheme(theme));
  reviewRenderer.setTheme(themeToCanvasTheme(theme));
  mirror.setMarginRatio(theme.tokens.board.margin);
}

themeController.onChange(syncThemeUi);

// ---------------- state ----------------
type AppPhase = 'connecting' | 'preparing' | 'ready' | 'error';
let appPhase: AppPhase = 'connecting';
let hello: HelloResponseData | null = null;
let lastState: StateSnapshot | null = null;
let previousState: StateSnapshot | null = null;
let aiPaused = false;
let aiPausedReason: 'cancelled' | 'error' | null = null;
let aiRequestPending = false;
let aiRequestId: number | null = null;
let aiThinking: ThinkingPayload | null = null;
let aiLastFinished: SearchFinishedPayload | null = null;
let aiPauseMessage = '';
let fallbackNoticeRequestId: number | null = null;
let cancelPending = false;
let busyMove: { x: number; y: number } | null = null;
let busyNewGame = false;
let undoInFlight = false;
let disconnected = false;
let activeSettings: GameSettings | null = null;
let settingsDraft: GameSettings | null = null;
let ruleFieldElements = new Map<string, HTMLInputElement | HTMLSelectElement>();
let confirmResolve: ((ok: boolean) => void) | null = null;
let noticeTimer: number | null = null;
let hintRequestPending = false;
let hintRequestId: number | null = null;
let hintThinking: ThinkingPayload | null = null;
let hintResult: SearchFinishedPayload | null = null;
let hintError: string | null = null;
let hintCancelPending = false;
let aiClockStartedAt: number | null = null;
let aiClockTimer: number | null = null;
let currentRecord: GameRecord | null = null;
let reviewRecord: GameRecord | null = null;
let reviewShowingPrevious = false;
let reviewHasPrevious = false;
let reviewStepValue = 0;
let reviewRecordBoardSize = 15;
let reviewMoveButtons: HTMLButtonElement[] = [];

const mirror = new BoardMirror(boardPoints, {
  onActivate: (x, y) => {
    void submitMove(x, y);
  },
  onHover: (point) => {
    boardRenderer.setHover(point);
  },
});
syncThemeUi(themeController.current);
boardRenderer.start();
reviewRenderer.start();

// ---------------- small helpers ----------------
function announce(text: string, assertive = false): void {
  const region = assertive ? alertRegion : liveRegion;
  region.textContent = '';
  window.setTimeout(() => {
    region.textContent = text;
  }, 20);
}

function showNotice(title: string, message: string, detail = '', kind: 'error' | 'info' = 'error'): void {
  if (noticeTimer !== null) {
    window.clearTimeout(noticeTimer);
    noticeTimer = null;
  }
  noticeCard.hidden = false;
  noticeCard.dataset.kind = kind;
  noticeCard.setAttribute('role', kind === 'error' ? 'alert' : 'status');
  noticeText.textContent = title === message ? message : `${title}：${message}`;
  noticeDetail.textContent = detail;
  noticeDetail.hidden = detail.length === 0;
  if (kind === 'error') announce(message, true);
  if (kind === 'info') {
    noticeTimer = window.setTimeout(() => {
      noticeTimer = null;
      if (!noticeCard.hidden && noticeCard.dataset.kind === 'info') clearNotice();
    }, 4500);
  }
}

function showUiError(error: UiError): void {
  showNotice(error.title, error.message, error.detail, 'error');
}

function clearNotice(): void {
  if (noticeTimer !== null) {
    window.clearTimeout(noticeTimer);
    noticeTimer = null;
  }
  noticeCard.hidden = true;
  noticeText.textContent = '';
  noticeDetail.textContent = '';
  noticeDetail.hidden = true;
}

function sideName(color: string): string {
  return color === 'black' ? '黑方' : color === 'white' ? '白方' : color;
}

function engineFor(engineId: string | null | undefined) {
  return hello?.engines.find((e) => e.engine_id === engineId);
}

function engineDisplay(engineId: string | null | undefined): string {
  if (!engineId) return '—';
  const engine = engineFor(engineId);
  return engine ? `${engine.display_name} v${engine.engine_version}` : engineId;
}

function depthSemanticsFor(stats: { engine_id?: string } | null | undefined): string | undefined {
  return engineFor(stats?.engine_id)?.capabilities.depth_semantics;
}

function supports(capability: string): boolean {
  return !!hello && Array.isArray(hello.capabilities) && hello.capabilities.includes(capability);
}

function emptyStats(container: HTMLElement): void {
  container.replaceChildren();
}

function fillStats(container: HTMLElement, items: StatItem[]): void {
  emptyStats(container);
  for (const item of items) {
    const wrap = document.createElement('div');
    wrap.className = 'stat';
    const label = document.createElement('span');
    label.className = 'stat-label';
    label.textContent = item.label;
    const value = document.createElement('span');
    value.className = 'stat-value';
    value.textContent = item.value;
    wrap.append(label, value);
    container.append(wrap);
  }
}

function fillCandidates(container: HTMLOListElement, texts: string[]): void {
  container.replaceChildren();
  texts.forEach((text, index) => {
    const li = document.createElement('li');
    li.className = 'candidate-item';
    const num = document.createElement('span');
    num.className = 'candidate-index';
    num.textContent = String(index + 1);
    const body = document.createElement('span');
    body.textContent = text;
    li.append(num, body);
    container.append(li);
  });
  container.hidden = texts.length === 0;
}

function fillDetailLines(container: HTMLElement, lines: string[]): void {
  container.replaceChildren();
  for (const line of lines) {
    const p = document.createElement('p');
    p.className = 'detail-line';
    p.textContent = line;
    container.append(p);
  }
}

/**
 * O4 "standard + collapsible details": Q/score/threads/stop reason and other
 * diagnostic fields stay inside the disclosure, never in the default card.
 */
function searchDetailLines(
  stats: SearchStats | null | undefined,
  candidates: ReadonlyArray<Candidate> | null | undefined,
  stopReason?: string | null,
): string[] {
  const lines: string[] = [];
  if (stats) {
    if (typeof stats.threads_effective === 'number') lines.push(`线程：${stats.threads_effective}`);
    if (typeof stats.nodes === 'number') lines.push(`节点：${formatInt(stats.nodes)}`);
    if (typeof stats.evaluations === 'number') lines.push(`评估：${formatInt(stats.evaluations)}`);
    if (typeof stats.seed_used === 'string' && stats.seed_used) lines.push(`种子：${stats.seed_used}`);
    if (stats.engine_id) lines.push(`引擎：${engineDisplay(stats.engine_id)}${stats.engine_version ? ` v${stats.engine_version}` : ''}`);
    if (stats.fallback_used) lines.push(`回退：${fallbackReasonLabel(stats.fallback_reason)}`);
  }
  if (stopReason) lines.push(`停止原因：${stopReasonLabel(stopReason)}`);
  const list = Array.isArray(candidates) ? candidates.slice(0, 5) : [];
  if (list.length > 0) {
    lines.push('候选详情：');
    list.forEach((candidate, index) => {
      lines.push(`${index + 1}. ${candidateText(candidate)}`);
    });
  }
  return lines;
}

// ---------------- status / controls ----------------
interface StatusView {
  state: AppPhase;
  title: string;
  sub: string;
  badge: string;
  hint: string;
  showBoard: boolean;
  showPlaceholder: boolean;
  showReload: boolean;
  showLock?: boolean;
  lockTitle?: string;
  lockSub?: string;
  placeholderSub?: string;
}

function applyStatus(view: StatusView): void {
  appPhase = view.state;
  app.dataset.appState = view.state;
  statusEl.dataset.state = view.state;
  statusTitle.textContent = view.title;
  statusSub.textContent = view.sub;
  statusBadge.textContent = view.badge;
  statusHint.textContent = view.hint;
  placeholderText.textContent = view.title;
  placeholderSub.textContent = view.placeholderSub ?? '';
  placeholderSub.hidden = !view.placeholderSub;
  placeholder.dataset.error = view.state === 'error' ? 'true' : 'false';
  reloadButton.hidden = !view.showReload;
  boardFrame.hidden = !view.showBoard;
  placeholder.hidden = !view.showPlaceholder;
  boardLock.hidden = !view.showLock;
  if (view.showLock) {
    boardLockTitle.textContent = view.lockTitle ?? view.title;
    boardLockSub.textContent = view.lockSub ?? view.sub;
  }
  if (view.state === 'connecting') serverInfo.textContent = '正在连接…';
  if (view.state === 'error') serverInfo.textContent = '未连接';
  if (view.showBoard) requestAnimationFrame(() => boardRenderer.draw());
  applyControls();
  renderSearchCard();
}

function interactiveBoard(): boolean {
  return !!lastState
    && appPhase === 'ready'
    && !disconnected
    && !busyNewGame
    && !undoInFlight
    && lastState.phase === 'human_turn';
}

function legalSetOf(state: StateSnapshot): Set<string> {
  return new Set(state.legal_moves.map((p) => `${p.x},${p.y}`));
}

function forbiddenMapOf(state: StateSnapshot): Map<string, string> {
  const map = new Map<string, string>();
  for (const p of state.forbidden_points ?? []) {
    map.set(`${p.x},${p.y}`, p.reason_text || p.reason_code);
  }
  return map;
}

function updateBoardMirror(): void {
  if (!lastState) {
    mirror.update(2, [], false, () => ({ color: null, legal: false }));
    return;
  }
  const state = lastState;
  const legalSet = legalSetOf(state);
  const forbidden = forbiddenMapOf(state);
  const interactive = interactiveBoard();
  mirror.update(state.geometry.size, state.cells, interactive, (x, y) => {
    const index = y * state.geometry.size + x;
    const color = state.cells[index] ?? null;
    const key = `${x},${y}`;
    const forbiddenText = forbidden.get(key);
    const legal = state.phase === 'human_turn' && color === null && legalSet.has(key) && !forbiddenText;
    return {
      color,
      legal,
      forbidden: forbiddenText,
      lastMove: state.last_move?.x === x && state.last_move?.y === y,
    };
  });
}

function liveBoardView(state: StateSnapshot): BoardView {
  const view = baseViewFromState(state);
  if (state.phase === 'ai_thinking' && aiThinking && client.supports('thinking_candidates')) {
    view.candidates = (aiThinking.candidates ?? []).slice(0, 3);
  }
  if (state.phase === 'human_turn' && hintResult?.best) {
    view.hint = hintResult.best;
  }
  return view;
}

function renderBoardView(animate = true): void {
  if (!lastState) return;
  boardRenderer.setView(liveBoardView(lastState), { animate });
  updateBoardMirror();
  const state = lastState;
  const legalCount = state.legal_moves.length;
  boardCanvas.setAttribute(
    'aria-label',
    `五子棋棋盘，${state.geometry.size}×${state.geometry.size}，手数 ${state.move_count}，${sideName(state.side_to_move)}行棋，可落点 ${legalCount} 个`,
  );
}

function applyControls(): void {
  const hasState = !!lastState;
  const ready = appPhase === 'ready' && hasState && !busyNewGame && !undoInFlight && !disconnected;
  openSettingsButton.disabled = !hello || appPhase === 'error' || disconnected;
  actionsCard.hidden = appPhase !== 'ready';
  const reviewCapable = !!hello && supports('record');
  openReviewButton.hidden = !reviewCapable;
  const hintBusy = hintRequestPending || hintRequestId !== null || hintCancelPending;
  const reviewBlocked = !ready || !lastState || busyMove !== null || cancelPending || hintBusy
    || lastState.phase === 'ai_thinking';
  openReviewButton.disabled = reviewBlocked;
  openReviewButton.title = !reviewCapable ? ''
    : !lastState ? '请等待对局开始'
      : busyNewGame ? '正在开始新对局'
        : lastState.phase === 'ai_thinking' ? 'AI 思考中，落子后再复盘'
          : hintBusy ? '提示计算中，结束后可复盘'
            : busyMove || undoInFlight || cancelPending ? '请等待当前操作完成'
              : '复盘本局（只读回放）';
  const undoCapable = !!hello && supports('undo');
  undoButton.hidden = !undoCapable;
  const humanMove = !!lastState && lastState.move_history.some((m) => m.source === 'human');
  const undoBlocked = !ready || !lastState || busyMove !== null || undoInFlight || cancelPending
    || lastState.phase === 'waiting' || !humanMove;
  undoButton.disabled = undoBlocked;
  if (!undoCapable) undoButton.title = '';
  else if (!lastState) undoButton.title = '请等待对局开始';
  else if (undoInFlight) undoButton.title = '正在悔棋…';
  else if (cancelPending) undoButton.title = '正在取消 AI 思考，请稍候';
  else if (busyMove) undoButton.title = '正在落子，请稍候';
  else if (!humanMove) undoButton.title = '还没有你的落子可以悔棋';
  else if (lastState.phase === 'ai_thinking') undoButton.title = '取消 AI 思考并悔棋（撤回你最近的一手）';
  else if (lastState.phase === 'game_over') undoButton.title = '悔棋并继续对局';
  else if (lastState.phase === 'ai_turn' && aiPaused) undoButton.title = '悔棋（撤回你最近的一手）';
  else undoButton.title = '悔棋（撤回你最近的一手及之后着法）';
  const hintCapable = !!hello && supports('hint');
  hintButton.hidden = !hintCapable;
  hintUnavailable.hidden = !hello || hintCapable;
  const hintActive = hintRequestPending || hintRequestId !== null || hintThinking !== null || hintCancelPending;
  const hintBlocked = !ready || !lastState || lastState.phase !== 'human_turn' || hintActive || undoInFlight || busyMove !== null;
  hintButton.disabled = hintBlocked;
  hintButton.title = !hintCapable ? ''
    : !lastState ? '请等待对局开始'
      : hintActive ? '正在计算提示…'
        : lastState.phase !== 'human_turn' ? '轮到你落子时才能请求提示'
          : hintResult ? '重新请求提示' : '请求提示（不会落子）';
  hintButton.textContent = hintResult ? '重新提示' : '提示';
  newGameButton.disabled = !ready || !lastState;
  newGameButton.textContent = lastState?.phase === 'game_over' ? '再来一局' : '新对局';
  newGameButton.classList.toggle('btn-primary', lastState?.phase === 'game_over');
  newGameButton.title = !ready ? '请等待当前操作完成' : '';
  if (noticeCard.hidden) noticeDetail.hidden = true;
  renderHintCard();
  syncDetailsVisibility();
  updateBoardMirror();
}

function syncDetailsVisibility(): void {
  detailsCard.hidden = !searchCard.hidden || !hintCard.hidden;
}

function refreshReadyStatus(): void {
  if (appPhase !== 'ready' || !lastState) return;
  applyStatus(liveStatus(lastState));
}

function liveStatus(state: StateSnapshot): StatusView {
  const base = { state: 'ready' as const, showBoard: true, showPlaceholder: false, showReload: false, showLock: false };
  if (state.phase === 'human_turn') {
    return {
      ...base,
      title: '轮到你落子',
      sub: `当前轮到${sideName(state.side_to_move)}，已落 ${state.move_count} 手。`,
      badge: '对局中',
      hint: '点击棋盘交点，或用方向键选择后按 Enter。',
    };
  }
  if (state.phase === 'ai_thinking') {
    const pending = cancelPending;
    return {
      ...base,
      title: pending ? '正在取消思考…' : 'AI 正在思考',
      sub: `${sideName(state.side_to_move)} · 正在计算第 ${state.move_count + 1} 手`,
      badge: pending ? '取消中' : '思考中',
      hint: pending ? '等待引擎确认取消。' : 'AI 正在计算，可随时取消。',
    };
  }
  if (state.phase === 'ai_turn') {
    if (aiPaused) {
      const cancelled = aiPausedReason === 'cancelled';
      return {
        ...base,
        title: cancelled ? 'AI 思考已取消' : 'AI 暂时无法完成思考',
        sub: cancelled ? 'AI 尚未落子。可以让 AI 继续走，或悔棋撤回你的上一手。' : (aiPauseMessage || 'AI 尚未落子。你可以重试，或悔棋撤回上一手。'),
        badge: '已暂停',
        hint: cancelled ? '按“让 AI 继续走”恢复；不会自动重试。' : '按“重试思考”再次请求；不会自动重试。',
      };
    }
    return {
      ...base,
      title: '等待 AI 落子',
      sub: '轮到 AI，正在启动思考…',
      badge: '对局中',
      hint: aiRequestPending ? '正在请求 AI 思考…' : '轮到你之后由 AI 思考。',
    };
  }
  if (state.phase === 'game_over') {
    return {
      ...base,
      title: resultTitle(state.result),
      sub: resultSummary(state.result),
      badge: '已结束',
      hint: `共 ${state.move_count} 手 · 会话 ${state.session}`,
    };
  }
  if (state.phase === 'waiting') {
    return {
      ...base,
      title: '等待开始',
      sub: '服务端尚未开始对局。',
      badge: '等待',
      hint: `会话 ${state.session}`,
    };
  }
  return {
    ...base,
    title: '对局进行中',
    sub: `当前阶段：${state.phase}`,
    badge: '对局中',
    hint: `会话 ${state.session}`,
  };
}

function failureView(err: unknown): StatusView {
  const info = describeError(err);
  const hasBoard = lastState !== null;
  const transport = info.code === 'transport_closed' || info.code === 'transport_error';
  if (transport) {
    return {
      state: 'error',
      title: hasBoard ? '连接已断开' : '无法连接本机引擎',
      sub: hasBoard
        ? '与引擎的连接已关闭；当前对局无法恢复。请重新加载页面以重新连接。'
        : '授权失败或引擎尚未就绪。请通过本地启动器打开界面；若仍失败，请重新启动启动器。',
      badge: hasBoard ? '已断开' : '连接失败',
      hint: hasBoard ? '旧对局不会恢复' : STORAGE_HINT,
      showBoard: hasBoard,
      showPlaceholder: !hasBoard,
      showReload: !hasBoard,
      showLock: hasBoard,
      lockTitle: '连接已断开',
      lockSub: '当前对局无法恢复。重新连接会建立新的会话与棋局。',
      placeholderSub: info.message,
    };
  }
  return {
    state: 'error',
    title: info.title,
    sub: info.message,
    badge: '连接失败',
    hint: info.code === 'gateway_unavailable' ? STORAGE_HINT : (info.detail || STORAGE_HINT),
    showBoard: hasBoard,
    showPlaceholder: !hasBoard,
    showReload: true,
    showLock: hasBoard,
    lockTitle: info.title,
    lockSub: info.message,
    placeholderSub: info.message,
  };
}

// ---------------- protocol state rendering ----------------
function renderHello(data: HelloResponseData): void {
  serverInfo.textContent = `${data.server.name} ${data.server.version}`;
  openSettingsButton.disabled = false;
}

function renderDetails(state: StateSnapshot): void {
  const rule = findRule(hello, state.rule_id);
  ruleInfo.textContent = `${ruleLabel(rule, state.rule_id)} v${state.rule_version}`;
  geometryInfo.textContent = `${state.geometry.size} × ${state.geometry.size} · 连 ${state.geometry.win_length}`;
  moveCount.textContent = String(state.move_count);
  const difficulties = hello?.difficulties ?? [];
  playersInfo.textContent = `黑 ${playerLabel(state.players.black, difficulties)} / 白 ${playerLabel(state.players.white, difficulties)}`;
  const aiPlayer = state.players.black.type === 'ai' ? state.players.black : state.players.white.type === 'ai' ? state.players.white : null;
  const difficultyInfo = findDifficulty(hello, aiPlayer?.difficulty ?? hello?.default_game?.search?.difficulty);
  const engineId = hello?.default_game?.search?.engine_id ?? hello?.engines[0]?.engine_id;
  const engineName = engineDisplay(engineId);
  const difficultyText = aiPlayer ? difficultyLabel(aiPlayer.difficulty ?? difficultyInfo?.difficulty_id, difficultyInfo) : '双人';
  engineInfo.textContent = `${engineName} · ${difficultyText}`;
  const effectiveModels = effectiveModelLabels(state.players, hello?.models);
  modelRow.hidden = effectiveModels.length === 0;
  modelInfo.textContent = effectiveModels.join(' · ');
  sessionInfo.textContent = `${state.session} · v${state.state_version}`;
  const forbidden = state.forbidden_points ?? [];
  forbiddenInfo.hidden = forbidden.length === 0;
  forbiddenInfo.textContent = forbidden.length === 0
    ? ''
    : `禁手点：${forbidden.slice(0, 6).map((p) => `${coordLabel(p)}（${p.reason_text || p.reason_code}）`).join('、')}${forbidden.length > 6 ? ` 等 ${forbidden.length} 个` : ''}`;
  app.dataset.session = state.session;
  app.dataset.stateVersion = String(state.state_version);
  app.dataset.moveCount = String(state.move_count);
  app.dataset.phase = state.phase;
}

function renderLastAi(state: StateSnapshot): void {
  const history = state.move_history;
  const last = history.length > 0 ? history[history.length - 1] : null;
  if (!last || last.source !== 'ai') {
    lastAiNote.hidden = true;
    lastAiNote.textContent = '';
    return;
  }
  const parts: string[] = [`AI 已落子 ${coordLabel(last)}`];
  if (typeof last.simulations === 'number') parts.push(`${formatInt(last.simulations)} 次模拟`);
  if (typeof last.elapsed_ms === 'number') parts.push(formatMs(last.elapsed_ms));
  if (typeof last.root_value === 'number') parts.push(`Q ${last.root_value.toFixed(3)}`);
  if (Array.isArray(last.visits)) parts.push(`${last.visits.length} 个候选`);
  let fallback = '';
  const finished = aiLastFinished;
  if (finished && (last.request_id === undefined || finished.request_id === last.request_id) && finished.stats?.fallback_used) {
    const engine = engineDisplay(finished.stats.engine_id);
    fallback = `已回退到 ${engine}（${fallbackReasonLabel(finished.stats.fallback_reason)}）。`;
    if (fallbackNoticeRequestId !== finished.request_id) {
      fallbackNoticeRequestId = finished.request_id;
      showNotice('已回退引擎', fallback, '', 'info');
    }
  }
  void fallback;
  lastAiNote.textContent = parts.join(' · ');
  lastAiNote.hidden = false;
}

function clearAiForNewTurn(): void {
  aiThinking = null;
  aiRequestId = null;
  cancelPending = false;
}

function stopAiClock(): void {
  if (aiClockTimer !== null) window.clearInterval(aiClockTimer);
  aiClockTimer = null;
  aiClockStartedAt = null;
}

function startAiClock(): void {
  if (aiClockTimer !== null) return;
  aiClockStartedAt = performance.now();
  aiClockTimer = window.setInterval(() => {
    if (aiClockStartedAt === null || !lastState || lastState.phase !== 'ai_thinking') {
      stopAiClock();
      return;
    }
    if (searchCard.hidden || aiThinking || cancelPending) return;
    searchTimer.textContent = formatMs(performance.now() - aiClockStartedAt);
  }, 100);
}

function onStateEvent(state: StateSnapshot): void {
  resetHint();
  if (!noticeCard.hidden && noticeCard.dataset.kind === 'info') clearNotice();
  const previousSession = previousState?.session;
  previousState = lastState;
  lastState = state;
  busyMove = null;
  if (previousSession !== undefined && previousSession !== state.session) {
    aiLastFinished = null;
  }
  if (state.phase === 'human_turn' || state.phase === 'game_over' || state.phase === 'waiting') {
    aiPaused = false;
    aiPausedReason = null;
    aiPauseMessage = '';
    aiRequestPending = false;
    clearAiForNewTurn();
  } else if (state.phase === 'ai_thinking') {
    if (state.active_request_id) aiRequestId = state.active_request_id;
    if (aiThinking && state.active_request_id && aiThinking.request_id !== state.active_request_id) aiThinking = null;
    cancelPending = false;
    startAiClock();
  } else if (state.phase === 'ai_turn') {
    aiThinking = null;
    cancelPending = false;
    stopAiClock();
  }
  if (state.phase !== 'ai_thinking') stopAiClock();
  if (appPhase === 'error' || disconnected) return;
  renderDetails(state);
  renderBoardView(true);
  renderLastAi(state);
  if (appPhase === 'ready') {
    applyStatus(liveStatus(state));
    void maybeDriveAi(state);
  } else {
    updateSearchCardVisibility();
  }
}

function maybeDriveAi(state: StateSnapshot): void {
  if (appPhase !== 'ready' || !hello || !lastState) return;
  if (busyNewGame || undoInFlight || state.phase !== 'ai_turn' || aiPaused || aiRequestPending) return;
  if (state.active_request_id) return;
  void requestAiNow();
}

async function requestAiNow(): Promise<void> {
  if (!hello || !lastState || appPhase !== 'ready' || aiRequestPending) return;
  if (lastState.phase !== 'ai_turn') return;
  aiRequestPending = true;
  aiPaused = false;
  aiPausedReason = null;
  aiPauseMessage = '';
  applyControls();
  renderSearchCard();
  try {
    const rid = await client.requestAi();
    aiRequestId = rid;
    if (lastState && (lastState.phase as string) === 'ai_thinking') {
      if (!aiThinking) aiThinking = null;
      refreshReadyStatus();
    }
  } catch (err) {
    aiPaused = true;
    aiPausedReason = 'error';
    const info = describeError(err);
    aiPauseMessage = info.message;
    showUiError(info);
    announce(info.message, true);
    if (lastState && (lastState.phase as string) === 'ai_thinking') scheduleReconcileFor(aiRequestId ?? lastState.active_request_id ?? null);
  } finally {
    aiRequestPending = false;
    applyControls();
    renderSearchCard();
    if (lastState && appPhase === 'ready') {
      refreshReadyStatus();
    }
  }
}

function scheduleReconcileFor(requestId: number | null): void {
  window.setTimeout(() => {
    if (appPhase !== 'ready' || !lastState || lastState.phase !== 'ai_thinking') return;
    const active = lastState.active_request_id ?? null;
    if (requestId !== null && active !== null && active !== requestId) return;
    void reconcileState();
  }, 450);
}

async function reconcileState(): Promise<void> {
  try {
    await client.getState();
  } catch {
    /* a stale-reconcile failure must not crash the UI; the transport error path handles disconnects */
  }
}

function updateSearchCardVisibility(): void {
  const state = lastState;
  const visible = !!state && appPhase === 'ready' && (
    state.phase === 'ai_thinking'
    || (state.phase === 'ai_turn' && (aiPaused || aiRequestPending))
  );
  searchCard.hidden = !visible;
  if (!visible) return;
}

function renderSearchCard(): void {
  updateSearchCardVisibility();
  if (searchCard.hidden || !lastState) {
    searchDetails.open = false;
    searchDetails.hidden = true;
    searchDetailsBody.replaceChildren();
    syncDetailsVisibility();
    return;
  }
  const state = lastState;
  const thinking = aiThinking;
  const showPaused = state.phase === 'ai_turn' && aiPaused;
  let title = '正在启动 AI 思考…';
  if (state.phase === 'ai_thinking') title = cancelPending ? '正在取消思考…' : 'AI 正在思考';
  else if (showPaused) title = aiPausedReason === 'cancelled' ? 'AI 思考已取消' : 'AI 暂时无法完成思考';
  searchTitle.textContent = title;
  searchTimer.textContent = cancelPending
    ? ''
    : thinking
      ? formatMs(thinking.elapsed_ms ?? thinking.stats?.elapsed_ms)
      : (state.phase === 'ai_thinking' && aiClockStartedAt !== null ? formatMs(performance.now() - aiClockStartedAt) : '');
  const engineId = thinking?.stats.engine_id ?? hello?.default_game?.search?.engine_id ?? hello?.engines[0]?.engine_id;
  const engine = engineDisplay(engineId);
  let sub = `第 ${state.move_count + 1} 手 · ${sideName(state.side_to_move)} · ${engine}`;
  if (showPaused) {
    sub = aiPausedReason === 'cancelled'
      ? 'AI 尚未落子。可以让 AI 继续走，或悔棋撤回你的上一手。'
      : (aiPauseMessage || 'AI 尚未落子。可以重试，或悔棋撤回上一手。');
  } else if (state.phase === 'ai_turn') {
    sub = aiRequestPending ? '正在请求 AI 思考…' : sub;
  }
  searchSub.textContent = sub;
  const stats = supports('search_stats') && thinking ? thinking.stats : null;
  const items = stats ? searchStatItems(stats, { depthSemantics: depthSemanticsFor(stats), detail: false }) : [];
  fillStats(searchStats, items);
  const canShowCandidates = supports('thinking_candidates') && !!thinking && Array.isArray(thinking.candidates) && thinking.candidates.length > 0;
  const visibleCandidates = canShowCandidates && thinking ? thinking.candidates.slice(0, 5) : [];
  fillCandidates(candidateList, visibleCandidates.map(candidateSummaryText));
  const detailLines = searchDetailLines(stats, visibleCandidates);
  fillDetailLines(searchDetailsBody, detailLines);
  searchDetails.hidden = detailLines.length === 0;
  if (searchDetails.hidden) searchDetails.open = false;
  cancelButton.hidden = state.phase !== 'ai_thinking';
  cancelButton.disabled = cancelPending;
  cancelButton.textContent = cancelPending ? '正在取消…' : '取消思考';
  resumeAiButton.hidden = !(state.phase === 'ai_turn' && aiPaused);
  resumeAiButton.disabled = aiRequestPending;
  resumeAiButton.textContent = aiPausedReason === 'error' ? '重试思考' : '让 AI 继续走';
  syncDetailsVisibility();
}

function resetHint(): void {
  hintRequestPending = false;
  hintRequestId = null;
  hintThinking = null;
  hintResult = null;
  hintError = null;
  hintCancelPending = false;
}

function renderHintCard(): void {
  const active = hintRequestPending || hintRequestId !== null || hintThinking !== null
    || hintResult !== null || hintError !== null || hintCancelPending;
  const visible = active && appPhase === 'ready' && !!lastState;
  hintCard.hidden = !visible;
  if (!visible) {
    hintDetails.open = false;
    hintDetails.hidden = true;
    hintDetailsBody.replaceChildren();
    syncDetailsVisibility();
    return;
  }
  const state = lastState;
  const thinking = hintThinking;
  const result = hintResult;
  if (result) {
    const best = result.best;
    hintTitle.textContent = best ? `建议 ${coordLabel(best)}` : '提示';
    hintMeta.textContent = '';
    hintSub.textContent = best
      ? `引擎建议落在 ${coordLabel(best)}。提示不会自动落子，也不会改变对局版本。`
      : '引擎已完成搜索，但没有给出有效落点。';
    const resultStats = supports('search_stats') ? result.stats : null;
    fillStats(hintStats, resultStats ? searchStatItems(resultStats, { depthSemantics: depthSemanticsFor(resultStats), detail: false }) : []);
    const candidates = Array.isArray(result.candidates) ? result.candidates.slice(0, 5) : [];
    fillCandidates(hintCandidates, candidates.map(candidateSummaryText));
    const detailLines = searchDetailLines(resultStats, candidates, result.stop_reason);
    fillDetailLines(hintDetailsBody, detailLines);
    hintDetails.hidden = detailLines.length === 0;
    if (hintDetails.hidden) hintDetails.open = false;
    hintApplyButton.hidden = false;
    hintApplyButton.disabled = !best || !state || state.phase !== 'human_turn' || busyMove !== null || undoInFlight;
    hintIgnoreButton.hidden = false;
    hintIgnoreButton.textContent = '忽略';
    hintCancelButton.hidden = true;
    syncDetailsVisibility();
    return;
  }
  if (hintError) {
    hintTitle.textContent = '提示暂时不可用';
    hintMeta.textContent = '';
    hintSub.textContent = hintError;
    fillStats(hintStats, []);
    fillCandidates(hintCandidates, []);
    fillDetailLines(hintDetailsBody, []);
    hintDetails.hidden = true;
    hintDetails.open = false;
    hintApplyButton.hidden = true;
    hintIgnoreButton.hidden = false;
    hintIgnoreButton.textContent = '关闭';
    hintCancelButton.hidden = true;
    syncDetailsVisibility();
    return;
  }
  hintTitle.textContent = hintCancelPending ? '正在取消提示…' : '正在计算提示…';
  hintMeta.textContent = thinking ? formatMs(thinking.elapsed_ms ?? thinking.stats?.elapsed_ms) : '';
  hintSub.textContent = '提示只给出建议，不会自动落子，也不会改变对局版本。';
  const hintStatSource = thinking && supports('search_stats') ? thinking.stats : null;
  fillStats(hintStats, hintStatSource ? searchStatItems(hintStatSource, { depthSemantics: depthSemanticsFor(hintStatSource), detail: false }) : []);
  const candidates = thinking && supports('thinking_candidates') && Array.isArray(thinking.candidates) ? thinking.candidates.slice(0, 5) : [];
  fillCandidates(hintCandidates, candidates.map(candidateSummaryText));
  const detailLines = searchDetailLines(hintStatSource, candidates);
  fillDetailLines(hintDetailsBody, detailLines);
  hintDetails.hidden = detailLines.length === 0;
  if (hintDetails.hidden) hintDetails.open = false;
  hintApplyButton.hidden = true;
  hintIgnoreButton.hidden = true;
  hintCancelButton.hidden = false;
  hintCancelButton.disabled = hintCancelPending || !hintRequestId;
  hintCancelButton.textContent = hintCancelPending ? '正在取消…' : '取消提示';
  syncDetailsVisibility();
}

async function submitMove(x: number, y: number): Promise<void> {
  if (!lastState || !interactiveBoard()) return;
  const state = lastState;
  const size = state.geometry.size;
  if (x < 0 || y < 0 || x >= size || y >= size) return;
  if (state.cells[y * size + x] !== null) return;
  const key = `${x},${y}`;
  if (!legalSetOf(state).has(key) || forbiddenMapOf(state).has(key)) {
    announce('这个点不可落子。', true);
    return;
  }
  if (busyMove) return;
  busyMove = { x, y };
  applyControls();
  try {
    await client.makeMove(x, y);
  } catch (err) {
    const info = describeError(err);
    showUiError(info);
    announce(info.message, true);
    if (info.code === 'version_conflict' || info.code === 'game_over' || info.code === 'session_not_found') {
      await reconcileState();
    }
  } finally {
    busyMove = null;
    if (appPhase === 'ready' && lastState) {
      applyControls();
      renderBoardView(false);
      refreshReadyStatus();
    }
  }
}

async function cancelAi(): Promise<void> {
  if (!lastState || lastState.phase !== 'ai_thinking' || cancelPending) return;
  const rid = lastState.active_request_id ?? aiRequestId ?? undefined;
  cancelPending = true;
  aiPaused = true;
  aiPausedReason = 'cancelled';
  applyControls();
  refreshReadyStatus();
  renderSearchCard();
  try {
    const res = await client.cancel(rid);
    if (!res || res.cancelled !== true) {
      cancelPending = false;
      aiPaused = false;
      aiPausedReason = null;
      applyControls();
      refreshReadyStatus();
      renderSearchCard();
    }
  } catch (err) {
    cancelPending = false;
    aiPaused = true;
    aiPausedReason = 'error';
    const info = describeError(err);
    aiPauseMessage = info.message;
    showUiError(info);
    applyControls();
    refreshReadyStatus();
    renderSearchCard();
  }
}

async function requestHintNow(): Promise<void> {
  if (!hello || !lastState || appPhase !== 'ready' || !supports('hint')) return;
  if (lastState.phase !== 'human_turn' || hintRequestPending || hintRequestId !== null || hintThinking || hintCancelPending) return;
  hintResult = null;
  hintError = null;
  hintThinking = null;
  hintCancelPending = false;
  hintRequestPending = true;
  hintRequestId = null;
  applyControls();
  renderHintCard();
  renderBoardView(false);
  try {
    const rid = await client.requestHint();
    if (hintRequestPending && hintRequestId === null) hintRequestId = rid;
  } catch (err) {
    const info = describeError(err);
    hintRequestPending = false;
    hintRequestId = null;
    hintError = info.message;
    showUiError(info);
    announce(info.message, true);
  } finally {
    hintRequestPending = false;
    applyControls();
    renderHintCard();
    if (lastState && appPhase === 'ready') renderBoardView(false);
  }
}

function handleHintThinking(payload: ThinkingPayload): void {
  if (!hintRequestPending && hintRequestId === null) return;
  if (hintRequestId !== null && payload.request_id !== hintRequestId) return;
  if (lastState && lastState.phase !== 'human_turn') return;
  hintRequestId = payload.request_id;
  hintThinking = payload;
  renderHintCard();
}

function handleHintFinished(payload: SearchFinishedPayload): void {
  if (!hintRequestPending && hintRequestId === null && !hintCancelPending) return;
  if (hintRequestId !== null && payload.request_id !== hintRequestId) return;
  hintRequestPending = false;
  hintRequestId = null;
  hintThinking = null;
  hintCancelPending = false;
  if (payload.outcome === 'completed') {
    if (payload.best) {
      hintResult = payload;
      hintError = null;
      announce(`提示建议 ${coordLabel(payload.best)}。`);
    } else {
      hintResult = null;
      hintError = '引擎已完成搜索，但没有给出有效落点。';
    }
  } else if (payload.outcome === 'cancelled') {
    hintResult = null;
    hintError = null;
    if (payload.cancel_cause === 'user') announce('已取消提示。');
  } else {
    hintResult = null;
    const info = describeError(payload.error ?? { code: 'engine_failed', message: 'hint search failed', retryable: false });
    hintError = info.message;
    showUiError(info);
    announce(info.message, true);
  }
  applyControls();
  renderHintCard();
  if (lastState && appPhase === 'ready') renderBoardView(false);
}

async function cancelHint(): Promise<void> {
  if (hintRequestId === null || hintCancelPending) return;
  const rid = hintRequestId;
  hintCancelPending = true;
  applyControls();
  renderHintCard();
  try {
    const res = await client.cancel(rid);
    if (!res || res.cancelled !== true) {
      hintCancelPending = false;
      applyControls();
      renderHintCard();
    }
  } catch (err) {
    hintCancelPending = false;
    showUiError(describeError(err));
    applyControls();
    renderHintCard();
  }
}

function ignoreHint(): void {
  if (!hintResult && !hintError) return;
  resetHint();
  applyControls();
  renderHintCard();
  if (lastState && appPhase === 'ready') renderBoardView(false);
  announce('已关闭提示。');
}

async function applyHintMove(): Promise<void> {
  const point = hintResult?.best;
  if (!point || !lastState || !interactiveBoard() || lastState.phase !== 'human_turn') return;
  const state = lastState;
  const key = `${point.x},${point.y}`;
  const index = point.y * state.geometry.size + point.x;
  const legal = point.x >= 0 && point.y >= 0 && point.x < state.geometry.size && point.y < state.geometry.size
    && state.cells[index] === null && legalSetOf(state).has(key) && !forbiddenMapOf(state).has(key);
  if (!legal) {
    announce('提示落点已不可用。', true);
    resetHint();
    applyControls();
    renderHintCard();
    renderBoardView(false);
    return;
  }
  resetHint();
  applyControls();
  renderHintCard();
  renderBoardView(false);
  await submitMove(point.x, point.y);
}

async function resumeAi(): Promise<void> {
  if (!lastState || lastState.phase !== 'ai_turn' || aiRequestPending) return;
  aiPaused = false;
  aiPausedReason = null;
  aiPauseMessage = '';
  applyControls();
  refreshReadyStatus();
  renderSearchCard();
  await requestAiNow();
}

async function undoMove(): Promise<void> {
  if (!lastState || appPhase !== 'ready' || undoInFlight || busyNewGame || busyMove || cancelPending || !supports('undo')) return;
  if (!lastState.move_history.some((m) => m.source === 'human')) {
    announce('还没有你的落子可以悔棋。', true);
    return;
  }
  const wasThinking = lastState.phase === 'ai_thinking';
  if (wasThinking) {
    aiPaused = true;
    aiPausedReason = 'cancelled';
  }
  undoInFlight = true;
  cancelPending = false;
  applyControls();
  try {
    await client.undo();
    aiThinking = null;
    aiRequestId = null;
    aiRequestPending = false;
    aiLastFinished = null;
    const after = lastState;
    const count = after?.move_count ?? 0;
    const title = wasThinking ? '已取消 AI 思考并悔棋' : '已悔棋';
    const message = after?.phase === 'game_over' ? '对局继续。' : `回到第 ${count} 手后。`;
    showNotice(title, message, '', 'info');
    announce(`${title}${message}`);
  } catch (err) {
    const info = describeError(err);
    showUiError(info);
    if (info.code === 'version_conflict' || info.code === 'session_not_found') await reconcileState();
  } finally {
    undoInFlight = false;
    if (lastState && appPhase === 'ready') {
      renderDetails(lastState);
      renderBoardView(false);
      applyStatus(liveStatus(lastState));
      void maybeDriveAi(lastState);
    } else {
      applyControls();
    }
  }
}

// ---------------- settings dialog ----------------
function setSettingsMessage(text: string, visible = true): void {
  settingsMessage.textContent = text;
  settingsMessage.hidden = !visible;
}

function populateHelloOptions(data: HelloResponseData): void {
  settingsRule.replaceChildren();
  for (const rule of data.rules) {
    const opt = document.createElement('option');
    opt.value = rule.rule_id;
    opt.textContent = `${rule.display_name} v${rule.rule_version}`;
    settingsRule.append(opt);
  }
  settingsDifficulty.replaceChildren();
  const difficulties = data.difficulties ?? [];
  for (const diff of difficulties) {
    const opt = document.createElement('option');
    opt.value = diff.difficulty_id;
    opt.textContent = difficultyLabel(diff.difficulty_id, diff);
    opt.title = diff.description ?? '';
    settingsDifficulty.append(opt);
  }
  if (difficulties.length === 0) {
    const opt = document.createElement('option');
    opt.value = '';
    opt.textContent = '（引擎未上报难度）';
    settingsDifficulty.append(opt);
  }
}

function updateAdvancedHints(): void {
  if (!hello || !settingsDraft) return;
  const local = settingsDraft.humanSide === 'local';
  settingsDifficulty.disabled = local;
  settingsDifficultyField.dataset.disabled = local ? 'true' : 'false';
  const base = difficultySearchBase(hello, settingsDraft.difficulty);
  for (const key of SEARCH_OVERRIDE_KEYS) {
    const input = overrideInputs[key];
    const bounds = searchLimits(hello, key) ?? (() => {
      const raw = (hello?.limits as unknown as Record<string, unknown> | undefined)?.[key];
      return isRecord(raw) && typeof raw.min === 'number' && typeof raw.max === 'number' ? { min: raw.min, max: raw.max } : null;
    })();
    const baseValue = base[key];
    input.min = bounds ? String(bounds.min) : '';
    input.max = bounds ? String(bounds.max) : '';
    input.placeholder = typeof baseValue === 'number' ? String(baseValue) : '';
    input.disabled = local;
    if (bounds) {
      const baseText = typeof baseValue === 'number' ? `当前难度默认 ${formatInt(baseValue)} · ` : '';
      overrideHints[key].textContent = local ? '双人对弈不使用' : `${baseText}范围 ${formatInt(bounds.min)}–${formatInt(bounds.max)}`;
    } else {
      overrideHints[key].textContent = local ? '双人对弈不使用' : '上限由服务端校验';
    }
  }
}

function fieldInputMarkup(field: RuleFieldDef, value: unknown): HTMLElement {
  const label = document.createElement('label');
  label.className = 'field';
  const title = document.createElement('span');
  title.className = 'field-label';
  title.textContent = field.label;
  label.append(title);
  if (field.kind === 'boolean') {
    const input = document.createElement('input');
    input.type = 'checkbox';
    input.className = 'checkbox';
    input.checked = typeof value === 'boolean' ? value : Boolean(field.defaultValue);
    input.dataset.ruleField = field.name;
    input.addEventListener('change', () => {
      if (settingsDraft) settingsDraft.ruleConfig[field.name] = input.checked;
      setSettingsMessage('', false);
    });
    const row = document.createElement('span');
    row.className = 'checkbox-row';
    row.append(input);
    const text = document.createElement('span');
    text.textContent = input.checked ? '开启' : '关闭';
    input.addEventListener('change', () => { text.textContent = input.checked ? '开启' : '关闭'; });
    row.append(text);
    label.append(row);
    ruleFieldElements.set(field.name, input);
  } else if (field.kind === 'enum') {
    const select = document.createElement('select');
    select.className = 'input';
    select.dataset.ruleField = field.name;
    for (const option of field.options ?? []) {
      const opt = document.createElement('option');
      opt.value = option;
      opt.textContent = ruleFieldValueLabel(field, option);
      select.append(opt);
    }
    select.value = String(value ?? field.defaultValue ?? field.options?.[0] ?? '');
    select.addEventListener('change', () => {
      if (settingsDraft) settingsDraft.ruleConfig[field.name] = select.value;
      setSettingsMessage('', false);
    });
    label.append(select);
    ruleFieldElements.set(field.name, select);
  } else {
    const input = document.createElement('input');
    input.className = 'input';
    input.type = field.kind === 'string' ? 'text' : 'number';
    input.dataset.ruleField = field.name;
    if (field.min !== undefined) input.min = String(field.min);
    if (field.max !== undefined) input.max = String(field.max);
    input.value = value === undefined || value === null ? '' : String(value);
    input.addEventListener('input', () => {
      if (!settingsDraft) return;
      if (field.kind === 'string') settingsDraft.ruleConfig[field.name] = input.value;
      else settingsDraft.ruleConfig[field.name] = input.value.trim() === '' ? Number.NaN : Number(input.value);
      setSettingsMessage('', false);
    });
    label.append(input);
    ruleFieldElements.set(field.name, input);
  }
  return label;
}

function renderRuleFields(): void {
  if (!hello || !settingsDraft) return;
  const rule = findRule(hello, settingsDraft.ruleId);
  ruleFields.replaceChildren();
  ruleFieldElements = new Map();
  ruleSummary.textContent = rule ? `棋盘与基础规则：${ruleFixedSummary(rule)}` : '规则不可用';
  if (!rule) return;
  const fields = configurableRuleFields(rule);
  if (fields.length === 0) {
    const note = document.createElement('p');
    note.className = 'field-hint';
    note.textContent = '该规则没有可在新对局中调整的字段。';
    ruleFields.append(note);
    return;
  }
  const grid = document.createElement('div');
  grid.className = 'field-grid';
  for (const field of fields) {
    grid.append(fieldInputMarkup(field, settingsDraft.ruleConfig[field.name]));
  }
  ruleFields.append(grid);
}

function syncSettingsForm(): void {
  if (!hello || !settingsDraft) return;
  setSettingsMessage('', false);
  settingsRule.value = settingsDraft.ruleId;
  settingsSide.value = settingsDraft.humanSide;
  settingsDifficulty.value = settingsDraft.difficulty ?? hello.difficulties?.[0]?.difficulty_id ?? '';
  for (const key of SEARCH_OVERRIDE_KEYS) {
    const value = settingsDraft.overrides[key];
    overrideInputs[key].value = typeof value === 'number' && Number.isFinite(value) ? String(value) : '';
  }
  renderRuleFields();
  updateAdvancedHints();
}

function collectSettingsForm(): GameSettings | null {
  if (!hello || !settingsDraft) return null;
  const rule = findRule(hello, settingsRule.value);
  if (!rule) return null;
  const ruleConfig: Record<string, unknown> = {
    ...rule.default_config,
    ...settingsDraft.ruleConfig,
  };
  for (const field of configurableRuleFields(rule)) {
    const input = ruleFieldElements.get(field.name);
    if (!input) continue;
    if (field.kind === 'boolean') ruleConfig[field.name] = (input as HTMLInputElement).checked;
    else if (field.kind === 'enum') ruleConfig[field.name] = input.value;
    else if (field.kind === 'string') ruleConfig[field.name] = input.value;
    else ruleConfig[field.name] = input.value.trim() === '' ? Number.NaN : Number(input.value);
  }
  const overrides: GameSettings['overrides'] = {};
  if (settingsSide.value !== 'local') {
    for (const key of SEARCH_OVERRIDE_KEYS) {
      const raw = overrideInputs[key].value.trim();
      if (raw !== '') overrides[key] = Number(raw);
    }
  }
  const settings: GameSettings = {
    ruleId: settingsRule.value,
    ruleConfig,
    humanSide: settingsSide.value === 'white' || settingsSide.value === 'local' ? settingsSide.value : 'black',
    difficulty: settingsDifficulty.value || null,
    overrides,
  };
  settingsDraft = settings;
  return settings;
}

function markSettingsErrors(errors: SettingsError[]): void {
  for (const input of overrideInputs ? Object.values(overrideInputs) : []) input.removeAttribute('aria-invalid');
  for (const input of ruleFieldElements.values()) input.removeAttribute('aria-invalid');
  for (const error of errors) {
    if (error.field.startsWith('search.')) {
      const key = error.field.slice('search.'.length) as SearchOverrideKey;
      if (overrideInputs[key]) overrideInputs[key].setAttribute('aria-invalid', 'true');
    } else if (error.field.startsWith('rule_config.')) {
      const name = error.field.slice('rule_config.'.length);
      ruleFieldElements.get(name)?.setAttribute('aria-invalid', 'true');
    }
  }
}

function openSettings(): void {
  if (!hello || appPhase === 'error' || disconnected) return;
  settingsDraft = activeSettings ? cloneSettings(activeSettings) : settingsFromGameSpec(hello, hello.default_game);
  syncSettingsForm();
  if (!settingsDialog.open) settingsDialog.showModal();
}

function closeSettings(): void {
  if (settingsDialog.open) settingsDialog.close();
  setSettingsMessage('', false);
  settingsDraft = null;
}

function askConfirm(text: string): Promise<boolean> {
  if (confirmDialog.open) return Promise.resolve(false);
  confirmText.textContent = text;
  return new Promise<boolean>((resolve) => {
    confirmResolve = resolve;
    confirmDialog.showModal();
  });
}

function finishConfirm(ok: boolean): void {
  if (confirmDialog.open) confirmDialog.close();
  const resolve = confirmResolve;
  confirmResolve = null;
  resolve?.(ok);
}

function needsNewGameConfirm(): boolean {
  return !!lastState && lastState.move_count > 0 && lastState.phase !== 'game_over';
}

async function cacheCurrentRecord(): Promise<void> {
  if (!hello || !lastState || !client.supports('record') || lastState.move_count === 0) return;
  try {
    const record = await client.getRecord() as GameRecord | null;
    if (record && Array.isArray(record.moves) && record.moves.length > 0) {
      previousRecord = record;
    }
  } catch {
    /* record caching is best-effort; never block starting a new game */
  }
}
let previousRecord: GameRecord | null = null;

function recordBoardSize(record: GameRecord | null): number {
  if (lastState) return lastState.geometry.size;
  const configured = record?.rule_config?.board_size;
  return typeof configured === 'number' && Number.isFinite(configured) ? configured : 15;
}

function appendDetailText(parent: HTMLElement, tag: 'p' | 'h4', text: string): HTMLElement {
  const node = document.createElement(tag);
  node.textContent = text;
  parent.append(node);
  return node;
}

function renderReviewMoveList(): void {
  reviewMoves.replaceChildren();
  reviewMoveButtons = [];
  const record = reviewRecord;
  if (!record || !Array.isArray(record.moves) || record.moves.length === 0) {
    updateReviewMoveHighlight();
    return;
  }
  record.moves.forEach((move, index) => {
    const li = document.createElement('li');
    const button = document.createElement('button');
    button.type = 'button';
    button.className = 'move-button';
    const ply = typeof move.ply === 'number' ? move.ply : index + 1;
    button.dataset.testid = `review-move-${ply}`;
    button.dataset.step = String(index + 1);
    const main = document.createElement('span');
    main.textContent = `#${ply} ${move.color === 'black' ? '黑' : '白'} ${coordLabel(move)}`;
    const meta = document.createElement('span');
    meta.className = 'move-meta';
    const visitsCount = Array.isArray(move.visits) ? move.visits.length : 0;
    meta.textContent = move.source === 'ai' ? `AI${visitsCount > 0 ? ` · ${visitsCount} 候选` : ''}` : '人类';
    button.append(main, meta);
    button.addEventListener('click', () => setReviewStep(index + 1));
    li.append(button);
    reviewMoves.append(li);
    reviewMoveButtons.push(button);
  });
  updateReviewMoveHighlight();
}

function updateReviewMoveHighlight(): void {
  for (let i = 0; i < reviewMoveButtons.length; i += 1) {
    const button = reviewMoveButtons[i];
    if (!button) continue;
    if (i + 1 === reviewStepValue) button.setAttribute('aria-current', 'step');
    else button.removeAttribute('aria-current');
  }
}

function renderReviewDetail(): void {
  reviewDetail.replaceChildren();
  const record = reviewRecord;
  const step = reviewStepValue;
  if (!record || !Array.isArray(record.moves) || record.moves.length === 0) {
    appendDetailText(reviewDetail, 'p', '还没有可复盘的棋局数据。');
    return;
  }
  if (step <= 0) {
    appendDetailText(reviewDetail, 'p', '使用 ◀ / ▶ 或点击棋谱查看每一手。');
    return;
  }
  const move = record.moves[step - 1];
  if (!move) return;
  const ply = typeof move.ply === 'number' ? move.ply : step;
  appendDetailText(reviewDetail, 'h4', `#${ply} ${move.color === 'black' ? '黑' : '白'} ${coordLabel(move)}`);
  const facts: string[] = [`落子方：${move.source === 'ai' ? 'AI' : '人类'}`];
  if (typeof move.simulations === 'number') facts.push(`${formatInt(move.simulations)} 次模拟`);
  if (typeof move.elapsed_ms === 'number') facts.push(formatMs(move.elapsed_ms));
  if (typeof move.root_value === 'number') facts.push(`Q ${formatQ(move.root_value)}`);
  appendDetailText(reviewDetail, 'p', facts.join(' · '));

  if (Array.isArray(move.visits) && move.visits.length > 0) {
    appendDetailText(reviewDetail, 'h4', '引擎录制候选（visits）');
    const candidates = candidatesFromVisits(move.visits, recordBoardSize(record));
    const list = document.createElement('ul');
    for (const candidate of candidates.slice(0, 10)) {
      const li = document.createElement('li');
      li.textContent = `${coordLabel(candidate)} · ${formatInt(candidate.visits)} 次访问`;
      list.append(li);
    }
    if (candidates.length > 10) {
      const li = document.createElement('li');
      li.textContent = `… 其余 ${candidates.length - 10} 条`;
      list.append(li);
    }
    reviewDetail.append(list);
  } else if (move.source === 'human') {
    appendDetailText(reviewDetail, 'p', '人类落子没有引擎搜索记录。');
  } else {
    appendDetailText(reviewDetail, 'p', '该手没有录制引擎搜索 trace。');
  }

  const stat = record.search_stats?.find((entry) => entry.ply === ply);
  if (stat) {
    appendDetailText(reviewDetail, 'h4', '引擎搜索统计');
    const items = searchStatItems(stat.stats, { depthSemantics: depthSemanticsFor(stat.stats) });
    if (items.length > 0) {
      const list = document.createElement('ul');
      for (const item of items) {
        const li = document.createElement('li');
        li.textContent = `${item.label}：${item.value}`;
        list.append(li);
      }
      reviewDetail.append(list);
    }
    const identity = [stat.stats.engine_id, stat.stats.evaluator_id, stat.stats.model_id].filter((x): x is string => typeof x === 'string' && x.length > 0);
    if (identity.length > 0) appendDetailText(reviewDetail, 'p', `身份：${identity.join(' / ')}`);
    if (stat.stats.fallback_used) {
      appendDetailText(reviewDetail, 'p', `已回退引擎：${fallbackReasonLabel(stat.stats.fallback_reason)}`);
    }
  }
}

function renderReview(): void {
  if (!reviewRecord) {
    reviewStep.textContent = '第 0 / 0 手';
    reviewSummary.textContent = '还没有可复盘的棋局。';
    reviewFirst.disabled = true;
    reviewPrev.disabled = true;
    reviewNext.disabled = true;
    reviewLast.disabled = true;
    reviewRenderer.setView(null, { animate: false });
    renderReviewDetail();
    return;
  }
  const total = Array.isArray(reviewRecord.moves) ? reviewRecord.moves.length : 0;
  const step = Math.min(total, Math.max(0, Math.floor(reviewStepValue)));
  reviewStepValue = step;
  reviewRecordBoardSize = recordBoardSize(reviewRecord);
  const view = buildReplayView(reviewRecord, step, reviewRecordBoardSize);
  reviewRenderer.setView(view, { animate: false });
  reviewCanvas.setAttribute(
    'aria-label',
    `复盘棋盘，${reviewRecordBoardSize}×${reviewRecordBoardSize}，第 ${step} 手，共 ${total} 手`,
  );
  reviewStep.textContent = `第 ${step} / ${total} 手`;
  reviewFirst.disabled = step <= 0;
  reviewPrev.disabled = step <= 0;
  reviewNext.disabled = step >= total;
  reviewLast.disabled = step >= total;
  const summary = reviewRecord.result ? resultSummary(reviewRecord.result) : '对局进行中 · 已录制数据';
  reviewSummary.textContent = `${reviewShowingPrevious ? '上一局' : '本局'} · ${summary} · 共 ${total} 手`;
  reviewToggleSource.textContent = reviewShowingPrevious ? '查看本局' : '查看上一局';
  reviewToggleSource.disabled = !reviewHasPrevious;
  updateReviewMoveHighlight();
  renderReviewDetail();
  reviewRenderer.draw();
}

function setReviewStep(step: number): void {
  if (!reviewRecord) return;
  const total = reviewRecord.moves.length;
  reviewStepValue = Math.min(total, Math.max(0, Math.floor(step)));
  renderReview();
}

function toggleReviewSource(): void {
  if (!reviewHasPrevious || !currentRecord || !previousRecord) return;
  reviewShowingPrevious = !reviewShowingPrevious;
  reviewRecord = reviewShowingPrevious ? previousRecord : currentRecord;
  reviewRecordBoardSize = recordBoardSize(reviewRecord);
  reviewStepValue = reviewRecord?.moves.length ?? 0;
  renderReviewMoveList();
  renderReview();
}

function closeReview(): void {
  if (reviewDialog.open) reviewDialog.close();
}

async function openReview(): Promise<void> {
  if (!hello || appPhase !== 'ready' || !supports('record') || reviewDialog.open) return;
  try {
    const raw = await client.getRecord();
    if (!isRecord(raw) || !Array.isArray(raw.moves)) throw new Error('get_record returned no record');
    const record = raw as unknown as GameRecord;
    currentRecord = record;
    const previousUsable = !!previousRecord
      && Array.isArray(previousRecord.moves) && previousRecord.moves.length > 0
      && (previousRecord.session !== record.session || record.moves.length === 0);
    reviewHasPrevious = previousUsable;
    reviewSourceRow.hidden = !reviewHasPrevious;
    if (record.moves.length === 0 && previousUsable && previousRecord) {
      reviewShowingPrevious = true;
      reviewRecord = previousRecord;
    } else {
      reviewShowingPrevious = false;
      reviewRecord = record;
    }
    reviewRecordBoardSize = recordBoardSize(reviewRecord);
    reviewStepValue = reviewRecord?.moves.length ?? 0;
    const analysisAvailable = hello.feature_flags?.analysis === true || supports('analyze');
    reviewAnalysisNote.textContent = analysisAvailable
      ? 'P3a 复盘仅回放已记录的棋局数据，不提供实时分析。'
      : '实时分析未启用（analyze 不支持）；复盘仅回放已记录的棋局数据。';
    renderReviewMoveList();
    renderReview();
    reviewDialog.showModal();
    requestAnimationFrame(() => reviewRenderer.draw());
  } catch (err) {
    showUiError(describeError(err));
  }
}

function resolveGameSettings(settings: GameSettings): { game: GameSpec | null; errors: SettingsError[] } {
  if (!hello) return { game: null, errors: [{ field: 'hello', message: '尚未连接引擎。' }] };
  return buildGameSpec(hello, settings);
}

async function startNewGame(settings: GameSettings, fromSettings: boolean): Promise<boolean> {
  if (!hello) return false;
  const { game, errors } = resolveGameSettings(settings);
  if (!game || errors.length > 0) {
    markSettingsErrors(errors);
    const message = errors.map((e) => e.message).join(' ');
    if (fromSettings && settingsDialog.open) setSettingsMessage(message, true);
    else showNotice('设置无效', message, '', 'error');
    return false;
  }
  if (!fromSettings) {
    const confirmed = !needsNewGameConfirm() || await askConfirm(
      lastState?.phase === 'game_over'
        ? '开始新对局？上一局仍可在本局结束后通过“复盘”查看。'
        : `当前对局已进行 ${lastState?.move_count ?? 0} 手，开始新对局会取消尚未完成的搜索并结束当前对局。`,
    );
    if (!confirmed) return false;
  }
  await cacheCurrentRecord();
  busyNewGame = true;
  applyControls();
  applyStatus({
    state: 'preparing',
    title: '正在开始新对局…',
    sub: '正在请求新的棋局。',
    badge: '准备中',
    hint: '',
    showBoard: lastState !== null,
    showPlaceholder: lastState === null,
    showReload: false,
    showLock: false,
  });
  try {
    await client.newGame(game);
    const state = client.state ?? lastState;
    if (!state) throw new Error('new_game returned no state');
    activeSettings = cloneSettings(settings);
    aiThinking = null;
    aiRequestPending = false;
    aiPaused = false;
    aiPausedReason = null;
    aiPauseMessage = '';
    aiLastFinished = null;
    aiRequestId = null;
    cancelPending = false;
    resetHint();
    busyMove = null;
    undoInFlight = false;
    lastAiNote.hidden = true;
    busyNewGame = false;
    lastState = state;
    renderDetails(state);
    renderBoardView(false);
    applyStatus(liveStatus(state));
    void maybeDriveAi(state);
    if (fromSettings) closeSettings();
    announce('新对局已开始。');
    return true;
  } catch (err) {
    busyNewGame = false;
    const info = describeError(err);
    if (fromSettings && settingsDialog.open) setSettingsMessage(info.message, true);
    else showNotice(info.title, info.message, info.detail, 'error');
    if (lastState) {
      applyStatus(liveStatus(lastState));
      renderDetails(lastState);
      renderBoardView(false);
      void maybeDriveAi(lastState);
    } else {
      applyStatus(failureView(err));
    }
    return false;
  } finally {
    busyNewGame = false;
    applyControls();
  }
}

async function applySettings(): Promise<void> {
  if (!hello) return;
  const settings = collectSettingsForm();
  if (!settings) {
    setSettingsMessage('规则不可用，请重新打开设置。', true);
    return;
  }
  const { errors } = resolveGameSettings(settings);
  if (errors.length > 0) {
    markSettingsErrors(errors);
    setSettingsMessage(errors.map((e) => e.message).join(' '), true);
    return;
  }
  setSettingsMessage('', false);
  const confirmed = !needsNewGameConfirm() || await askConfirm(
    `当前对局已进行 ${lastState?.move_count ?? 0} 手，开始新对局会取消尚未完成的搜索并结束当前对局。`,
  );
  if (!confirmed) return;
  await startNewGame(settings, true);
}

async function newGameFromButton(): Promise<void> {
  if (!hello) return;
  const settings = activeSettings ?? settingsFromGameSpec(hello, hello.default_game);
  await startNewGame(settings, false);
}

void openSettingsButton;
void newGameFromButton;
void applySettings;

// ---------------- transport / protocol ----------------
const bootstrapToken = consumeGatewayTokenFromLocation(window.location, window.history);
const transport = new WebSocketTransport({ token: bootstrapToken });
let bootstrapTokenValue: string | null = bootstrapToken;
bootstrapTokenValue = null;

const diagnostics: unknown[] = [];
const client = new GameClient({
  transport,
  clientInfo: CLIENT_INFO,
  capabilities: DEFAULT_CAPABILITIES,
  schema: PROTOCOL_SCHEMA,
  requestTimeoutMs: 15000,
  stateSyncTimeoutMs: 6000,
  onDiagnostic: (record) => {
    diagnostics.push(record);
    if (diagnostics.length > 200) diagnostics.shift();
  },
});

void bootstrapTokenValue;
void diagnostics;

client.onEvent('state', (payload) => {
  onStateEvent(payload as StateSnapshot);
});
client.onEvent('thinking', (payload) => {
  const p = payload as ThinkingPayload;
  if (p.purpose === 'hint') {
    handleHintThinking(p);
    return;
  }
  if (p.purpose !== 'ai_move') return;
  const state = lastState;
  if (!state || state.phase !== 'ai_thinking') return;
  if (!client.supports('thinking_candidates') && !client.supports('search_stats')) return;
  if (state.active_request_id && state.active_request_id !== p.request_id) return;
  aiRequestId = p.request_id;
  aiThinking = p;
  renderSearchCard();
  renderBoardView(false);
});
client.onEvent('search_finished', (payload) => {
  const p = payload as SearchFinishedPayload;
  if (p.purpose === 'hint') {
    handleHintFinished(p);
    return;
  }
  if (p.purpose !== 'ai_move') return;
  aiRequestPending = false;
  cancelPending = false;
  if (p.outcome === 'completed') {
    aiLastFinished = p;
    aiPaused = false;
    aiPausedReason = null;
    aiThinking = null;
    renderBoardView(false);
    renderSearchCard();
    applyControls();
    if (lastState && appPhase === 'ready') refreshReadyStatus();
    return;
  }
  aiThinking = null;
  if (p.outcome === 'cancelled') {
    if (p.cancel_cause === 'user' || p.cancel_cause === 'shutdown') {
      aiPaused = true;
      aiPausedReason = 'cancelled';
    }
  } else {
    aiPaused = true;
    aiPausedReason = 'error';
    const info = describeError(p.error ?? { code: 'engine_failed', message: 'search failed', retryable: false });
    aiPauseMessage = info.message;
    showUiError(info);
    announce(info.message, true);
    scheduleReconcileFor(p.request_id);
  }
  aiRequestId = null;
  renderBoardView(false);
  renderSearchCard();
  applyControls();
  if (lastState && appPhase === 'ready') refreshReadyStatus();
});
client.onEvent('error', (payload) => {
  const info = describeError(payload);
  showUiError(info);
});
client.onEvent('protocol_violation', (payload) => {
  const record = isRecord(payload) ? payload : {};
  showNotice('协议校验失败', typeof record.message === 'string' ? record.message : '收到无法校验的消息。', 'protocol_violation', 'error');
});
client.onEvent('closed', () => {
  if (disconnected) return;
  disconnected = true;
  aiPaused = true;
  aiRequestPending = false;
  cancelPending = false;
  aiThinking = null;
  stopAiClock();
  resetHint();
  if (settingsDialog.open) settingsDialog.close();
  if (reviewDialog.open) reviewDialog.close();
  if (confirmDialog.open) finishConfirm(false);
  applyStatus(failureView({ code: 'transport_closed', message: 'connection closed', retryable: true }));
  applyControls();
  announce('连接已断开。当前对局无法恢复。', true);
});

// ---------------- event wiring ----------------
reloadButton.addEventListener('click', () => window.location.reload());
reconnectButton.addEventListener('click', () => window.location.reload());
noticeClose.addEventListener('click', clearNotice);
openSettingsButton.addEventListener('click', openSettings);
openReviewButton.addEventListener('click', () => { void openReview(); });
newGameButton.addEventListener('click', () => { void newGameFromButton(); });
cancelButton.addEventListener('click', () => { void cancelAi(); });
resumeAiButton.addEventListener('click', () => { void resumeAi(); });
hintButton.addEventListener('click', () => { void requestHintNow(); });
hintApplyButton.addEventListener('click', () => { void applyHintMove(); });
hintIgnoreButton.addEventListener('click', ignoreHint);
hintCancelButton.addEventListener('click', () => { void cancelHint(); });
settingsClose.addEventListener('click', closeSettings);
settingsCancel.addEventListener('click', closeSettings);
settingsApply.addEventListener('click', () => { void applySettings(); });
reviewClose.addEventListener('click', closeReview);
reviewFirst.addEventListener('click', () => setReviewStep(0));
reviewPrev.addEventListener('click', () => setReviewStep(reviewStepValue - 1));
reviewNext.addEventListener('click', () => setReviewStep(reviewStepValue + 1));
reviewLast.addEventListener('click', () => {
  if (reviewRecord) setReviewStep(reviewRecord.moves.length);
});
reviewToggleSource.addEventListener('click', toggleReviewSource);
reviewDialog.addEventListener('close', () => {
  reviewRecord = null;
  currentRecord = null;
  reviewShowingPrevious = false;
  reviewHasPrevious = false;
  reviewMoveButtons = [];
  if (!openReviewButton.hidden && !openReviewButton.disabled) openReviewButton.focus();
});
reviewDialog.addEventListener('keydown', (event) => {
  if (!reviewDialog.open) return;
  if (event.key === 'ArrowLeft') {
    event.preventDefault();
    setReviewStep(reviewStepValue - 1);
  } else if (event.key === 'ArrowRight') {
    event.preventDefault();
    setReviewStep(reviewStepValue + 1);
  } else if (event.key === 'Home') {
    event.preventDefault();
    setReviewStep(0);
  } else if (event.key === 'End') {
    event.preventDefault();
    if (reviewRecord) setReviewStep(reviewRecord.moves.length);
  }
});
undoButton.addEventListener('click', () => { void undoMove(); });
hintButton.addEventListener('click', () => { /* enabled with hint milestone */ });

settingsRule.addEventListener('change', () => {
  if (!hello || !settingsDraft) return;
  const rule = findRule(hello, settingsRule.value);
  if (!rule) return;
  settingsDraft.ruleId = rule.rule_id;
  settingsDraft.ruleConfig = { ...rule.default_config };
  renderRuleFields();
  updateAdvancedHints();
  setSettingsMessage('', false);
});
settingsSide.addEventListener('change', () => {
  if (!settingsDraft) return;
  settingsDraft.humanSide = settingsSide.value === 'white' || settingsSide.value === 'local' ? settingsSide.value : 'black';
  updateAdvancedHints();
  setSettingsMessage('', false);
});
settingsDifficulty.addEventListener('change', () => {
  if (!settingsDraft) return;
  settingsDraft.difficulty = settingsDifficulty.value || null;
  updateAdvancedHints();
  setSettingsMessage('', false);
});
for (const key of SEARCH_OVERRIDE_KEYS) {
  overrideInputs[key].addEventListener('input', () => {
    if (!settingsDraft) return;
    const raw = overrideInputs[key].value.trim();
    if (raw === '') delete settingsDraft.overrides[key];
    else settingsDraft.overrides[key] = Number(raw);
    setSettingsMessage('', false);
  });
}
settingsDialog.addEventListener('close', () => {
  setSettingsMessage('', false);
  settingsDraft = null;
});
confirmAccept.addEventListener('click', () => finishConfirm(true));
confirmCancel.addEventListener('click', () => finishConfirm(false));
confirmDialog.addEventListener('cancel', (event) => {
  event.preventDefault();
  finishConfirm(false);
});
confirmDialog.addEventListener('close', () => {
  if (confirmResolve) {
    const resolve = confirmResolve;
    confirmResolve = null;
    resolve(false);
  }
});
document.addEventListener('keydown', (event) => {
  if (event.defaultPrevented) return;
  const anyDialogOpen = settingsDialog.open || confirmDialog.open || !!document.querySelector('dialog[open]');
  if (anyDialogOpen) return;
  const target = event.target as HTMLElement | null;
  const tag = target?.tagName?.toLowerCase() ?? '';
  if (tag === 'input' || tag === 'select' || tag === 'textarea') return;
  const key = event.key.toLowerCase();
  if (event.key === 'Escape') {
    if (lastState?.phase === 'ai_thinking') {
      event.preventDefault();
      void cancelAi();
    } else if (hintRequestId !== null && !hintCancelPending) {
      event.preventDefault();
      void cancelHint();
    }
    return;
  }
  if (key === 'u') {
    if (!undoButton.disabled) {
      event.preventDefault();
      void undoMove();
    }
  } else if (key === 'h') {
    if (!hintButton.disabled) {
      event.preventDefault();
      void requestHintNow();
    }
  }
});

// ---------------- boot ----------------
function buildDefaultGame(data: HelloResponseData): GameSpec {
  const dg = data.default_game;
  if (dg && typeof dg.rule_id === 'string' && dg.rule_config && dg.players) {
    return { ...dg, rule_config: { ...dg.rule_config } };
  }
  const rule = data.rules[0];
  if (!rule) throw new Error('hello did not include a rule');
  const difficulty = data.difficulties?.[0]?.difficulty_id;
  const settings: GameSettings = {
    ruleId: rule.rule_id,
    ruleConfig: { ...rule.default_config },
    humanSide: 'black',
    difficulty: difficulty ?? null,
    overrides: {},
  };
  const { game } = buildGameSpec(data, settings);
  if (!game) throw new Error('could not build default game');
  return game;
}

export async function start(): Promise<void> {
  applyStatus({
    state: 'connecting',
    title: '正在连接本机引擎…',
    sub: '请通过本地启动器打开界面。',
    badge: '连接中',
    hint: STORAGE_HINT,
    showBoard: false,
    showPlaceholder: true,
    showReload: false,
    showLock: false,
  });
  try {
    const data = await client.connect();
    hello = data;
    renderHello(data);
    populateHelloOptions(data);
    openSettingsButton.disabled = false;
    applyStatus({
      state: 'preparing',
      title: '正在准备棋盘…',
      sub: '已连接本机引擎，正在请求默认对局。',
      badge: '准备中',
      hint: `协议 ${data.protocol_version}`,
      showBoard: false,
      showPlaceholder: true,
      showReload: false,
      showLock: false,
    });
    busyNewGame = true;
    const game = buildDefaultGame(data);
    await client.newGame(game);
    const state = client.state ?? lastState;
    if (!state) throw new Error('new_game returned no state');
    busyNewGame = false;
    activeSettings = settingsFromGameSpec(data, game);
    lastState = state;
    renderDetails(state);
    renderBoardView(false);
    applyStatus(liveStatus(state));
    void maybeDriveAi(state);
  } catch (err) {
    busyNewGame = false;
    applyStatus(failureView(err));
  } finally {
    busyNewGame = false;
    applyControls();
  }
}
