// Gateway bootstrap token handoff.
// The launcher opens http://127.0.0.1:<port>/#five-token=<token>. The fragment is never sent
// to the HTTP server; this module reads it into memory for the transport handshake and removes
// it from the visible URL. The token must not be logged, stored, shown in the UI, or included
// in error messages/screenshots.

export interface TokenLocation {
  hash: string;
  pathname: string;
  search: string;
}

export interface TokenHistory {
  replaceState(data: unknown, unused: string, url?: string | URL | null): void;
}

export function consumeGatewayTokenFromLocation(
  locationLike: TokenLocation,
  historyLike: TokenHistory,
): string | null {
  const rawHash = locationLike.hash.startsWith('#') ? locationLike.hash.slice(1) : locationLike.hash;
  if (!rawHash) return null;
  let params: URLSearchParams;
  try {
    params = new URLSearchParams(rawHash);
  } catch {
    return null;
  }
  const token = params.get('five-token');
  if (!token) return null;
  try {
    historyLike.replaceState(null, '', locationLike.pathname + locationLike.search);
  } catch {
    // History replacement failure must not make the token leak into UI or logs.
  }
  return token;
}
