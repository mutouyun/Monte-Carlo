export type TransportState = 'idle' | 'connecting' | 'open' | 'closed';

export type Unsubscribe = () => void;

export interface TransportErrorInfo {
  code: string;
  message: string;
}

/** Transport boundary consumed by ProtocolClient. All protocol framing stays above this layer. */
export interface TransportPort {
  readonly state: TransportState;
  connect(): Promise<void>;
  close(reason?: string): void;
  send(raw: string): void;
  onMessage(handler: (raw: string) => void): Unsubscribe;
  onClose(handler: (reason: string) => void): Unsubscribe;
  onError(handler: (error: TransportErrorInfo) => void): Unsubscribe;
}
