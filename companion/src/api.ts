import { normalizeState, type CommandResult, type UnitState } from './types';

const trim = (u: string) => u.replace(/\/+$/, '');

export async function fetchRawState(base: string): Promise<unknown> {
  const r = await fetch(`${trim(base)}/api/state`);
  if (!r.ok) throw new Error(`State request failed (${r.status})`);
  return await r.json();
}

export async function fetchState(base: string, fallback?: UnitState): Promise<UnitState> {
  return normalizeState(await fetchRawState(base), fallback);
}

/**
 * POST a command and return the service's verdict. A 400 with a JSON body
 * ({ok:false, applied:false, error, state}) is a real answer, not a
 * transport failure, so it is returned rather than thrown — the UI shows
 * the applied/reason banner from it. Only network failures and non-JSON
 * responses throw.
 */
export async function sendCommand(base: string, cmd: Record<string, unknown>): Promise<CommandResult> {
  const type = String(cmd.type ?? cmd.command ?? '');
  // Send both spellings: the protocol names the field "command", earlier
  // companion builds used "type"; the service accepts either.
  const body = { command: type, ...cmd };
  const r = await fetch(`${trim(base)}/api/command`, {
    method: 'POST',
    headers: { 'Content-Type': 'application/json' },
    body: JSON.stringify(body),
  });
  let data: Record<string, unknown> | null = null;
  try { data = (await r.json()) as Record<string, unknown>; } catch { /* non-JSON */ }
  if (!data) throw new Error(`Command ${type} failed (${r.status}, no JSON response)`);
  return {
    ok: data.ok === true,
    command: typeof data.command === 'string' ? data.command : type,
    applied: data.applied === true,
    modelUpdated: data.modelUpdated === true,
    reason: typeof data.reason === 'string' ? data.reason : undefined,
    error: typeof data.error === 'string' ? data.error : undefined,
    warning: typeof data.warning === 'string' ? data.warning : undefined,
    result: data.result,
    state: data.state,
  };
}

export async function fetchScreenshot(base: string): Promise<string> {
  const r = await fetch(`${trim(base)}/api/screenshot`);
  if (!r.ok) throw new Error(`Screenshot failed (${r.status})`);
  return URL.createObjectURL(await r.blob());
}

export async function uploadFile(base: string, path: string, file: File): Promise<void> {
  const fd = new FormData(); fd.append('file', file);
  const r = await fetch(`${trim(base)}/api/upload?path=${encodeURIComponent(path)}`, { method: 'POST', body: fd });
  if (!r.ok) throw new Error(`Upload failed (${r.status})`);
}

export function openEvents(base: string, onState: (raw: unknown) => void, onClose: () => void): WebSocket {
  const wsBase = trim(base).replace(/^http/, 'ws');
  const ws = new WebSocket(`${wsBase}/api/events`);
  ws.onmessage = (ev) => {
    try {
      const m = JSON.parse(String(ev.data)) as { state?: unknown };
      onState(m.state ?? m);
    } catch { /* ignore non-JSON frames */ }
  };
  ws.onclose = onClose;
  return ws;
}

/** Download raw file bytes from the unit card (for chop analysis). */
export async function downloadFileBytes(base: string, path: string): Promise<ArrayBuffer> {
  const rel = path.replace(/^\/+/, '');
  const r = await fetch(`${trim(base)}/api/files/download?path=${encodeURIComponent(rel)}`);
  if (!r.ok) throw new Error(`Download ${rel} failed (${r.status})`);
  return r.arrayBuffer();
}

/** One directory listing from the unit card / internal memory. */
export interface UnitFileEntry {
  name: string; directory: boolean; size: number;
  /** Modified time, epoch seconds. Service adds it in 0.3.59; absent on older listings. */
  modified?: number;
}

const mapUnitEntries = (entries: unknown): UnitFileEntry[] =>
  (Array.isArray(entries) ? entries : []).map((e) => {
    const rec = (e ?? {}) as Record<string, unknown>;
    return {
      name: typeof rec.name === 'string' ? rec.name : '',
      directory: rec.directory === true,
      size: typeof rec.size === 'number' ? rec.size : 0,
      modified: typeof rec.modified === 'number' && rec.modified > 0 ? rec.modified : undefined,
    };
  }).filter((e) => e.name !== '');
export async function listFiles(base: string, path: string): Promise<UnitFileEntry[]> {
  const r = await fetch(`${trim(base)}/api/files?path=${encodeURIComponent(path)}`);
  if (!r.ok) throw new Error(`File list failed (${r.status})`);
  const body = await r.json() as { entries?: unknown };
  return mapUnitEntries(body.entries);
}

/** 0.3.35: one directory listing from the internal /data user area.
 * The unit enforces the allow-list; exact messages (unavailable /
 * no user area) come from the unit body and are shown as-is. */
export async function listInternalFiles(base: string, path: string): Promise<UnitFileEntry[]> {
  const r = await fetch(`${trim(base)}/api/files/internal?path=${encodeURIComponent(path)}`);
  const body = await r.json().catch(() => ({})) as { entries?: unknown; error?: string };
  if (!r.ok) {
    throw new Error(typeof body.error === 'string' && body.error !== ''
      ? body.error
      : `Internal file list failed (${r.status})`);
  }
  return mapUnitEntries(body.entries);
}

