// In-memory transport pair used by unit/contract tests and future deterministic replay scenarios.
// It is not wired into the production browser entry point.

import type { TransportErrorInfo, TransportPort, TransportState, Unsubscribe } from './types.ts';

interface Bus {
  on(name: string, handler: (...args: never[]) => void): Unsubscribe;
  emit(name: string, ...args: unknown[]): void;
}

function createBus(): Bus {
  const map = new Map<string, Set<(...args: never[]) => void>>();
  return {
    on(name, handler) {
      const set = map.get(name) ?? new Set<(...args: never[]) => void>();
      set.add(handler);
      map.set(name, set);
      return () => {
        set.delete(handler);
      };
    },
    emit(name, ...args) {
      for (const handler of [...(map.get(name) ?? [])]) {
        try {
          (handler as (...a: unknown[]) => void)(...args);
        } catch {
          // Listener failures must not break transport framing.
        }
      }
    },
  };
}

export interface MemoryClientTransport extends TransportPort {
  readonly state: TransportState;
}

export interface MemoryServerTransport {
  readonly state: TransportState;
  connect(): Promise<void>;
  close(reason?: string): void;
  send(raw: string): void;
  onMessage(handler: (raw: string) => void): Unsubscribe;
  onClose(handler: (reason: string) => void): Unsubscribe;
  onError(handler: (error: TransportErrorInfo) => void): Unsubscribe;
}

export function createMemoryTransportPair(): { client: MemoryClientTransport; server: MemoryServerTransport } {
  const clientBus = createBus();
  const serverBus = createBus();
  let clientState: TransportState = 'idle';
  let serverState: TransportState = 'open';

  const client: MemoryClientTransport = {
    get state() {
      return clientState;
    },
    async connect() {
      if (clientState === 'open') return;
      if (clientState === 'closed') throw new Error('transport closed');
      clientState = 'open';
    },
    close(reason = 'client closed') {
      if (clientState === 'closed') return;
      clientState = 'closed';
      serverState = 'closed';
      clientBus.emit('close', reason);
      serverBus.emit('close', reason);
    },
    send(raw: string) {
      if (clientState !== 'open') throw new Error('transport not open');
      if (serverState !== 'open') return;
      serverBus.emit('message', raw);
    },
    onMessage(handler: (raw: string) => void) {
      const off = clientBus.on('message', handler as (...args: never[]) => void);
      return off;
    },
    onClose(handler: (reason: string) => void) {
      return clientBus.on('close', handler as (...args: never[]) => void);
    },
    onError(handler: (error: TransportErrorInfo) => void) {
      return clientBus.on('error', handler as (...args: never[]) => void);
    },
  };

  const server: MemoryServerTransport = {
    get state() {
      return serverState;
    },
    async connect() {
      serverState = 'open';
    },
    close(reason = 'server closed') {
      if (serverState === 'closed') return;
      serverState = 'closed';
      clientState = 'closed';
      clientBus.emit('close', reason);
      serverBus.emit('close', reason);
    },
    send(raw: string) {
      if (clientState !== 'open') return;
      clientBus.emit('message', raw);
    },
    onMessage(handler: (raw: string) => void) {
      return serverBus.on('message', handler as (...args: never[]) => void);
    },
    onClose(handler: (reason: string) => void) {
      return serverBus.on('close', handler as (...args: never[]) => void);
    },
    onError(handler: (error: TransportErrorInfo) => void) {
      return serverBus.on('error', handler as (...args: never[]) => void);
    },
  };

  return { client, server };
}
