// five P3a M0-M2 entry point:
//   hello -> auto new_game (hello.default_game) -> actual state -> page shell + Canvas board shell.
// M3/M4 replace/expand the board rendering and add gameplay controls; this stage deliberately has
// no local rules, no optimistic moves, no fake board data, and no AI driver yet.

import './styles/app.css';
import { DEFAULT_CAPABILITIES, GameClient, ProtocolError } from './protocol/client.ts';
import { PROTOCOL_SCHEMA } from './protocol/generated/protocol-schema.generated.ts';
import { PROTOCOL_MANIFEST } from './protocol/generated/protocol-manifest.generated.ts';
import type { GameSpec, HelloResponseData, StateSnapshot } from './protocol/generated/protocol-v1.ts';
import { consumeGatewayTokenFromLocation } from './transport/token.ts';
import { WebSocketTransport } from './transport/websocket.ts';
import { ThemeRegistry } from './theme/theme-registry.ts';
import { ThemeController } from './theme/theme-controller.ts';
import { themeToCanvasTheme } from './theme/canvas-theme.ts';
import { resolveBrandGlyph } from './theme/brand-mark.ts';
import { resolveComponentFontFamily } from './theme/font-role.ts';
import type { ThemeV1 } from './theme/contract.ts';
import { BoardRenderer } from './render/board-renderer.ts';
import { baseViewFromState } from './render/board-model.ts';

const CLIENT_INFO = { name: 'five-web', version: '0.3.0-m0m2' };

function getEl<T extends HTMLElement>(testId: string, root: ParentNode = document): T {
  const el = root.querySelector<T>(`[data-testid="${testId}"]`);
  if (!el) throw new Error(`missing UI element: data-testid=${testId}`);
  return el;
}

const app = getEl<HTMLDivElement>('app');
const statusEl = getEl<HTMLElement>('status');
const statusTitle = getEl<HTMLElement>('status-title');
const statusSub = getEl<HTMLElement>('status-sub');
const statusBadge = getEl<HTMLElement>('status-badge');
const statusHint = getEl<HTMLElement>('status-hint');
const placeholder = getEl<HTMLElement>('board-placeholder');
const placeholderText = getEl<HTMLElement>('placeholder-text');
const reloadButton = getEl<HTMLButtonElement>('reload-button');
const boardFrame = getEl<HTMLElement>('board-frame');
const boardCanvas = getEl<HTMLCanvasElement>('board');
const serverInfo = getEl<HTMLElement>('server-info');
const brandMark = getEl<HTMLElement>('brand-mark');
const brandWord = getEl<HTMLElement>('brand-word');
const themeSwitcher = getEl<HTMLDivElement>('theme-switcher');
const currentThemeLabel = getEl<HTMLElement>('current-theme');
const ruleInfo = getEl<HTMLElement>('rule-info');
const geometryInfo = getEl<HTMLElement>('geometry-info');
const moveCount = getEl<HTMLElement>('move-count');
const playersInfo = getEl<HTMLElement>('players-info');
const engineInfo = getEl<HTMLElement>('engine-info');
const sessionInfo = getEl<HTMLElement>('session-info');
const versionPill = document.querySelector<HTMLElement>('.version-pill');
if (versionPill) versionPill.textContent = `M0–M2 · schema ${PROTOCOL_MANIFEST.revision}`;

// ---- theme registry + pre-paint persisted theme ----
const themeRegistry = new ThemeRegistry();
const themeController = new ThemeController(themeRegistry);
const boardRenderer = new BoardRenderer(boardCanvas, themeToCanvasTheme(themeController.current));
boardRenderer.start();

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
}

themeController.onChange(syncThemeUi);
syncThemeUi(themeController.current);

// Keep the gateway token in memory only; consumed from the URL fragment by the transport layer.
let bootstrapToken = consumeGatewayTokenFromLocation(window.location, window.history);
const transport = new WebSocketTransport({ token: bootstrapToken });
bootstrapToken = null;

const diagnostics: unknown[] = [];
const client = new GameClient({
  transport,
  clientInfo: CLIENT_INFO,
  capabilities: DEFAULT_CAPABILITIES,
  schema: PROTOCOL_SCHEMA,
  requestTimeoutMs: 12000,
  stateSyncTimeoutMs: 6000,
  onDiagnostic: (record) => {
    diagnostics.push(record);
    if (diagnostics.length > 200) diagnostics.shift();
  },
});

let lastState: StateSnapshot | null = null;
let ready = false;

reloadButton.addEventListener('click', () => window.location.reload());

function playerLabel(player: { type?: string; difficulty?: string } | undefined): string {
  if (!player) return '—';
  const type = typeof player.type === 'string' ? player.type : '—';
  if (type === 'human') return '人类';
  if (type === 'ai') return player.difficulty ? `AI(${player.difficulty})` : 'AI';
  return type;
}

