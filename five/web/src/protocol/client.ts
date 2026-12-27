// five protocol v1 client (browser-safe, zero Node APIs).
// Ported from _team/reports/five-p2-frontend/client/protocol-client.mjs and typed against the
// generated protocol types (canonical schema 1.0.1).
// Boundaries: no rule logic, no local moves, state is the sole authority; only filters and
// command/response correlation live here.

import type {
  GameOverPayload,
  GameSpec,
  GetStateData,
  HelloResponseData,
  MoveMadePayload,
  NewGameData,
  SearchFinishedPayload,
  StateSnapshot,
  ThinkingPayload,
  UndoData,
} from './generated/protocol-v1.ts';
import { validate } from './validate-schema.ts';
import type { TransportErrorInfo, TransportPort, Unsubscribe } from '../transport/types.ts';

export const DEFAULT_EVENTS = new Set(['state', 'move_made', 'thinking', 'search_finished', 'game_over', 'error']);
export const DEFAULT_CAPABILITIES = [
  'thinking_candidates',
  'search_stats',
  'legal_moves',
  'winning_cells',
  'undo',
  'hint',
  'record',
  'set_options_search',
];

export interface DiagnosticRecord {
  kind: string;
  at: string;
  [key: string]: unknown;
}

export interface ProtocolClientInfo {
  name: string;
  version: string;
}

export interface ProtocolClientOptions {
  transport: TransportPort;
  clientInfo?: ProtocolClientInfo;
  capabilities?: string[];
  protocolVersion?: string;
  schema?: unknown | null;
  knownEvents?: Iterable<string>;
  requestTimeoutMs?: number;
  onDiagnostic?: ((record: DiagnosticRecord) => void) | null;
  stateSyncTimeoutMs?: number;
}

export interface RequestOptions {
  noSession?: boolean;
  session?: string;
  skipValidation?: boolean;
  timeoutMs?: number;
}

export class ProtocolError extends Error {
  readonly code: string;
  readonly retryable: boolean;
  readonly details?: Record<string, unknown>;
  readonly request_id?: number;
  readonly state_version?: number;
  readonly raw: Record<string, unknown>;

  constructor(error: Record<string, unknown> = {}) {
    const message = typeof error.message === 'string' && error.message.length > 0
      ? error.message
      : (typeof error.code === 'string' && error.code.length > 0 ? error.code : 'protocol_error');
    super(message);
    this.name = 'ProtocolError';
    this.code = typeof error.code === 'string' ? error.code : 'unknown';
    this.retryable = Boolean(error.retryable);
    this.details = isRecord(error.details) ? error.details : undefined;
    this.request_id = typeof error.request_id === 'number' ? error.request_id : undefined;
    this.state_version = typeof error.state_version === 'number' ? error.state_version : undefined;
    this.raw = error;
  }
}

type EventHandler = (payload: unknown, envelope: unknown) => void;

class ListenerMap {
  private readonly map = new Map<string, Set<EventHandler>>();

  on(name: string, handler: EventHandler): Unsubscribe {
    const set = this.map.get(name) ?? new Set<EventHandler>();
    set.add(handler);
    this.map.set(name, set);
    return () => {
      set.delete(handler);
    };
  }

  emit(name: string, ...args: unknown[]): void {
    for (const handler of [...(this.map.get(name) ?? [])]) {
      try {
        handler(args[0], args[1]);
      } catch {
        // A user listener failure must not break protocol dispatch.
      }
    }
  }
}

interface PendingRequest {
  name: string;
  resolve: (value: unknown) => void;
  reject: (reason: unknown) => void;
  timer: ReturnType<typeof setTimeout> | null;
}

interface Waiter {
  resolve: (payload: SearchFinishedPayload) => void;
  reject: (reason: unknown) => void;
  timer: ReturnType<typeof setTimeout> | null;
}

function isRecord(value: unknown): value is Record<string, unknown> {
  return value !== null && typeof value === 'object' && !Array.isArray(value);
}

