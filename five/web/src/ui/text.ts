// Localized, protocol-driven display text helpers. No rule evaluation lives here.

import type {
  Candidate,
  DifficultyInfo,
  GameResult,
  ModelInfo,
  PlayerSpec,
  SearchStats,
  StateSnapshot,
} from '../protocol/generated/protocol-v1.ts';

/** Display only the model/evaluator that this game's search config actually names. */
export function effectiveModelLabels(
  players: { black?: PlayerSpec; white?: PlayerSpec } | null | undefined,
  models: ReadonlyArray<ModelInfo> | null | undefined,
): string[] {
  const ids = new Set<string>();
  for (const player of [players?.black, players?.white]) {
    const search = player?.search;
    if (!search) continue;
    const id = typeof search.model_id === 'string' && search.model_id.trim()
      ? search.model_id.trim()
      : typeof search.evaluator_id === 'string' && search.evaluator_id.trim()
        ? search.evaluator_id.trim()
        : '';
    if (id) ids.add(id);
  }
  return [...ids].map((id) => {
    const info = (models ?? []).find((m) => m.model_id === id);
    if (!info) return id;
    const name = info.display_name?.trim() || info.model_id;
    return info.model_version ? `${name} v${info.model_version}` : name;
  });
}

export function columnLabel(x: number): string {
  if (!Number.isInteger(x) || x < 0) return '?';
  let n = x;
  let out = '';
  for (;;) {
    out = String.fromCharCode(65 + (n % 26)) + out;
    n = Math.floor(n / 26) - 1;
    if (n < 0) break;
  }
  return out;
}

export function coordLabel(coord: { x: number; y: number } | null | undefined): string {
  if (!coord || !Number.isInteger(coord.x) || !Number.isInteger(coord.y) || coord.x < 0 || coord.y < 0) return '—';
  return `${columnLabel(coord.x)}${coord.y + 1}`;
}

const KNOWN_DIFFICULTY: Readonly<Record<string, string>> = {
  easy: '入门',
  medium: '中级',
  hard: '高级',
};

export function difficultyLabel(id: string | null | undefined, info?: DifficultyInfo | null): string {
  if (!id) return '—';
  return KNOWN_DIFFICULTY[id] ?? info?.display_name ?? id;
}

export function playerLabel(player: PlayerSpec | null | undefined, difficulties: ReadonlyArray<DifficultyInfo> = []): string {
  if (!player) return '—';
  if (player.type === 'human') return '人类';
  if (player.type === 'ai') {
    const info = difficulties.find((d) => d.difficulty_id === player.difficulty);
    return player.difficulty ? `AI（${difficultyLabel(player.difficulty, info)}）` : 'AI';
  }
  return String((player as { type?: unknown }).type ?? '—');
}

const REASON_LABELS: Readonly<Record<string, string>> = {
  five: '五连',
  draw: '和棋',
  foul: '禁手',
  forbidden: '禁手',
  timeout: '超时',
  resign: '认输',
  full_board: '满盘和棋',
};

const DRAW_REASON_LABELS: Readonly<Record<string, string>> = {
  full_board: '满盘和棋',
};

export function winnerLabel(winner: string | null | undefined): string {
  if (winner === 'black') return '黑方';
  if (winner === 'white') return '白方';
  if (winner === 'draw') return '和棋';
  return winner ? String(winner) : '—';
}

export function resultTitle(result: GameResult | null | undefined): string {
  if (!result) return '对局结束';
  if (result.winner === 'draw') return '和棋';
  if (result.winner === 'black' || result.winner === 'white') return `${winnerLabel(result.winner)}获胜`;
  return '对局结束';
}

export function resultReason(result: GameResult | null | undefined): string {
  if (!result) return '对局已结束';
  if (result.winner === 'draw') {
    if (result.reason_text) return result.reason_text;
    if (result.draw_reason) return DRAW_REASON_LABELS[result.draw_reason] ?? result.draw_reason;
    return REASON_LABELS[result.reason] ?? (result.reason || '和棋');
  }
  if (result.reason_text) return result.reason_text;
  const base = REASON_LABELS[result.reason] ?? (result.reason || '对局结束');
  if (result.foul) {
    const foul = result.foul.reason_text || result.foul.reason_code;
    return `${base}：${foul}`;
  }
  return base;
}

export function resultSummary(result: GameResult | null | undefined): string {
  if (!result) return '对局已结束';
  const title = resultTitle(result);
  const reason = resultReason(result);
  return title === reason ? title : `${title} · ${reason}`;
}

