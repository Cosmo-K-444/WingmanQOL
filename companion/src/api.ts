import type { UnitState } from './types';
const trim = (u: string) => u.replace(/\/+$/, '');
export async function fetchState(base: string, token: string): Promise<UnitState> {
  const r = await fetch(`${trim(base)}/api/state`, { headers: { Authorization: `Bearer ${token}` } });
  if (!r.ok) throw new Error(`State request failed (${r.status})`);
  return (await r.json()) as UnitState;
}
export async function sendCommand(base: string, token: string, cmd: Record<string, unknown>): Promise<void> {
  const r = await fetch(`${trim(base)}/api/command`, { method: 'POST', headers: { Authorization: `Bearer ${token}`, 'Content-Type': 'application/json' }, body: JSON.stringify(cmd) });
  if (!r.ok) throw new Error(`Command ${String(cmd.type)} failed (${r.status})`);
}
export async function fetchScreenshot(base: string, token: string): Promise<string> {
  const r = await fetch(`${trim(base)}/api/screenshot`, { headers: { Authorization: `Bearer ${token}` } });
  if (!r.ok) throw new Error(`Screenshot failed (${r.status})`);
  return URL.createObjectURL(await r.blob());
}
export async function uploadFile(base: string, token: string, path: string, file: File): Promise<void> {
  const fd = new FormData(); fd.append('file', file);
  const r = await fetch(`${trim(base)}/api/upload?path=${encodeURIComponent(path)}`, { method: 'POST', headers: { Authorization: `Bearer ${token}` }, body: fd });
  if (!r.ok) throw new Error(`Upload failed (${r.status})`);
}
export function openEvents(base: string, token: string, onState: (s: UnitState) => void, onClose: () => void): WebSocket {
  // Browsers cannot set an Authorization header on WebSocket; token rides the query string over the trusted USB link.
  const wsBase = trim(base).replace(/^http/, 'ws');
  const ws = new WebSocket(`${wsBase}/api/events?token=${encodeURIComponent(token)}`);
  ws.onmessage = (ev) => { try { const m = JSON.parse(String(ev.data)) as { state?: UnitState } & UnitState; onState(m.state ?? m); } catch { /* ignore non-JSON frames */ } };
  ws.onclose = onClose;
  return ws;
}
