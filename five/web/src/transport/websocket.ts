// Browser WebSocket transport for the local gateway.
// - Same-origin /ws by default; only 127.0.0.1 pages are served by the gateway.
// - First handshake may carry a per-launch token in a WebSocket subprotocol
//   (`five-token.<token>`). The gateway validates it and issues an opaque HttpOnly
//   session cookie so a page reload can reconnect without persisting the token.
// - Never logs or exposes the token; error messages and close reasons are generic.

import type { TransportErrorInfo, TransportPort, TransportState, Unsubscribe } from './types.ts';

export interface WebSocketTransportOptions {
  /** Explicit ws(s) URL for tests; defaults to same-origin `/ws`. */
  url?: string;
  /** Per-launch gateway token (memory only), or null when relying on the session cookie. */
  token?: string | null;
}

function defaultWsUrl(): string {
  const scheme = window.location.protocol === 'https:' ? 'wss:' : 'ws:';
  return `${scheme}//${window.location.host}/ws`;
}

function safeCloseReason(reason: string): string {
  const bytes = new TextEncoder().encode(reason);
  if (bytes.length <= 120) return reason;
  let out = '';
  for (const ch of reason) {
    if (new TextEncoder().encode(out + ch).length > 120) break;
    out += ch;
  }
  return out;
}

export class WebSocketTransport implements TransportPort {
  private readonly url: string;
  private readonly token: string | null;
  private ws: WebSocket | null = null;
  private _state: TransportState = 'idle';
  private readonly messageHandlers = new Set<(raw: string) => void>();
  private readonly closeHandlers = new Set<(reason: string) => void>();
  private readonly errorHandlers = new Set<(error: TransportErrorInfo) => void>();

  constructor(options: WebSocketTransportOptions = {}) {
    this.url = options.url ?? defaultWsUrl();
    this.token = options.token ?? null;
  }

  get state(): TransportState {
    return this._state;
  }

  connect(): Promise<void> {
    if (this._state === 'open') return Promise.resolve();
    if (this._state === 'closed') return Promise.reject(new Error('transport closed'));
    if (this._state === 'connecting') return Promise.reject(new Error('already connecting'));

    this._state = 'connecting';
    return new Promise<void>((resolve, reject) => {
      let settled = false;
      const fail = (): void => {
        if (settled) return;
        settled = true;
        this._state = 'closed';
        this.ws = null;
        reject(new Error('gateway connection failed'));
      };
      let socket: WebSocket;
      try {
        const protocols = ['five-v1'];
        if (this.token) protocols.push(`five-token.${this.token}`);
        socket = new WebSocket(this.url, protocols);
      } catch {
        fail();
        return;
      }
      this.ws = socket;
      socket.onopen = () => {
        if (settled) return;
        settled = true;
        this._state = 'open';
        resolve();
      };
      socket.onerror = () => {
        if (!settled) {
          fail();
          return;
        }
        if (this._state === 'open') this.emitError({ code: 'websocket_error', message: 'WebSocket error' });
      };
      socket.onclose = (event) => {
        if (!settled) {
          fail();
          return;
        }
        if (this._state === 'closed') return;
        this._state = 'closed';
        this.ws = null;
        this.emitClose(event.reason || (event.code === 1000 ? 'closed' : `websocket_closed_${event.code}`));
      };
      socket.onmessage = (event) => {
        if (this._state !== 'open') return;
        if (typeof event.data === 'string') {
          for (const handler of [...this.messageHandlers]) {
            try { handler(event.data); } catch { /* one bad listener must not break transport */ }
          }
        } else {
          this.emitError({ code: 'unexpected_binary_frame', message: 'unexpected binary WebSocket frame ignored' });
        }
      };
    });
  }

  close(reason = 'client closed'): void {
    const wasOpen = this._state === 'open';
    this._state = 'closed';
    const socket = this.ws;
    this.ws = null;
    if (socket) {
      socket.onopen = null;
      socket.onerror = null;
      socket.onclose = null;
      socket.onmessage = null;
      try { socket.close(1000, safeCloseReason(reason)); } catch { /* ignore */ }
    }
    if (wasOpen) this.emitClose(reason);
  }

  send(raw: string): void {
    if (this._state !== 'open' || !this.ws) throw new Error('transport not open');
    this.ws.send(raw);
  }

  onMessage(handler: (raw: string) => void): Unsubscribe {
    this.messageHandlers.add(handler);
    return () => this.messageHandlers.delete(handler);
  }

  onClose(handler: (reason: string) => void): Unsubscribe {
    this.closeHandlers.add(handler);
    return () => this.closeHandlers.delete(handler);
  }

  onError(handler: (error: TransportErrorInfo) => void): Unsubscribe {
    this.errorHandlers.add(handler);
    return () => this.errorHandlers.delete(handler);
  }

  private emitClose(reason: string): void {
    for (const handler of [...this.closeHandlers]) {
      try { handler(reason); } catch { /* ignore */ }
    }
  }

  private emitError(error: TransportErrorInfo): void {
    for (const handler of [...this.errorHandlers]) {
      try { handler(error); } catch { /* ignore */ }
    }
  }
}