export interface MirrorBatch {
  source?: string;
  generation: number;
  state: string;
  lastEndReason: string;
  reconnectDelayMs: number;
  nextAttemptInMs: number;
  bytes: ArrayBuffer;
}

/** Poll one compact binary mirror batch. Polling is the viewer
 *  lease: the unit opens its upstream Remote Screen connection
 *  only while a mirror page keeps polling. No password is ever
 *  sent; the unit logs in automatically from its own settings. */
export async function fetchMirrorFrame(
  base: string, viewer: string, since: number, signal?: AbortSignal,
): Promise<MirrorBatch> {
  const r = await fetch(
    `${trim(base)}/api/mirror/frame?viewer=${encodeURIComponent(viewer)}&since=${since}`,
    { signal });
  if (!r.ok) throw new Error(`Mirror frame failed (${r.status})`);
  return {
    source: r.headers.get('x-wingman-mirror-source') ?? 'unknown',
    generation: Number(r.headers.get('x-wingman-mirror-generation') ?? 0),
    state: r.headers.get('x-wingman-mirror-state') ?? 'unknown',
    lastEndReason: r.headers.get('x-wingman-mirror-last-end-reason') ?? '',
    reconnectDelayMs: Number(r.headers.get('x-wingman-mirror-reconnect-delay-ms') ?? 0),
    nextAttemptInMs: Number(r.headers.get('x-wingman-mirror-next-attempt-in-ms') ?? 0),
    bytes: await r.arrayBuffer(),
  };
}

// ---- 0.3.36 real file, expansion, sample, snapshot & blackbox APIs ----

async function postJson(base: string, path: string, body: Record<string, unknown>): Promise<Record<string, unknown>> {
  const r = await fetch(`${trim(base)}${path}`, {
    method: 'POST',
    headers: { 'Content-Type': 'application/json' },
    body: JSON.stringify(body),
  });
  const data = await r.json().catch(() => ({})) as Record<string, unknown>;
  if (!r.ok || data.ok === false) {
    throw new Error(typeof data.error === 'string' ? data.error : `Request ${path} failed (${r.status})`);
  }
  return data;
}

async function getJson(base: string, path: string): Promise<Record<string, unknown>> {
  const r = await fetch(`${trim(base)}${path}`);
  const data = await r.json().catch(() => ({})) as Record<string, unknown>;
  if (!r.ok || data.ok === false) {
    throw new Error(typeof data.error === 'string' ? data.error : `Request ${path} failed (${r.status})`);
  }
  return data;
}

export const renameUnitFile = (base: string, root: 'card' | 'internal', path: string, newName: string) =>
  postJson(base, '/api/files/rename', { root, path, newName });

export const deleteToTrash = (base: string, root: 'card' | 'internal', path: string) =>
  postJson(base, '/api/files/delete', { root, path, confirm: true });

export const listTrash = (base: string) => getJson(base, '/api/files/trash');

export const restoreFromTrash = (base: string, id: string, overwrite = false) =>
  postJson(base, '/api/files/restore', { id, confirm: true, overwrite });

export const moveUnitFile = (base: string, root: 'card' | 'internal', src: string, dst: string, overwrite = false) =>
  postJson(base, '/api/files/move', { root, src, dst, confirm: true, overwrite });

export const copyUnitFile = (base: string, root: 'card' | 'internal', src: string, dst: string, overwrite = false) =>
  postJson(base, '/api/files/copy', { root, src, dst, overwrite });

export const mkdirUnit = (base: string, root: 'card' | 'internal', path: string) =>
  postJson(base, '/api/files/mkdir', { root, path });

export const listSnapshots = (base: string) => getJson(base, '/api/files/snapshots');

export const restoreSnapshot = (base: string, name: string) =>
  postJson(base, '/api/files/snapshot-restore', { name, confirm: true });

export const scanExpansions = (base: string, current = '', kitHome = 'Kits') =>
  getJson(base, `/api/files/scan-expansions?current=${encodeURIComponent(current)}&kitHome=${encodeURIComponent(kitHome)}`);

export const inspectKitOrSxq = (base: string, root: 'card' | 'internal', path: string) =>
  postJson(base, '/api/files/inspect-kit', { root, path });

export const unpackXpn = (base: string, path: string, dest: string, overwrite = false) =>
  postJson(base, '/api/files/unpack-xpn', { path, dest, confirm: true, overwrite });

export const probeSampleFile = (base: string, root: 'card' | 'internal', path: string) =>
  getJson(base, `/api/files/sample-info?root=${encodeURIComponent(root)}&path=${encodeURIComponent(path)}`);