function formatErrors(errors: unknown): string {
  if (!Array.isArray(errors)) return 'unknown schema error';
  const list = errors.filter(isRecord) as Array<Record<string, unknown>>;
  const e = list.find((x) => x.viaOneOfBranch === true) ?? list[0];
  return e ? `${String(e.path)} ${String(e.keyword)}: ${String(e.message)}` : 'unknown schema error';
}

function truncate(s: string, n = 240): string {
  return s.length > n ? `${s.slice(0, n)}…` : s;
}

export class ProtocolClient {
  protected readonly transport: TransportPort;
  protected readonly clientInfo: ProtocolClientInfo;
  protected readonly capabilities: string[];
  protected readonly protocolVersion: string;
  protected readonly schema: unknown | null;
  protected readonly knownEvents: Set<string>;
  protected readonly requestTimeoutMs: number;
  protected _diagnosticHandler: ((record: DiagnosticRecord) => void) | null;

  readonly diagnostics: DiagnosticRecord[] = [];
  readonly pending = new Map<number, PendingRequest>();
  hello: HelloResponseData | null = null;
  session: string | null = null;
  state: StateSnapshot | null = null;
  lastStateVersion: number | null = null;

  protected readonly _events = new ListenerMap();
  protected _connected = false;
  protected seq = 0;
  private readonly _off: Unsubscribe[] = [];

  constructor(options: ProtocolClientOptions) {
    if (!options.transport) throw new Error('transport required');
    this.transport = options.transport;
    this.clientInfo = options.clientInfo ?? { name: 'five-web', version: '0.3.0-m0m2' };
    this.capabilities = [...(options.capabilities ?? DEFAULT_CAPABILITIES)];
    this.protocolVersion = options.protocolVersion ?? '1.0';
    this.schema = options.schema ?? null;
    this.knownEvents = new Set(options.knownEvents ?? DEFAULT_EVENTS);
    this.requestTimeoutMs = options.requestTimeoutMs ?? 0;
    this._diagnosticHandler = options.onDiagnostic ?? null;
  }

  // ---- events / diagnostics ----
  onEvent(name: string, handler: EventHandler): Unsubscribe {
    return this._events.on(name, handler);
  }

  onDiagnostic(handler: (record: DiagnosticRecord) => void): Unsubscribe {
    this._diagnosticHandler = handler;
    return () => {
      if (this._diagnosticHandler === handler) this._diagnosticHandler = null;
    };
  }

  protected _diag(kind: string, detail: Record<string, unknown>): void {
    const rec: DiagnosticRecord = { kind, at: new Date().toISOString(), ...detail };
    this.diagnostics.push(rec);
    if (this.diagnostics.length > 1000) this.diagnostics.splice(0, 500);
    try { this._diagnosticHandler?.(rec); } catch { /* ignore */ }
  }

  protected _emitUser(name: string, payload: unknown, envelope: unknown): void {
    this._events.emit(name, payload, envelope);
  }

  // ---- connection lifecycle ----
  async connect(): Promise<HelloResponseData> {
    if (this._connected) throw new Error('already connected');
    this._off.push(this.transport.onMessage((raw) => this._handleRaw(raw)));
    this._off.push(this.transport.onClose((reason) => this._handleTransportClose(reason)));
    this._off.push(this.transport.onError((err) => this._diag('transport_error', { ...err })));
    try {
      await this.transport.connect();
    } catch {
      this._cleanupListeners();
      throw new ProtocolError({ code: 'gateway_unavailable', message: '无法连接本机引擎', retryable: true });
    }
    this._connected = true;
    try {
      const data = await this.request<HelloResponseData>('hello', {
        protocol_version: this.protocolVersion,
        client: this.clientInfo,
        capabilities: this.capabilities,
        accept_encodings: ['json'],
      }, { noSession: true });
      if (typeof data.protocol_version !== 'string' || !/^1(\.|$)/.test(data.protocol_version)) {
        throw new ProtocolError({
          code: 'unsupported',
          message: 'unsupported protocol version from server',
          retryable: false,
          details: { supported_versions: ['1.0'] },
        });
      }
      this.hello = data;
      if (data.session?.session_id) this.session = data.session.session_id;
      return data;
    } catch (err) {
      this._connected = false;
      this._cleanupListeners();
      try { this.transport.close('handshake failed'); } catch { /* ignore */ }
      throw err;
    }
  }