export function stopReasonLabel(reason: string | null | undefined): string {
  switch (reason) {
    case 'terminal': return '已到终局';
    case 'max_simulations': return '达到模拟上限';
    case 'time_limit': return '达到时间上限';
    case 'max_depth': return '达到深度上限';
    case 'cancelled': return '已取消';
    case 'deadline': return '达到截止时间';
    default: return reason ?? '—';
  }
}

export function fallbackReasonLabel(reason: string | null | undefined): string {
  switch (reason) {
    case 'model_not_found': return '模型不存在';
    case 'model_unavailable': return '模型不可用';
    case 'evaluator_unavailable': return '评估器不可用';
    case 'evaluator_incompatible': return '评估器不兼容';
    case 'evaluator_not_used': return '当前引擎不使用评估器';
    default: return reason ?? '未知原因';
  }
}

export type DepthSemantics = 'upper_bound' | 'exact' | 'not_applicable' | string | undefined;

export function depthLabel(semantics: DepthSemantics): string {
  if (semantics === 'upper_bound') return '搜索深度（上限）';
  if (semantics === 'exact') return '搜索深度';
  return '深度';
}

export function formatInt(value: number | null | undefined): string {
  if (typeof value !== 'number' || !Number.isFinite(value)) return '—';
  try { return new Intl.NumberFormat('zh-CN').format(value); } catch { return String(value); }
}

export function formatMs(value: number | null | undefined): string {
  if (typeof value !== 'number' || !Number.isFinite(value)) return '—';
  if (value < 1000) return `${Math.round(value)} ms`;
  return `${(value / 1000).toFixed(2)} s`;
}

export function formatQ(value: number | null | undefined): string {
  if (typeof value !== 'number' || !Number.isFinite(value)) return '—';
  return value.toFixed(3);
}

export interface StatItem {
  key: string;
  label: string;
  value: string;
}

export interface SearchStatsContext {
  depthSemantics?: DepthSemantics;
  /** false = standard thinking view (time/simulations/depth/nps only). */
  detail?: boolean;
}

export function searchStatItems(stats: SearchStats | null | undefined, ctx: SearchStatsContext = {}): StatItem[] {
  if (!stats) return [];
  const items: StatItem[] = [];
  if (typeof stats.elapsed_ms === 'number') items.push({ key: 'elapsed', label: '用时', value: formatMs(stats.elapsed_ms) });
  if (typeof stats.simulations === 'number') items.push({ key: 'simulations', label: '模拟', value: formatInt(stats.simulations) });
  if (typeof stats.depth === 'number') items.push({ key: 'depth', label: depthLabel(ctx.depthSemantics), value: formatInt(stats.depth) });
  if (typeof stats.nps === 'number') items.push({ key: 'nps', label: 'NPS', value: formatInt(stats.nps) });
  if (ctx.detail !== false) {
    if (typeof stats.threads_effective === 'number') items.push({ key: 'threads', label: '线程', value: String(stats.threads_effective) });
    if (typeof stats.evaluations === 'number') items.push({ key: 'evaluations', label: '评估', value: formatInt(stats.evaluations) });
  }
  return items;
}

export function candidateSummaryText(candidate: Candidate): string {
  const coord = coordLabel(candidate);
  if (typeof candidate.visits === 'number') return `${coord} · ${formatInt(candidate.visits)} 次访问`;
  return coord;
}

export function candidateText(candidate: Candidate): string {
  const coord = coordLabel(candidate);
  const parts = [coord];
  if (typeof candidate.visits === 'number') parts.push(`${formatInt(candidate.visits)} 次访问`);
  if (typeof candidate.q === 'number') parts.push(`Q ${formatQ(candidate.q)}`);
  if (typeof candidate.score === 'number') parts.push(`分数 ${formatQ(candidate.score)}`);
  return parts.join(' · ');
}

export interface UiError {
  code: string;
  title: string;
  message: string;
  detail: string;
  retryable: boolean;
}

interface ErrorLike {
  code?: unknown;
  message?: unknown;
  retryable?: unknown;
  details?: Record<string, unknown>;
  request_id?: unknown;
  state_version?: unknown;
}

function asErrorLike(err: unknown): ErrorLike {
  if (err && typeof err === 'object') return err as ErrorLike;
  return { message: String(err ?? '') };
}

