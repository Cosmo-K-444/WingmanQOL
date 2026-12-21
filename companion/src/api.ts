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

export interface ArrangePeakResponse {
  ok: boolean;
  status: 'ready' | 'pending' | 'missing' | 'unreadable';
  path: string;
  size: number;
  mtimeNs: number;
  sampleRate: number;
  channels: number;
  frames: number;
  peaksPerSample: number;
  maxCachedSamples: number;
  maxQueueDepth: number;
  peaks: number[];
}

export async function fetchArrangePeaks(base: string, relPath: string): Promise<ArrangePeakResponse> {
  const r = await fetch(`${trim(base)}/api/arrange/peaks?path=${encodeURIComponent(relPath)}`);
  if (!r.ok) throw new Error(`Arrange peak fetch failed (${r.status})`);
  return await r.json() as ArrangePeakResponse;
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
export interface UnitFileEntry { name: string; directory: boolean; size: number; }
export async function listFiles(base: string, path: string): Promise<UnitFileEntry[]> {
  const r = await fetch(`${trim(base)}/api/files?path=${encodeURIComponent(path)}`);
  if (!r.ok) throw new Error(`File list failed (${r.status})`);
  const body = await r.json() as { entries?: unknown };
  const entries = Array.isArray(body.entries) ? body.entries : [];
  return entries.map((e) => {
    const rec = (e ?? {}) as Record<string, unknown>;
    return {
      name: typeof rec.name === 'string' ? rec.name : '',
      directory: rec.directory === true,
      size: typeof rec.size === 'number' ? rec.size : 0,
    };
  }).filter((e) => e.name !== '');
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
  const entries = Array.isArray(body.entries) ? body.entries : [];
  return entries.map((e) => {
    const rec = (e ?? {}) as Record<string, unknown>;
    return {
      name: typeof rec.name === 'string' ? rec.name : '',
      directory: rec.directory === true,
      size: typeof rec.size === 'number' ? rec.size : 0,
    };
  }).filter((e) => e.name !== '');
}

export interface MirrorBatch {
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