function resultText(result: StateSnapshot['result']): string {
  if (!result) return '对局已结束。';
  const rec = result as unknown as Record<string, unknown>;
  const parts: string[] = [];
  if (typeof rec.winner === 'string') {
    parts.push(rec.winner === 'black' ? '黑方胜' : rec.winner === 'white' ? '白方胜' : rec.winner === 'draw' ? '和棋' : rec.winner);
  }
  if (typeof rec.reason_text === 'string' && rec.reason_text.length > 0) parts.push(rec.reason_text);
  else if (typeof rec.reason === 'string') parts.push(rec.reason);
  return parts.length > 0 ? parts.join(' · ') : '对局已结束。';
}

function renderHello(hello: HelloResponseData): void {
  serverInfo.textContent = `${hello.server.name} ${hello.server.version}`;
  const engineId = hello.default_game?.search?.engine_id ?? hello.engines[0]?.engine_id ?? '—';
  const engine = hello.engines.find((e) => e.engine_id === engineId);
  const difficulty = hello.default_game?.search?.difficulty
    ?? hello.default_game?.players?.white?.difficulty
    ?? hello.difficulties?.[0]?.difficulty_id;
  engineInfo.textContent = [engineId, engine?.engine_version ? `v${engine.engine_version}` : null, difficulty ? `难度 ${difficulty}` : null]
    .filter((part): part is string => Boolean(part))
    .join(' · ');
}

function renderGameState(state: StateSnapshot): void {
  boardRenderer.setView(baseViewFromState(state), { animate: true });
  ruleInfo.textContent = `${state.rule_id} v${state.rule_version}`;
  geometryInfo.textContent = `${state.geometry.size} × ${state.geometry.size} · 连 ${state.geometry.win_length}`;
  moveCount.textContent = String(state.move_count);
  playersInfo.textContent = `黑 ${playerLabel(state.players?.black)} / 白 ${playerLabel(state.players?.white)}`;
  sessionInfo.textContent = `${state.session} · v${state.state_version}`;
  boardCanvas.setAttribute('aria-label', `五子棋棋盘，${state.geometry.size}×${state.geometry.size}，手数 ${state.move_count}`);
  app.dataset.session = state.session;
  app.dataset.stateVersion = String(state.state_version);
  app.dataset.moveCount = String(state.move_count);
}

interface StatusView {
  state: 'connecting' | 'preparing' | 'ready' | 'error';
  title: string;
  sub: string;
  badge: string;
  hint: string;
  showBoard: boolean;
  showReload: boolean;
}

function applyStatus(view: StatusView): void {
  app.dataset.appState = view.state;
  statusEl.dataset.state = view.state;
  statusTitle.textContent = view.title;
  statusSub.textContent = view.sub;
  statusBadge.textContent = view.badge;
  statusHint.textContent = view.hint;
  if (view.state === 'connecting') serverInfo.textContent = '正在连接…';
  if (view.state === 'error') serverInfo.textContent = '未连接';
  placeholderText.textContent = view.showBoard ? '' : view.title;
  placeholder.dataset.error = view.state === 'error' ? 'true' : 'false';
  reloadButton.hidden = !view.showReload;
  boardFrame.hidden = !view.showBoard;
  placeholder.hidden = view.showBoard;
  if (view.showBoard) requestAnimationFrame(() => boardRenderer.draw());
}

function readyView(state: StateSnapshot): StatusView {
  const phase = String(state.phase);
  const side = state.side_to_move === 'black' ? '黑方' : state.side_to_move === 'white' ? '白方' : String(state.side_to_move ?? '—');
  if (phase === 'human_turn') {
    return {
      state: 'ready',
      title: '轮到你落子',
      sub: `当前轮到${side}，等待落子。`,
      badge: '对局中',
      hint: 'M0–M2 棋盘壳，落子与 AI 驱动将在 M3–M4 接入',
      showBoard: true,
      showReload: false,
    };
  }
  if (phase === 'ai_turn' || phase === 'ai_thinking') {
    return {
      state: 'ready',
      title: '等待 AI',
      sub: '当前为 AI 回合（M0–M2 尚未接入自动驱动）。',
      badge: '对局中',
      hint: '当前阶段：' + phase,
      showBoard: true,
      showReload: false,
    };
  }
  if (phase === 'game_over') {
    return {
      state: 'ready',
      title: '对局结束',
      sub: resultText(state.result),
      badge: '已结束',
      hint: `会话 ${state.session}`,
      showBoard: true,
      showReload: false,
    };
  }
  if (phase === 'waiting') {
    return {
      state: 'ready',
      title: '等待开始',
      sub: '服务端尚未开始对局。',
      badge: '等待',
      hint: `会话 ${state.session}`,
      showBoard: true,
      showReload: false,
    };
  }
  return {
    state: 'ready',
    title: '对局进行中',
    sub: `当前阶段：${phase}`,
    badge: '对局中',
    hint: `会话 ${state.session}`,
    showBoard: true,
    showReload: false,
  };
}