export const uploadRawBytes = async (base: string, path: string, data: ArrayBuffer | Uint8Array): Promise<void> => {
  const bytes = data instanceof Uint8Array ? data : new Uint8Array(data);
  const blob = new Blob([bytes.buffer as ArrayBuffer], { type: 'application/octet-stream' });
  const r = await fetch(`${trim(base)}/api/files/upload?path=${encodeURIComponent(path)}`, {
    method: 'POST',
    body: blob,
  });
  const res = await r.json().catch(() => ({})) as Record<string, unknown>;
  if (!r.ok || res.ok === false) throw new Error(typeof res.error === 'string' ? res.error : `Upload failed (${r.status})`);
};

export const fetchDebugBlackBox = (base: string) => getJson(base, '/api/debug/blackbox');

export const requestSafeServiceRestart = (base: string) =>
  postJson(base, '/api/debug/restart', { confirm: true });

// ---- 0.3.59 upload with progress + SMB/AFP network browsing ----

/** Upload one file's raw bytes with progress + cancel (XMLHttpRequest,
 * since fetch cannot report upload progress). Same endpoint as
 * uploadRawBytes; `root` tells the service card vs internal. */
export function uploadFileWithProgress(
  base: string, root: 'card' | 'internal', path: string, file: File | Blob,
  onProgress: (sentBytes: number, totalBytes: number) => void,
): { promise: Promise<void>; abort: () => void } {
  const xhr = new XMLHttpRequest();
  const promise = new Promise<void>((resolve, reject) => {
    xhr.open('POST',
      `${trim(base)}/api/files/upload?path=${encodeURIComponent(path)}&root=${encodeURIComponent(root)}&importFolder=true`);
    xhr.upload.onprogress = (ev) => { if (ev.lengthComputable) onProgress(ev.loaded, ev.total); };
    xhr.onload = () => {
      let data: Record<string, unknown> = {};
      try { data = JSON.parse(xhr.responseText) as Record<string, unknown>; } catch { /* non-JSON */ }
      if (xhr.status >= 200 && xhr.status < 300 && data.ok !== false) resolve();
      else reject(new Error(typeof data.error === 'string' ? data.error : `Upload failed (${xhr.status})`));
    };
    xhr.onerror = () => reject(new Error('Upload failed (network error)'));
    xhr.onabort = () => reject(new Error('Upload cancelled'));
    xhr.send(file);
  });
  return { promise, abort: () => xhr.abort() };
}

export type NetworkProtocol = 'smb' | 'afp';

export interface DiscoveredServer { name: string; host: string; protocol: NetworkProtocol; }
export interface SavedNetworkServer {
  id: string; protocol: NetworkProtocol; name: string; host: string;
  share: string; username: string; hasPassword: boolean;
}

/** Discover SMB/AFP servers on the local network (service-side scan). */
export async function discoverNetworkServers(base: string, protocol: NetworkProtocol): Promise<DiscoveredServer[]> {
  const data = await getJson(base, `/api/network/discover?protocol=${encodeURIComponent(protocol)}`);
  const servers = Array.isArray(data.servers) ? data.servers : [];
  return servers.map((v) => {
    const r = (v ?? {}) as Record<string, unknown>;
    return {
      name: typeof r.name === 'string' ? r.name : '',
      host: typeof r.host === 'string' ? r.host : '',
      protocol: r.protocol === 'afp' ? 'afp' as const : 'smb' as const,
    };
  }).filter((v) => v.host !== '');
}

export async function listNetworkServers(base: string): Promise<SavedNetworkServer[]> {
  const data = await getJson(base, '/api/network/servers');
  const servers = Array.isArray(data.servers) ? data.servers : [];
  return servers.map((v) => {
    const r = (v ?? {}) as Record<string, unknown>;
    return {
      id: typeof r.id === 'string' ? r.id : String(r.id ?? ''),
      protocol: r.protocol === 'afp' ? 'afp' as const : 'smb' as const,
      name: typeof r.name === 'string' ? r.name : '',
      host: typeof r.host === 'string' ? r.host : '',
      share: typeof r.share === 'string' ? r.share : '',
      username: typeof r.username === 'string' ? r.username : '',
      hasPassword: r.hasPassword === true,
    };
  }).filter((v) => v.id !== '');
}

/** Save a server on the unit. The password goes only to this endpoint;
 * it is never logged or kept in browser storage by the companion. */
export const saveNetworkServer = (
  base: string,
  server: { protocol: NetworkProtocol; name: string; host: string; share: string; username: string; password: string },
) => postJson(base, '/api/network/servers', { ...server });

export const deleteNetworkServer = (base: string, id: string) =>
  postJson(base, '/api/network/servers/delete', { id });

export async function listNetworkFiles(base: string, serverId: string, path: string): Promise<UnitFileEntry[]> {
  const data = await getJson(base,
    `/api/network/list?serverId=${encodeURIComponent(serverId)}&path=${encodeURIComponent(path)}`);
  return mapUnitEntries(data.entries);
}

export const networkDownloadUrl = (base: string, serverId: string, path: string): string =>
  `${trim(base)}/api/network/download?serverId=${encodeURIComponent(serverId)}&path=${encodeURIComponent(path)}`;

export const copyNetworkFileToCard = (
  base: string, serverId: string, path: string, destPath: string, overwrite = false,
) => postJson(base, '/api/network/copy-to-card', { serverId, path, destPath, overwrite });