  close(reason = 'client closed'): void {
    this._handleTransportClose(reason);
    try { this.transport.close(reason); } catch { /* ignore */ }
  }

  protected _cleanupListeners(): void {
    while (this._off.length > 0) {
      const off = this._off.pop();
      try { off?.(); } catch { /* ignore */ }
    }
  }

  protected _handleTransportClose(reason: string): void {
    const hadActivity = this._connected || this.pending.size > 0;
    this._connected = false;
    for (const [id, p] of this.pending) {
      if (p.timer !== null) clearTimeout(p.timer);
      p.reject(new ProtocolError({ code: 'transport_closed', message: `transport closed: ${reason}`, retryable: true }));
      this.pending.delete(id);
    }
    if (hadActivity) this._emitUser('closed', { reason }, { kind: 'transport' });
  }

  supports(capability: string): boolean {
    return Array.isArray(this.hello?.capabilities) && this.hello.capabilities.includes(capability);
  }

  // ---- request/response ----
  request<T = unknown>(name: string, payload: Record<string, unknown>, opts: RequestOptions = {}): Promise<T> {
    if (!this._connected || this.transport.state !== 'open') {
      return Promise.reject(new ProtocolError({ code: 'transport_closed', message: 'transport not open', retryable: true }));
    }
    const id = ++this.seq;
    const env: Record<string, unknown> = { v: 1, kind: 'cmd', id, name, payload };
    const useSession = opts.noSession ? undefined : (opts.session !== undefined ? opts.session : this.session);
    if (useSession) env.session = useSession;
    if (this.schema !== null && !opts.skipValidation) {
      const res = validate(this.schema, env);
      if (!res.valid) {
        return Promise.reject(new ProtocolError({
          code: 'protocol_violation',
          message: `outbound ${name}: ${formatErrors(res.errors)}`,
          retryable: false,
        }));
      }
    }
    const timeoutMs = opts.timeoutMs ?? this.requestTimeoutMs;
    return new Promise<T>((resolve, reject) => {
      const pending: PendingRequest = {
        name,
        resolve: (value) => resolve(value as T),
        reject,
        timer: null,
      };
      if (timeoutMs > 0) {
        pending.timer = setTimeout(() => {
          if (!this.pending.has(id)) return;
          this.pending.delete(id);
          reject(new ProtocolError({ code: 'client_timeout', message: `request ${name}#${id} timed out after ${timeoutMs}ms`, retryable: true }));
        }, timeoutMs);
      }
      this.pending.set(id, pending);
      try {
        this.transport.send(JSON.stringify(env));
      } catch (err) {
        if (pending.timer !== null) clearTimeout(pending.timer);
        this.pending.delete(id);
        reject(new ProtocolError({ code: 'transport_error', message: err instanceof Error ? err.message : String(err), retryable: true }));
      }
    });
  }