function detailPart(details: Record<string, unknown> | undefined, key: string): string | undefined {
  const value = details?.[key];
  if (typeof value === 'string' && value.length > 0) return value;
  if (typeof value === 'number') return String(value);
  return undefined;
}

export function describeError(err: unknown): UiError {
  const e = asErrorLike(err);
  const code = typeof e.code === 'string' && e.code.length > 0 ? e.code : (err instanceof Error && err.name ? err.name : 'unknown');
  const details = e.details && typeof e.details === 'object' ? e.details : undefined;
  const detail = `错误码：${code}`;
  const retryable = e.retryable === true;
  const serverMessage = typeof e.message === 'string' ? e.message : '';
  let title = '操作失败';
  let message = serverMessage || `操作失败（${code}）。`;
  switch (code) {
    case 'gateway_unavailable':
      title = '无法连接本机引擎';
      message = '授权失败或引擎尚未就绪。请通过本地启动器打开界面；若仍失败，请重新启动启动器。';
      break;
    case 'transport_closed':
    case 'transport_error':
      title = '连接已断开';
      message = '与引擎的连接已关闭，请重新加载页面以重新连接。';
      break;
    case 'unsupported':
      title = '协议版本不兼容';
      message = '客户端仅支持协议 v1（schema 1.0.1）。';
      break;
    case 'protocol_violation':
      title = '协议校验失败';
      message = '收到不符合 canonical schema 1.0.1 的消息，详情已记录诊断。';
      break;
    case 'invalid_request': {
      const reason = detailPart(details, 'reason');
      const field = detailPart(details, 'field');
      const plyCount = detailPart(details, 'ply_count');
      if (reason === 'no_human_move') {
        message = '还没有你的落子可以悔棋。';
      } else if (plyCount) {
        message = `没有那么多步可以悔：当前历史共 ${plyCount} 手。`;
      } else if (field) {
        message = `请求无效：${field}。`;
      } else {
        message = serverMessage || '请求无效。';
      }
      title = '请求无效';
      break;
    }
    case 'invalid_config': {
      const field = detailPart(details, 'field');
      title = '配置无效';
      message = field ? `配置无效：${field}。请检查后重试。` : '配置无效，请检查后重试。';
      break;
    }
    case 'out_of_range': {
      const field = detailPart(details, 'field');
      title = '参数超出范围';
      message = field ? `参数超出允许范围（${field}）。上限请见该字段提示。` : '参数超出允许范围。';
      break;
    }
    case 'version_conflict':
      title = '局面已更新';
      message = '局面已更新，已为你同步到最新状态。';
      break;
    case 'illegal_move':
      title = '不能落子';
      message = '这个位置不能落子（已有棋子或不是合法落点）。';
      break;
    case 'not_your_turn':
      title = '还没轮到你';
      message = '还没轮到你落子。';
      break;
    case 'game_over':
      title = '对局已结束';
      message = '对局已经结束。';
      break;
    case 'search_in_progress':
      title = '已有搜索进行中';
      message = '已有搜索在进行中，请稍候或先取消。';
      break;
    case 'requires_new_game':
      title = '需要新对局';
      message = '规则设置会在新对局中生效。';
      break;
    case 'session_not_found':
      title = '对局已失效';
      message = '当前对局已失效，请开始新对局。';
      break;
    case 'engine_failed':
      title = '引擎错误';
      message = '引擎未能给出合法落子，请重试。';
      break;
    case 'internal':
      title = '引擎内部错误';
      message = '引擎内部错误，请重试。';
      break;
    case 'not_ready':
      title = '尚未就绪';
      message = '引擎尚未就绪，请稍后重试。';
      break;
    case 'client_timeout':
      title = '请求超时';
      message = '本机引擎响应超时，请重试。';
      break;
    case 'unknown_rule':
      title = '找不到规则';
      message = '找不到所选规则，请重新选择。';
      break;
    case 'unknown_engine':
      title = '找不到引擎';
      message = '找不到所选引擎。';
      break;
    case 'unknown_model':
      title = '找不到模型';
      message = '找不到所选模型。';
      break;
    default:
      break;
  }
  return { code, title, message, detail, retryable };
}

export function phaseLabel(phase: StateSnapshot['phase'] | string): string {
  switch (phase) {
    case 'human_turn': return '人类回合';
    case 'ai_turn': return '等待 AI';
    case 'ai_thinking': return 'AI 思考中';
    case 'game_over': return '对局结束';
    case 'waiting': return '等待开始';
    default: return String(phase);
  }
}