function refreshReadyStatus(): void {
  if (ready && lastState) applyStatus(readyView(lastState));
}

function failureView(err: unknown): StatusView {
  const code = err instanceof ProtocolError ? err.code : (err instanceof Error ? err.name : 'unknown');
  if (err instanceof ProtocolError) {
    if (code === 'gateway_unavailable') {
      return {
        state: 'error',
        title: '无法连接本机引擎',
        sub: '授权失败或引擎尚未就绪。请从本地启动器（npm run local）打开界面；若仍失败，请重新启动启动器。',
        badge: '连接失败',
        hint: '本机连接 · 127.0.0.1',
        showBoard: lastState !== null,
        showReload: lastState === null,
      };
    }
    if (code === 'unsupported') {
      return {
        state: 'error',
        title: '协议版本不兼容',
        sub: '客户端仅支持协议 v1（schema 1.0.1）。',
        badge: '连接失败',
        hint: '错误码：unsupported',
        showBoard: lastState !== null,
        showReload: lastState === null,
      };
    }
    if (code === 'protocol_violation') {
      return {
        state: 'error',
        title: '协议校验失败',
        sub: '收到不符合 canonical schema 1.0.1 的消息，详情已记录诊断。',
        badge: '连接失败',
        hint: '错误码：protocol_violation',
        showBoard: lastState !== null,
        showReload: lastState === null,
      };
    }
    if (code === 'transport_closed') {
      return {
        state: 'error',
        title: '连接已断开',
        sub: '本机引擎连接已关闭；对局不可继续，请重新加载页面或重启本地启动器。',
        badge: '已断开',
        hint: '错误码：transport_closed',
        showBoard: lastState !== null,
        showReload: false,
      };
    }
    return {
      state: 'error',
      title: '对局初始化失败',
      sub: '请查看本地启动器窗口的日志后重试。',
      badge: '连接失败',
      hint: `错误码：${code}`,
      showBoard: lastState !== null,
      showReload: lastState === null,
    };
  }
  return {
    state: 'error',
    title: '对局初始化失败',
    sub: '请查看本地启动器窗口的日志后重试。',
    badge: '连接失败',
    hint: `错误：${code}`,
    showBoard: lastState !== null,
    showReload: lastState === null,
  };
}

function buildDefaultGame(hello: HelloResponseData): GameSpec {
  const dg = hello.default_game;
  if (dg && typeof dg.rule_id === 'string' && dg.rule_config && dg.players) {
    return { ...dg, rule_config: { ...dg.rule_config } };
  }
  const rule = hello.rules[0];
  if (!rule) {
    throw new ProtocolError({ code: 'invalid_hello', message: 'hello did not include a rule', retryable: false });
  }
  const difficulty = hello.difficulties?.[0]?.difficulty_id;
  return {
    rule_id: rule.rule_id,
    rule_version: rule.rule_version,
    rule_config: { ...(rule.default_config ?? {}) },
    players: {
      black: { type: 'human' },
      white: { type: 'ai', ...(difficulty ? { difficulty } : {}) },
    },
    first_player: 'black',
  };
}

client.onEvent('state', (payload) => {
  lastState = payload as StateSnapshot;
  renderGameState(lastState);
  refreshReadyStatus();
});

client.onEvent('closed', () => {
  if (ready) {
    ready = false;
    applyStatus(failureView(new ProtocolError({ code: 'transport_closed', message: 'connection closed', retryable: true })));
  }
});

async function start(): Promise<void> {
  applyStatus({
    state: 'connecting',
    title: '正在连接本机引擎…',
    sub: '请从本地启动器打开界面。',
    badge: '连接中',
    hint: '本机连接 · 127.0.0.1',
    showBoard: false,
    showReload: false,
  });
  try {
    const hello = await client.connect();
    renderHello(hello);
    applyStatus({
      state: 'preparing',
      title: '正在准备棋盘…',
      sub: '已连接本机引擎，正在请求默认对局。',
      badge: '准备中',
      hint: `协议 ${hello.protocol_version}`,
      showBoard: false,
      showReload: false,
    });
    const data = await client.newGame(buildDefaultGame(hello));
    const state = data?.state ?? client.state;
    if (!state) {
      throw new ProtocolError({ code: 'invalid_response', message: 'new_game returned no state', retryable: false });
    }
    lastState = state;
    renderGameState(state);
    ready = true;
    applyStatus(readyView(state));
  } catch (err) {
    ready = false;
    applyStatus(failureView(err));
  }
}

void start();