  // ---- inbound ----
  protected _handleRaw(raw: string): void {
    let msg: unknown;
    try {
      msg = JSON.parse(raw);
    } catch (err) {
      const message = err instanceof Error ? err.message : String(err);
      this._diag('protocol_error', { code: 'parse_error', message, raw: truncate(String(raw)) });
      this._emitUser('protocol_error', { code: 'parse_error', message, raw: truncate(String(raw)) }, { kind: 'parse' });
      return;
    }
    if (!isRecord(msg)) {
      this._protocolViolation('envelope must be an object', msg);
      return;
    }

    const kind = msg.kind;
    const name = msg.name;
    const id = typeof msg.id === 'number' ? msg.id : undefined;

    // Unknown events are ignored and diagnosed (forward compatibility).
    if (kind === 'evt' && typeof name === 'string' && !this.knownEvents.has(name)) {
      this._diag('unknown_event', { name, session: msg.session });
      this._emitUser('ignored', { reason: 'unknown_event', name }, msg);
      return;
    }

    if (this.schema !== null) {
      const res = validate(this.schema, msg);
      if (!res.valid) {
        const payload = msg.payload;
        const errorRespForPending = kind === 'resp' && id !== undefined && this.pending.has(id)
          && isRecord(payload) && payload.ok === false && isRecord(payload.error)
          && typeof payload.error.code === 'string'
          && typeof payload.error.message === 'string'
          && typeof payload.error.retryable === 'boolean';
        if (errorRespForPending) {
          this._diag('response_schema_violation', { detail: `${String(kind)}/${String(name)}@${String(id)}: ${formatErrors(res.errors)}` });
        } else {
          const detail = `${String(kind ?? '?')}/${String(name ?? '?')}@${id ?? '-'}: ${formatErrors(res.errors)}`;
          if (kind === 'resp' && id !== undefined && this.pending.has(id)) {
            const p = this.pending.get(id);
            if (!p) return;
            if (p.timer !== null) clearTimeout(p.timer);
            this.pending.delete(id);
            p.reject(new ProtocolError({ code: 'protocol_violation', message: `inbound response: ${detail}`, retryable: false }));
            this._emitUser('protocol_error', { code: 'protocol_violation', message: detail }, msg);
          } else {
            this._protocolViolation(detail, msg);
          }
          return;
        }
      }
    }

    if (kind === 'resp') {
      if (id === undefined) {
        this._protocolViolation('response missing id', msg);
        return;
      }
      const p = this.pending.get(id);
      if (!p) {
        this._diag('unmatched_response', { id, name });
        return;
      }
      if (p.timer !== null) clearTimeout(p.timer);
      this.pending.delete(id);
      const payload = msg.payload;
      if (isRecord(payload) && payload.ok === true) {
        p.resolve(payload.data);
      } else {
        const err = isRecord(payload) && isRecord(payload.error)
          ? payload.error
          : { code: 'invalid_response', message: 'missing error payload' };
        p.reject(new ProtocolError(err));
      }
      return;
    }

    if (kind === 'evt') {
      if (typeof name !== 'string') {
        this._protocolViolation('event missing name', msg);
        return;
      }
      const deliver = this._handleEvent(name, msg.payload, msg);
      if (deliver !== false) this._emitUser(name, msg.payload, msg);
      return;
    }

    this._protocolViolation(`unexpected server message kind: ${String(kind)}`, msg);
  }

  protected _protocolViolation(message: string, msg: unknown): void {
    this._diag('protocol_violation', { message, messageRaw: msg });
    this._emitUser('protocol_violation', { message }, msg);
  }

  /** Subclasses may return false to filter out an event before user listeners see it. */
  protected _handleEvent(_name: string, _payload: unknown, _envelope: unknown): boolean {
    return true;
  }
}

interface ActiveSearch {
  purpose: string;
  baseVersion: number | null;
}

/**
 * Game-level consumer: session/state_version/request_id filtering and command helpers.
 * - state is the sole authority; stale session/version events are dropped.
 * - searches are correlated by server request_id; closed request ids are dropped.
 * - no local move application, rule evaluation, or AI inference.
 */
export class GameClient extends ProtocolClient {
  readonly activeSearches = new Map<number, ActiveSearch>();
  private readonly _closedSearches = new Set<number>();
  private readonly _closedOrder: number[] = [];
  private readonly _finishedSearches = new Map<number, SearchFinishedPayload>();
  private readonly _finishedOrder: number[] = [];
  private readonly _searchWaiters = new Map<number, Set<Waiter>>();
  private _lastGameOverVersion: number | null = null;
  private readonly stateSyncTimeoutMs: number;

  constructor(options: ProtocolClientOptions) {
    super(options);
    this.stateSyncTimeoutMs = options.stateSyncTimeoutMs ?? 1500;
  }

