import { create } from 'zustand';
import type { FileNode, UnitState } from './types';
import { mockFiles, mockState } from './mock';
import { fetchState, openEvents, sendCommand } from './api';
import { previewPad } from './audio';

export type Mode = 'mock' | 'connected';
export type BottomTab = 'mirror' | 'audinaut' | 'mcp';
interface Store {
  state: UnitState; mode: Mode; unitUrl: string; token: string; status: string;
  selectedTrack: number; selectedPad: number; playheadBeat: number; activePad: number | null;
  files: FileNode[]; bottomTab: BottomTab; showBrowser: boolean; showInspector: boolean; showBottom: boolean;
  helperStatus: string; log: string[];
  setUnitUrl: (v: string) => void; setToken: (v: string) => void; setBottomTab: (t: BottomTab) => void;
  togglePanel: (p: 'showBrowser' | 'showInspector' | 'showBottom') => void;
  applyState: (s: UnitState) => void; note: (m: string) => void;
  command: (cmd: Record<string, unknown>, apply: (s: UnitState) => UnitState) => void;
  play: () => void; stop: () => void; setBpm: (bpm: number) => void; selectSequence: (n: number) => void;
  triggerPad: (id: number) => void; selectTrack: (id: number) => void; selectPad: (id: number) => void;
  setTrack: (id: number, patch: Partial<UnitState['tracks'][number]>) => void;
  setPadVolume: (id: number, volume: number) => void;
  setMetronome: (patch: Partial<UnitState['metronome']>) => void;
  setRouting: (patch: Partial<UnitState['routing']>) => void;
  setPlayhead: (beat: number) => void; addMockFile: (name: string) => void;
  setHelperStatus: (s: string, present?: boolean) => void;
  connect: () => Promise<void>; useMock: () => void;
}
let ws: WebSocket | null = null;
export const useStore = create<Store>((set, get) => ({
  state: mockState(), mode: 'mock', unitUrl: 'http://wingman.local', token: '', status: 'Mock mode — no unit needed',
  selectedTrack: 1, selectedPad: 1, playheadBeat: 0, activePad: null,
  files: mockFiles, bottomTab: 'mirror', showBrowser: true, showInspector: true, showBottom: true,
  helperStatus: 'Not checked yet', log: ['Mock mode is the default. Connect to a unit when one is on the USB link.'],
  setUnitUrl: (v) => set({ unitUrl: v }), setToken: (v) => set({ token: v }),
  setBottomTab: (t) => set({ bottomTab: t, showBottom: true }),
  togglePanel: (p) => set((s) => ({ [p]: !s[p] }) as Partial<Store>),
  applyState: (s) => set({ state: s }),
  note: (m) => set((s) => ({ log: [m, ...s.log].slice(0, 8) })),
  command: (cmd, apply) => {
    set((s) => ({ state: apply(structuredClone(s.state)) }));
    if (get().mode === 'connected') {
      sendCommand(get().unitUrl, get().token, cmd).catch((e: Error) => get().note(e.message));
    }
  },
  play: () => get().command({ type: 'play' }, (s) => { s.transport.playing = true; return s; }),
  stop: () => { set({ playheadBeat: 0 }); get().command({ type: 'stop' }, (s) => { s.transport.playing = false; return s; }); },
  setBpm: (bpm) => { const v = Math.max(30, Math.min(300, Math.round(bpm) || 92)); get().command({ type: 'set_bpm', bpm: v }, (s) => { s.transport.bpm = v; return s; }); },
  selectSequence: (n) => get().command({ type: 'select_sequence', sequence: n }, (s) => { s.transport.sequence = n; return s; }),
  triggerPad: (id) => {
    const pad = get().state.pads.find((p) => p.id === id);
    set({ selectedPad: id, activePad: id });
    window.setTimeout(() => { if (get().activePad === id) set({ activePad: null }); }, 180);
    if (get().mode === 'mock') previewPad(id, pad?.volume ?? 0.8);
    get().command({ type: 'trigger_pad', pad: id }, (s) => s);
  },
  selectTrack: (id) => { set({ selectedTrack: id }); get().command({ type: 'select_track', track: id }, (s) => s); },
  selectPad: (id) => set({ selectedPad: id }),
  setTrack: (id, patch) => get().command({ type: 'set_track', track: id, ...patch }, (s) => { const t = s.tracks.find((x) => x.id === id); if (t) Object.assign(t, patch); return s; }),
  setPadVolume: (id, volume) => get().command({ type: 'set_pad_volume', pad: id, volume }, (s) => { const p = s.pads.find((x) => x.id === id); if (p) p.volume = volume; return s; }),
  setMetronome: (patch) => get().command({ type: 'set_metronome', ...patch }, (s) => { Object.assign(s.metronome, patch); return s; }),
  setRouting: (patch) => get().command({ type: 'set_routing', ...patch }, (s) => { Object.assign(s.routing, patch); return s; }),
  setPlayhead: (beat) => set({ playheadBeat: beat }),
  addMockFile: (name) => set((s) => ({ files: s.files.map((f) => f.path === '/Samples' ? { ...f, children: [...(f.children ?? []), { name, path: `/Samples/${name}`, kind: 'file' as const }] } : f) })),
  setHelperStatus: (helperStatus, present) => set((s) => ({ helperStatus, state: present === undefined ? s.state : { ...s.state, routing: { ...s.state.routing, helperPresent: present } } })),
  connect: async () => {
    const { unitUrl, token } = get();
    set({ status: `Connecting to ${unitUrl}…` });
    try {
      const s = await fetchState(unitUrl, token);
      ws?.close();
      ws = openEvents(unitUrl, token, (next) => set({ state: next }), () => { if (get().mode === 'connected') set({ status: 'Event stream closed — state may be stale' }); });
      set({ state: { ...s, unit: { ...s.unit, connected: true } }, mode: 'connected', status: `Connected to ${unitUrl}` });
      get().note('Connected. Commands now go to the unit.');
    } catch (e) {
      set({ status: `Could not connect (${e instanceof Error ? e.message : 'network error'}). Still in mock mode.` });
    }
  },
  useMock: () => { ws?.close(); ws = null; set({ mode: 'mock', state: mockState(), status: 'Mock mode — no unit needed', playheadBeat: 0 }); },
}));