  private _closeSearch(requestId: number | null | undefined): void {
    if (requestId === null || requestId === undefined) return;
    if (!this._closedSearches.has(requestId)) {
      this._closedSearches.add(requestId);
      this._closedOrder.push(requestId);
      if (this._closedOrder.length > 256) {
        const old = this._closedOrder.shift();
        if (old !== undefined) this._closedSearches.delete(old);
      }
    }
    this.activeSearches.delete(requestId);
  }

  private _isSearchClosed(requestId: number): boolean {
    return this._closedSearches.has(requestId);
  }

  private _applyState(state: StateSnapshot, { fromResponse = false } = {}): boolean {
    if (!isRecord(state)) return false;
    const session = state.session;
    const version = state.state_version;
    if (!fromResponse) {
      if (this.session && session !== this.session) {
        this._diag('ignored_stale', { reason: 'session_mismatch', got: session, expected: this.session, state_version: version });
        return false;
      }
      if (this.lastStateVersion !== null && version <= this.lastStateVersion) {
        this._diag('ignored_stale', { reason: 'state_version_not_newer', got: version, last: this.lastStateVersion });
        return false;
      }
    }
    this.state = state;
    this.lastStateVersion = version;
    if (session) this.session = session;
    if (fromResponse) this._emitUser('state', state, { kind: 'resp-derived', name: 'state', session });
    return true;
  }

  protected override _handleEvent(name: string, payload: unknown, envelope: unknown): boolean {
    const env = isRecord(envelope) ? envelope : {};
    const p = isRecord(payload) ? payload : {};
    const evtSession = env.session ?? p.session;
    if (this.session && typeof evtSession === 'string' && evtSession !== this.session) {
      this._diag('ignored_stale', { reason: 'session_mismatch', event: name, got: evtSession, expected: this.session });
      return false;
    }
    switch (name) {
      case 'state':
        return this._applyState(payload as StateSnapshot);
      case 'move_made': {
        const evt = payload as MoveMadePayload;
        if (this.lastStateVersion !== null && evt.state_version <= this.lastStateVersion) {
          this._diag('ignored_stale', { reason: 'state_version_not_newer', event: name, got: evt.state_version, last: this.lastStateVersion });
          return false;
        }
        return true;
      }
      case 'game_over': {
        const evt = payload as GameOverPayload;
        if (this.lastStateVersion !== null && evt.state_version < this.lastStateVersion) {
          this._diag('ignored_stale', { reason: 'state_version_older', event: name, got: evt.state_version, last: this.lastStateVersion });
          return false;
        }
        if (this._lastGameOverVersion === evt.state_version) {
          this._diag('ignored_stale', { reason: 'duplicate_game_over', state_version: evt.state_version });
          return false;
        }
        this._lastGameOverVersion = evt.state_version;
        return true;
      }
      case 'thinking': {
        const evt = payload as ThinkingPayload;
        if (this._isSearchClosed(evt.request_id)) {
          this._diag('ignored_stale', { reason: 'search_closed', event: name, request_id: evt.request_id });
          return false;
        }
        return true;
      }
      case 'search_finished': {
        const evt = payload as SearchFinishedPayload;
        if (this._isSearchClosed(evt.request_id)) {
          this._diag('ignored_stale', { reason: 'search_closed', event: name, request_id: evt.request_id });
          return false;
        }
        this._closeSearch(evt.request_id);
        this._rememberFinished(evt.request_id, evt);
        this._resolveSearchWaiters(evt.request_id, evt);
        return true;
      }
      case 'error':
        return true;
      default:
        return true;
    }
  }

  private _rememberFinished(requestId: number, payload: SearchFinishedPayload): void {
    this._finishedSearches.set(requestId, payload);
    this._finishedOrder.push(requestId);
    if (this._finishedOrder.length > 128) {
      const old = this._finishedOrder.shift();
      if (old !== undefined) this._finishedSearches.delete(old);
    }
  }

  private _resolveSearchWaiters(requestId: number, payload: SearchFinishedPayload): void {
    const waiters = this._searchWaiters.get(requestId);
    if (!waiters) return;
    this._searchWaiters.delete(requestId);
    for (const w of waiters) {
      if (w.timer !== null) clearTimeout(w.timer);
      w.resolve(payload);
    }
  }

  waitForSearchFinished(requestId: number, { timeoutMs = 5000 } = {}): Promise<SearchFinishedPayload> {
    const cached = this._finishedSearches.get(requestId);
    if (cached) return Promise.resolve(cached);
    return new Promise((resolve, reject) => {
      const waiter: Waiter = { resolve, reject, timer: null };
      if (timeoutMs > 0) {
        waiter.timer = setTimeout(() => {
          this._searchWaiters.get(requestId)?.delete(waiter);
          reject(new ProtocolError({
            code: 'client_timeout',
            message: `search ${requestId} did not finish within ${timeoutMs}ms`,
            retryable: true,
          }));
        }, timeoutMs);
      }
      const set = this._searchWaiters.get(requestId) ?? new Set<Waiter>();
      set.add(waiter);
      this._searchWaiters.set(requestId, set);
    });
  }

  /** Wait for a state satisfying a predicate (e.g. after search_finished, before next expected_version). */
  waitForState(predicate: (state: StateSnapshot) => boolean, { timeoutMs = 5000, label = 'state' } = {}): Promise<StateSnapshot> {
    if (this.state && predicate(this.state)) return Promise.resolve(this.state);
    return new Promise((resolve, reject) => {
      let off: Unsubscribe = () => {};
      const timer = setTimeout(() => {
        off();
        reject(new ProtocolError({
          code: 'client_timeout',
          message: `state predicate not met within ${timeoutMs}ms: ${label}`,
          retryable: true,
        }));
      }, timeoutMs);
      off = this.onEvent('state', (payload) => {
        const st = payload as StateSnapshot;
        if (predicate(st)) {
          clearTimeout(timer);
          off();
          resolve(st);
        }
      });
    });
  }

  private _noteActiveSearch(requestId: number | undefined, purpose: string): void {
    if (requestId === undefined) return;
    if (!this._isSearchClosed(requestId)) this.activeSearches.set(requestId, { purpose, baseVersion: this.lastStateVersion });
  }

  /**
   * On async streams the resp and the following state event may arrive in separate chunks.
   * Wait until the state event has been applied so callers sending a follow-up command with
   * expected_version do not reuse an old version.
   */
  private async _awaitAppliedState(version: number, timeoutMs = this.stateSyncTimeoutMs): Promise<void> {
    if (typeof version !== 'number' || this.lastStateVersion === null || this.lastStateVersion >= version) return;
    const start = Date.now();
    while (Date.now() - start < timeoutMs) {
      await new Promise((resolve) => setTimeout(resolve, 1));
      if (this.lastStateVersion !== null && this.lastStateVersion >= version) return;
    }
  }

  // ---- commands ----
  async newGame(game: GameSpec): Promise<NewGameData> {
    const data = await this.request<NewGameData>('new_game', { game }, { noSession: true });
    const st = data?.state;
    for (const rid of [...this.activeSearches.keys()]) this._closeSearch(rid);
    this._lastGameOverVersion = null;
    if (st) {
      const current = this.state;
      const alreadyAtSameOrNewer = current !== null
        && current.session === st.session
        && current.state_version >= st.state_version;
      this.session = st.session ?? this.session;
      if (!alreadyAtSameOrNewer) {
        this.lastStateVersion = null;
        this._applyState(st, { fromResponse: true });
      } else {
        this.lastStateVersion = current.state_version;
      }
    }
    return data;
  }

  async makeMove(x: number, y: number): Promise<{ state_version: number }> {
    if (this.lastStateVersion === null) {
      throw new ProtocolError({ code: 'not_ready', message: 'no state yet; call newGame/getState first', retryable: false });
    }
    const data = await this.request<{ state_version: number }>('make_move', { x, y, expected_version: this.lastStateVersion });
    if (data && typeof data.state_version === 'number') await this._awaitAppliedState(data.state_version);
    return data;
  }

  async requestAi(search?: Record<string, unknown>): Promise<number> {
    const payload: Record<string, unknown> = {};
    if (this.lastStateVersion !== null) payload.expected_version = this.lastStateVersion;
    if (search !== undefined) payload.search = search;
    const baseVersion = this.lastStateVersion;
    const data = await this.request<{ request_id: number }>('request_ai', payload);
    this._noteActiveSearch(data.request_id, 'ai_move');
    if (typeof data?.request_id === 'number' && baseVersion !== null) {
      await this._awaitAppliedState(baseVersion + 1);
    }
    return data.request_id;
  }

  async requestHint(search?: Record<string, unknown>): Promise<number> {
    const payload: Record<string, unknown> = {};
    if (this.lastStateVersion !== null) payload.expected_version = this.lastStateVersion;
    if (search !== undefined) payload.search = search;
    const data = await this.request<{ request_id: number }>('request_hint', payload);
    this._noteActiveSearch(data.request_id, 'hint');
    return data.request_id;
  }

  async analyze(search?: Record<string, unknown>, ply?: number): Promise<number> {
    const payload: Record<string, unknown> = {};
    if (this.lastStateVersion !== null) payload.expected_version = this.lastStateVersion;
    if (search !== undefined) payload.search = search;
    if (ply !== undefined) payload.ply = ply;
    const data = await this.request<{ request_id: number }>('analyze', payload);
    this._noteActiveSearch(data.request_id, 'analyze');
    return data.request_id;
  }

  async cancel(requestId?: number): Promise<{ cancelled: boolean }> {
    let rid = requestId;
    if (rid === undefined) {
      if (this.state?.active_request_id) rid = this.state.active_request_id;
      else if (this.activeSearches.size === 1) rid = [...this.activeSearches.keys()][0];
    }
    const payload: Record<string, unknown> = rid === undefined ? { all: true } : { request_id: rid };
    return this.request<{ cancelled: boolean }>('cancel', payload);
  }

  async undo(plies?: number): Promise<UndoData> {
    if (this.lastStateVersion === null) {
      throw new ProtocolError({ code: 'not_ready', message: 'no state yet', retryable: false });
    }
    const payload: Record<string, unknown> = { expected_version: this.lastStateVersion };
    if (plies !== undefined) payload.plies = plies;
    const data = await this.request<UndoData>('undo', payload);
    if (data?.state && typeof data.state === 'object' && data.state.session) {
      const alreadyApplied = this.lastStateVersion !== null
        && data.state.session === this.session
        && data.state.state_version <= this.lastStateVersion;
      if (!alreadyApplied) this._applyState(data.state, { fromResponse: true });
    } else if (data && typeof data.state_version === 'number') {
      await this._awaitAppliedState(data.state_version);
    }
    return data;
  }

  async setOptions({ search, players }: { search?: Record<string, unknown>; players?: Record<string, unknown> } = {}): Promise<unknown> {
    const payload: Record<string, unknown> = {};
    if (this.lastStateVersion !== null) payload.expected_version = this.lastStateVersion;
    if (search !== undefined) payload.search = search;
    if (players !== undefined) payload.players = players;
    return this.request('set_options', payload);
  }

  async getState(): Promise<StateSnapshot> {
    const data = await this.request<GetStateData>('get_state', {});
    const st = data?.state ?? (data as unknown as StateSnapshot);
    if (st && st.session && st.state_version !== undefined) this._applyState(st, { fromResponse: true });
    return st;
  }

  async getLegalMoves(): Promise<unknown> {
    const payload: Record<string, unknown> = {};
    if (this.lastStateVersion !== null) payload.expected_version = this.lastStateVersion;
    return this.request('get_legal_moves', payload);
  }

  async getRecord(): Promise<unknown> {
    const data = await this.request<{ record?: unknown }>('get_record', {});
    return data?.record ?? data;
  }
}

export type { TransportErrorInfo };
