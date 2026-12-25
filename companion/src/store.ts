import { create } from 'zustand';
import {
  DESTRUCTIVE_COMMANDS, PAD_PITCH, clamp, normalizeState,
  type ChopState, type CommandResult, type FileNode,
  type MetronomeState, type Note, type PadSample, type PageId,
  type QuantizeState, type SongStep, type Track, type TrackViewState,
  type TunerState, type UnitState,
} from './types';
import { downloadFileBytes, fetchState, openEvents, sendCommand } from './api';
import { previewMetronomeSchedule, auditionSample } from './audio';

export type Mode = 'disconnected' | 'connected';

/** This companion build. Shown right of "Companion" in the
 * header and compared with the unit mod version: a mismatch
 * means this tab is stale and must be hard-reloaded. */
export const COMPANION_VERSION = '0.3.70';

/** Last command verdict, shown in the result banner. */
export interface LastResult extends CommandResult { at: number; }

/** Debug Black Box (0.3.34/0.3.36): ring buffer of the last 500 companion
 * actions with source ID, test colour, duration, and slow-action flag.
 * Never holds passwords, tokens or project audio. */
export type SourceColorKind = 'sampqol' | 'dfos' | 'both' | 'core';
export interface BlackboxEntry {
  at: number;
  command: string;
  ok: boolean;
  error?: string;
  sourceId?: string;
  sourceColor?: SourceColorKind;
  durationMs?: number;
  slow?: boolean;
}
export const blackboxActions: BlackboxEntry[] = [];
export function blackboxPush(entry: BlackboxEntry) {
  blackboxActions.push(entry);
  if (blackboxActions.length > 500) blackboxActions.splice(0, blackboxActions.length - 500);
}
export function logControlClick(sourceId: string, sourceColor: SourceColorKind) {
  blackboxPush({ at: Date.now(), command: `ui:${sourceId}`, ok: true, sourceId, sourceColor });
}

export interface FileUploadItem {
  id: number; name: string; size: number; sent: number;
  status: 'queued' | 'uploading' | 'done' | 'error' | 'cancelled';
  error?: string;
}
export interface FileInspectorBridge {
  uploads: FileUploadItem[];
  trash: Record<string, unknown>[];
  snapshots: Record<string, unknown>[];
  onCancelUpload?: (id: number) => void;
  onClearFinishedUploads?: () => void;
  onRestoreTrash?: (id: string, originalPath: string) => void;
  onRestoreSnapshot?: (name: string) => void;
}
export interface UndoSnapshot {
  song: SongStep[];
  songSelected: number;
  songPlayheadBar: number;
  songLoopEnabled: boolean;
  songBraceStartBar: number;
  songBraceLengthBars: number;
  transport: { bpm: number; sequence: number; bars: number };
  tracks: Track[];
  pads: PadSample[];
  sequences: UnitState['sequences'];
  metronome: MetronomeState;
  trackView: TrackViewState;
  quantize: QuantizeState;
  routing: UnitState['routing'];
  wingman0336: Record<string, unknown>;
  partMutes?: string[];
  partSolos?: string[];
  partColors?: Record<string, string>;
  rowLabelMode?: 'A' | 'B';
}

export interface UndoEntry {
  label: string;
  before: UndoSnapshot;
  after: UndoSnapshot;
}

const NON_UNDO_COMMANDS = new Set([
  'play', 'stop', 'stop_all', 'play_song', 'seek_song_playhead', 'set_song_selected',
  'set_page', 'shift_hold', 'pad_bank_hold', 'remote_tap', 'remote_control',
  'trigger_pad', 'select_track', 'select_pad', 'set_companion_undo_history',
  'undo_phase3', 'tuner_analyze', 'detect_pitch', 'detect_key',
  'preview_automation_erase', 'get_mutes', 'phase3_status', 'save_project',
  'load_project', 'detect_chop', 'capture_3', 'capture_sequence_state',
  'start_stem_job', 'cancel_sample_job', 'set_midi_settings',
]);

function pickUndoSnapshot(s: UnitState): UndoSnapshot {
  return {
    song: structuredClone(s.song),
    songSelected: s.songSelected,
    songPlayheadBar: s.songPlayheadBar,
    songLoopEnabled: s.songLoopEnabled,
    songBraceStartBar: s.songBraceStartBar,
    songBraceLengthBars: s.songBraceLengthBars,
    transport: { bpm: s.transport.bpm, sequence: s.transport.sequence, bars: s.transport.bars },
    tracks: structuredClone(s.tracks),
    pads: s.pads.map((p) => structuredClone(p.sample)),
    sequences: structuredClone(s.sequences),
    metronome: structuredClone(s.metronome),
    trackView: structuredClone(s.trackView),
    quantize: structuredClone(s.quantize),
    routing: structuredClone(s.routing),
    wingman0336: structuredClone(s.wingman0336),
    partMutes: structuredClone(s.partMutes ?? []),
    partSolos: structuredClone(s.partSolos ?? []),
    partColors: structuredClone(s.partColors ?? {}),
    rowLabelMode: s.rowLabelMode ?? 'B',
  };
}

let isRestoringUndo = false;
let sidecarHistoryHydrated = false;

interface Store {
  state: UnitState; mode: Mode; unitUrl: string; status: string;
  selectedTrack: number; selectedPad: number; playheadBeat: number; activePad: number | null;
  files: FileNode[];
  helperStatus: string; log: string[]; lastResult: LastResult | null;
  shiftHeld: boolean; shiftStatus: string; padBankStatus: string; sequenceFlash: string | null;
  lastSeenAt: number | null; autoFollowMpc: boolean;
  undoStack: UndoEntry[]; redoStack: UndoEntry[];
  canUndo: () => boolean; canRedo: () => boolean;
  undoCompanion: () => void; redoCompanion: () => void;
  setShift: (v: boolean) => void; setAutoFollowMpc: (v: boolean) => void; shiftHold: (action: 'down' | 'up' | 'heartbeat') => void; padBankHold: (action: 'down' | 'up' | 'heartbeat') => void; remoteTap: (key: string) => void;
  remoteControl: (key: string, value: number) => void;
  remoteEncoder: (steps: number) => void;
  setUnitUrl: (v: string) => void;
  applyState: (raw: unknown) => void; note: (m: string) => void; clearLog: () => void;
  dismissResult: () => void;
  command: (cmd: Record<string, unknown>, apply: (s: UnitState) => UnitState,
    onResult?: (result: CommandResult, s: UnitState) => UnitState) => Promise<CommandResult | null>;
  play: () => void; stop: () => void; stopAll: () => void; setBpm: (bpm: number) => void; selectSequence: (n: number) => void;
  setSequenceBars: (bars: number) => void;
  triggerPad: (id: number, bankChoice?: boolean) => void; selectTrack: (id: number) => void; selectPad: (id: number) => void;
  setTrack: (id: number, patch: Partial<Track>) => void;
  renameTrack: (id: number, name: string) => void;
  duplicateTrack: (id: number) => number;
  clearTrack: (id: number) => void;
  addNote: (trackId: number, pad: number, step: number) => void;
  removeNote: (trackId: number, noteId: string) => void;
  toggleNote: (trackId: number, pad: number, step: number) => boolean;
  moveNote: (trackId: number, noteId: string, toStep: number, toPad: number) => void;
  setPadVolume: (id: number, volume: number) => void;
  setPadSample: (id: number, patch: Partial<PadSample>) => void;
  setChop: (patch: Partial<ChopState>) => void;
  detectChop: () => Promise<string | null>;
  nudgeSlice: (sliceId: string, deltaMs: number) => void;
  assignSlice: (sliceId: string, pad: number | null) => void;
  autoAssignChop: (plan?: { sliceId: string; bank: string; pad: number }[]) => void;
  setTuner: (patch: Partial<TunerState>) => void;
  setMetronome: (patch: Partial<MetronomeState>) => void;
  setPage: (page: PageId) => void;
  setTrackSelection: (patch: Partial<TrackViewState>) => void;
  applySelectionFades: (preview?: boolean) => void;
  setNoteProbability: (track: number, probability: number, preview?: boolean) => void;
  undoPhase3: () => void;
  setQuantize: (patch: Partial<QuantizeState>) => void;
  quantizeNotes: (kind: 'quantize' | 'humanize' | 'spread', preview?: boolean) => void;
  createSequence: () => void;
  renameSequence: (id: number, name: string) => void;
  duplicateSequence: (id: number) => void;
  deleteSequence: (id: number) => void;
  addSongStep: (sequence: number) => void;
  addSongStepAtPlayhead: () => void;
  duplicateSongStep: (stepId: number) => void;
  removeSongStep: (stepId: number) => void;
  moveSongStep: (stepId: number, toIndex: number) => void;
  updateSongStep: (stepId: number,
    patch: { repeats?: number; overrideBars?: number; tempoBpm?: number; sequence?: number; cellMutes?: number[]; color?: string }) => void;
  toggleCellMute: (stepId: number, trackId: number) => void;
  fileInspector: FileInspectorBridge;
  setFileInspector: (patch: Partial<FileInspectorBridge>) => void;
  selectProjectTrack: (trackIndex: number) => void;
  selectSongPart: (partKey: string) => void;
  setPartMute: (partKey: string, muted: boolean) => void;
  setPartSolo: (partKey: string, soloed: boolean) => void;
  setPartColor: (partKey: string, color: string) => void;
  setCellPartMute: (stepId: number, partKey: string, muted: boolean) => void;
  setCellPartColor: (stepId: number, partKey: string, color: string) => void;
  setPartVolume: (trackIndex: number, padIdx: number, partKey: string, volume: number) => void;
  setRowLabelMode: (mode: 'A' | 'B') => void;
  setSongLoop: (patch: { loopEnabled?: boolean; braceStartBar?: number; braceLengthBars?: number }) => void;
  seekSongPlayhead: (bar: number) => void;
  selectSongStep: (stepId: number) => void;
  clearSong: () => void;
  setSongFromHistory: (steps: SongStep[]) => void;
  playSong: () => void;
  playSongFromPlayhead: () => void;
  stopSong: () => void;
  setMutes: (mutes: Record<number, boolean>) => void;
  setSolo: (track: number, solo: boolean) => void;
  clearMutes: () => void;
  addAutomationPoint: (track: number, param: string, tick: number,
    value: number, name?: string, type?: string, owner?: string) => void;
  eraseAutomation: (track: number, param: string, startTick: number, endTick: number) => void;
  previewAutomationErase: (track: number, param: string, startTick: number, endTick: number) => void;
  clearAutomationLane: (track: number, param: string) => void;
  remoteTapShift: (key: string) => void;
  setRouting: (patch: Partial<UnitState['routing']>) => void;
  setPlayhead: (beat: number) => void;
  setHelperStatus: (s: string, present?: boolean) => void;
  connect: () => Promise<void>;
}

let ws: WebSocket | null = null;
let cancelClickPreview: (() => void) | null = null;
const stopClickPreview = () => { cancelClickPreview?.(); cancelClickPreview = null; };

// 0.3.34 item 38: numeric clamp to range with a warning on clamp, and
// identity check against the real current unit state with a warning on
// missing identity.
function clampWarn(v: number, lo: number, hi: number, label: string,
    get: () => Store): number {
  const c = clamp(v, lo, hi);
  if (c !== v) get().note(`${label} clamped to ${lo}..${hi} (was ${v}).`);
  return c;
}
function identityWarn(kind: string, id: number, exists: boolean,
    get: () => Store): void {
  if (!exists) get().note(`${kind} ${id} is not in the current unit state.`);
}
let commandSeq = 0;
let pollTimer: number | null = null;
let bankPollTimer: number | null = null;
let bankPollBusy = false;
let reconnectTimer: number | null = null;
let noteSeq = 0;
const newNoteId = () => `n-${Date.now().toString(36)}-${++noteSeq}`;
const wireNoteId = (id: string): number | string => (/^\d+$/.test(id) ? Number(id) : id);

function scheduleReconnect() {
  if (reconnectTimer || typeof window === 'undefined') return;
  reconnectTimer = window.setTimeout(() => {
    reconnectTimer = null;
    const s = useStore.getState();
    if (s.mode !== 'connected') void s.connect();
  }, 4000);
}

// Disconnected: tear down timers/event stream (item 42), show
// Disconnected, auto-retry every 4 s behind the disabled screen.
function goDisconnected(status: string) {
  stopClickPreview();
  if (pollTimer) { window.clearInterval(pollTimer); pollTimer = null; }
  if (bankPollTimer) { window.clearInterval(bankPollTimer); bankPollTimer = null; }
  ws?.close();
  ws = null;
  // 0.3.34 item 42: held local leases (SHIFT) are torn down with the
  // connection; the helper watchdog releases the unit-side lease.
  useStore.setState({ mode: 'disconnected', status, playheadBeat: 0, shiftHeld: false });
  bankPollBusy = false;
  scheduleReconnect();
}

export const useStore = create<Store>((set, get) => ({
  state: normalizeState({}), mode: 'disconnected',
  // 0.3.34 item 36: companion is HTTPS only; no HTTP fallback port.
  unitUrl: typeof window !== 'undefined' && window.location.protocol.startsWith('http')
    ? window.location.origin : 'https://192.168.155.1:7443',
  status: 'Connecting to unit…',
  selectedTrack: 1, selectedPad: 1, playheadBeat: 0, activePad: null,
  files: [],
  helperStatus: 'Not checked yet',
  log: ['Connecting to the unit automatically; auto-retry every 4 s while disconnected.'],
  lastResult: null, shiftHeld: false,
  shiftStatus: 'SHIFT status not confirmed yet', padBankStatus: 'PAD BANK status not confirmed yet', sequenceFlash: null,
  lastSeenAt: null,
  autoFollowMpc: (() => {
    try { return typeof window !== 'undefined' && window.localStorage.getItem('wingman-auto-follow-mpc') !== '0'; }
    catch { return true; }
  })(),
  undoStack: [],
  redoStack: [],
  fileInspector: { uploads: [], trash: [], snapshots: [] },
  setFileInspector: (patch) => set((s) => ({ fileInspector: { ...s.fileInspector, ...patch } })),
  canUndo: () => get().undoStack.length > 0,
  canRedo: () => get().redoStack.length > 0,
  undoCompanion: () => {
    const { state, undoStack, redoStack } = get();
    if (state.sidecarSyncStatus !== 'ok' && state.sidecarSyncStatus !== 'none' && undoStack.length === 0) {
      get().note(state.sidecarSyncWarning || 'Undo turned off due to sidecar sync mismatch.');
      return;
    }
    if (undoStack.length === 0) return;
    const entry = undoStack[undoStack.length - 1];
    const nextUndo = undoStack.slice(0, -1);
    const nextRedo = [...redoStack, entry].slice(-40);
    const target = entry.before;
    const prevIdx = state.song.findIndex((x) => x.id === state.songSelected);
    let nextSelected = target.songSelected;
    if (target.song.length === 0) nextSelected = 0;
    else if (!target.song.some((x) => x.id === nextSelected)) {
      const idx = clamp(prevIdx >= 0 ? prevIdx : 0, 0, target.song.length - 1);
      nextSelected = target.song[idx].id;
    }
    const applySnap = (s: UnitState): UnitState => {
      s.song = structuredClone(target.song);
      s.songSelected = nextSelected;
      s.songPlayheadBar = target.songPlayheadBar;
      s.songLoopEnabled = target.songLoopEnabled;
      s.songBraceStartBar = target.songBraceStartBar;
      s.songBraceLengthBars = target.songBraceLengthBars;
      s.transport.bpm = target.transport.bpm;
      s.transport.sequence = target.transport.sequence;
      s.transport.bars = target.transport.bars;
      s.tracks = structuredClone(target.tracks);
      target.pads.forEach((ps, i) => { if (s.pads[i]) s.pads[i].sample = structuredClone(ps); });
      s.sequences = structuredClone(target.sequences);
      s.metronome = structuredClone(target.metronome);
      s.trackView = structuredClone(target.trackView);
      s.quantize = structuredClone(target.quantize);
      s.routing = structuredClone(target.routing);
      s.wingman0336 = structuredClone(target.wingman0336);
      if (target.partMutes !== undefined) s.partMutes = structuredClone(target.partMutes);
      if (target.partSolos !== undefined) s.partSolos = structuredClone(target.partSolos);
      if (target.partColors !== undefined) s.partColors = structuredClone(target.partColors);
      if (target.rowLabelMode !== undefined) s.rowLabelMode = target.rowLabelMode;
      return s;
    };
    set((s) => ({ undoStack: nextUndo, redoStack: nextRedo, state: applySnap(structuredClone(s.state)) }));
    isRestoringUndo = true;
    Promise.all([
      get().command({
        type: 'set_song_chain',
        steps: target.song,
        loopEnabled: target.songLoopEnabled,
        braceStartBar: target.songBraceStartBar,
        braceLengthBars: target.songBraceLengthBars,
        playheadBar: target.songPlayheadBar,
        selected: nextSelected,
      }, (s) => s),
      get().command({
        type: 'set_mutes',
        mutes: Object.fromEntries(target.tracks.map((t) => [t.id, t.mute])),
        solo: Object.fromEntries(target.tracks.map((t) => [t.id, t.solo])),
      }, (s) => s),
      get().command({ type: 'set_bpm', bpm: target.transport.bpm }, (s) => s),
      ...target.tracks.map((t) =>
        get().command({ type: 'set_track_volume', track: t.id, volume: t.volume }, (s) => s)),
      get().command({
        type: 'set_companion_undo_history',
        history: { past: nextUndo, future: nextRedo },
      }, (s) => s),
    ]).finally(() => {
      isRestoringUndo = false;
      get().note(`Undo: ${entry.label}`);
    });
  },
  redoCompanion: () => {
    const { state, undoStack, redoStack } = get();
    if (redoStack.length === 0) return;
    const entry = redoStack[redoStack.length - 1];
    const nextRedo = redoStack.slice(0, -1);
    const nextUndo = [...undoStack, entry].slice(-40);
    const target = entry.after;
    const prevIdx = state.song.findIndex((x) => x.id === state.songSelected);
    let nextSelected = target.songSelected;
    if (target.song.length === 0) nextSelected = 0;
    else if (!target.song.some((x) => x.id === nextSelected)) {
      const idx = clamp(prevIdx >= 0 ? prevIdx : 0, 0, target.song.length - 1);
      nextSelected = target.song[idx].id;
    }
    const applySnap = (s: UnitState): UnitState => {
      s.song = structuredClone(target.song);
      s.songSelected = nextSelected;
      s.songPlayheadBar = target.songPlayheadBar;
      s.songLoopEnabled = target.songLoopEnabled;
      s.songBraceStartBar = target.songBraceStartBar;
      s.songBraceLengthBars = target.songBraceLengthBars;
      s.transport.bpm = target.transport.bpm;
      s.transport.sequence = target.transport.sequence;
      s.transport.bars = target.transport.bars;
      s.tracks = structuredClone(target.tracks);
      target.pads.forEach((ps, i) => { if (s.pads[i]) s.pads[i].sample = structuredClone(ps); });
      s.sequences = structuredClone(target.sequences);
      s.metronome = structuredClone(target.metronome);
      s.trackView = structuredClone(target.trackView);
      s.quantize = structuredClone(target.quantize);
      s.routing = structuredClone(target.routing);
      s.wingman0336 = structuredClone(target.wingman0336);
      if (target.partMutes !== undefined) s.partMutes = structuredClone(target.partMutes);
      if (target.partSolos !== undefined) s.partSolos = structuredClone(target.partSolos);
      if (target.partColors !== undefined) s.partColors = structuredClone(target.partColors);
      if (target.rowLabelMode !== undefined) s.rowLabelMode = target.rowLabelMode;
      return s;
    };
    set((s) => ({ undoStack: nextUndo, redoStack: nextRedo, state: applySnap(structuredClone(s.state)) }));
    isRestoringUndo = true;
    Promise.all([
      get().command({
        type: 'set_song_chain',
        steps: target.song,
        loopEnabled: target.songLoopEnabled,
        braceStartBar: target.songBraceStartBar,
        braceLengthBars: target.songBraceLengthBars,
        playheadBar: target.songPlayheadBar,
        selected: nextSelected,
      }, (s) => s),
      get().command({
        type: 'set_mutes',
        mutes: Object.fromEntries(target.tracks.map((t) => [t.id, t.mute])),
        solo: Object.fromEntries(target.tracks.map((t) => [t.id, t.solo])),
      }, (s) => s),
      get().command({ type: 'set_bpm', bpm: target.transport.bpm }, (s) => s),
      ...target.tracks.map((t) =>
        get().command({ type: 'set_track_volume', track: t.id, volume: t.volume }, (s) => s)),
      get().command({
        type: 'set_companion_undo_history',
        history: { past: nextUndo, future: nextRedo },
      }, (s) => s),
    ]).finally(() => {
      isRestoringUndo = false;
      get().note(`Redo: ${entry.label}`);
    });
  },
  setShift: (shiftHeld) => set({ shiftHeld }),
  setAutoFollowMpc: (autoFollowMpc) => {
    try { window.localStorage.setItem('wingman-auto-follow-mpc', autoFollowMpc ? '1' : '0'); }
    catch { /* companion-only preference */ }
    set((s) => ({
      autoFollowMpc,
      state: autoFollowMpc && (s.state.songOverlayOpen || s.state.mpcPage !== s.state.companionPage)
        ? { ...s.state, companionPage: s.state.songOverlayOpen ? 'song' : s.state.mpcPage }
        : s.state,
    }));
    if (get().mode === 'connected') {
      void get().command(
        { type: 'set_follow_unit', followUnit: autoFollowMpc },
        (s) => s,
      );
    }
  },
  // True held SHIFT (0.3.19): down/up/heartbeat lease to the
  // helper. While held, taps go as themselves; stock applies
  // its own SHIFT meaning. No short wrap is sent any more.
  // 0.3.26: shiftStatus reflects the confirmed service result
  // (trigger write confirmed), never local lock state alone.
  shiftHold: (action) => {
    if (action !== 'heartbeat')
      set({ shiftStatus: `SHIFT ${action} sent, waiting for service confirmation…` });
    void get().command({ type: 'shift_hold', action }, (s) => s)
      .then((result) => {
        if (action === 'heartbeat') {
          if (!result || !result.ok)
            set({ shiftStatus: 'SHIFT heartbeat not confirmed; watchdog will release SHIFT if renewals keep failing' });
          return;
        }
        const detail = result?.result as { confirmed?: boolean } | undefined;
        if (result?.ok && detail?.confirmed) {
          const msg = action === 'down'
            ? 'SHIFT down confirmed by service; stock labels should show SHIFT-held meanings'
            : 'SHIFT up confirmed by service; stock labels should return to normal';
          set({ shiftStatus: msg }); get().note(msg);
        } else {
          const why = result?.error ?? result?.reason ?? 'no response from unit';
          const msg = `SHIFT ${action} NOT confirmed: ${why}`;
          set({ shiftStatus: msg }); get().note(msg);
        }
      });
  },
  padBankHold: (action) => {
    if(action!=='heartbeat') set({padBankStatus:`PAD BANK ${action} sent, waiting for service confirmation…`});
    void get().command({type:'pad_bank_hold',action},(s)=>s).then((result)=>{
      if(action==='heartbeat'){if(!result||!result.ok)set({padBankStatus:'PAD BANK heartbeat not confirmed; watchdog will release if renewals keep failing'});return;}
      const detail=result?.result as {confirmed?:boolean;letter?:string}|undefined;
      const msg=result?.ok&&detail?.confirmed?`PAD BANK ${action} confirmed by service; device bank ${detail.letter??'unknown'} from stock LED truth`:`PAD BANK ${action} NOT confirmed: ${result?.error??result?.reason??'no response from unit'}`;
      set({padBankStatus:msg});get().note(msg);
    });
  },
  remoteTap: (key) => {
    void get().command({ type: 'remote_tap', key, shift: false }, (s) => s);
    get().note(`Remote tap: ${key}${get().shiftHeld ? ' with SHIFT truly held' : ''} (trigger sent, hardware verify pending)`);
  },
  remoteTapShift: (key) => {
    // One-tap SHIFT combo strip: same remote_tap shift route the
    // Mirror uses, sent as shift+<key> in one command.
    void get().command({ type: 'remote_tap', key: `shift+${key}` }, (s) => s);
    get().note(`SHIFT + ${key} one-tap combo sent (trigger sent, hardware verify pending)`);
  },
  remoteControl: (key, value) => {
    void get().command({ type: 'remote_control', key, value }, (s) => s);
    get().note(`Remote ${key}: ${Math.round(value * 127)} (trigger sent, hardware verify pending)`);
  },
  remoteEncoder: (steps) => {
    void get().command({ type: 'remote_control', key: 'encoder', steps }, (s) => s);
    get().note(`Remote encoder: ${steps > 0 ? '+' : ''}${steps} clicks (trigger sent, hardware verify pending)`);
  },
  setUnitUrl: (v) => set({ unitUrl: v }),
  // Merge a pushed snapshot over the local model: fields the service does
  // not report (chop settings, tuner) keep their local values.
  applyState: (raw) => set((s) => {
    const state = normalizeState(raw, s.state);
    const rawObj = raw && typeof raw === 'object' ? (raw as Record<string, unknown>) : {};
    if (s.autoFollowMpc) {
      if (state.songOverlayOpen) {
        state.companionPage = 'song';
      } else if (rawObj.companionPage === undefined && (s.state.songOverlayOpen || state.mpcPage !== s.state.mpcPage) && state.companionPage !== state.mpcPage) {
        state.companionPage = state.mpcPage;
      }
    }
    if (state.loadedProjectPath !== s.state.loadedProjectPath) {
      sidecarHistoryHydrated = false;
      if (state.song.length === 0) state.songSelected = 0;
      else if (!state.song.some((st) => st.id === state.songSelected)) state.songSelected = state.song[0].id;
    }
    let undoPatch: Partial<{ undoStack: UndoEntry[]; redoStack: UndoEntry[] }> = {};
    if (state.sidecarSyncStatus === 'mismatch' || state.sidecarSyncStatus === 'missing_fingerprint' || state.sidecarSyncStatus === 'damaged') {
      sidecarHistoryHydrated = false;
      undoPatch = { undoStack: [], redoStack: [] };
    } else if (!sidecarHistoryHydrated && state.sidecarSyncStatus === 'ok' && rawObj.companionUndoHistory && typeof rawObj.companionUndoHistory === 'object') {
      const h = rawObj.companionUndoHistory as { past?: unknown; future?: unknown };
      const past = Array.isArray(h.past) ? (h.past as UndoEntry[]) : [];
      const future = Array.isArray(h.future) ? (h.future as UndoEntry[]) : [];
      if (past.length > 0 || future.length > 0) {
        sidecarHistoryHydrated = true;
        undoPatch = { undoStack: past.slice(-40), redoStack: future.slice(-40) };
      }
    }
    const hasSelection = Boolean(raw && typeof raw === 'object' && 'selection' in (raw as object));
    return {
      state,
      ...undoPatch,
      ...(hasSelection && state.tracks.some((t) => t.id === state.selection.track)
        ? { selectedTrack: state.selection.track, selectedPad: state.selection.pad }
        : {}),
    };
  }),
  note: (m) => {
    const ts = new Date().toLocaleTimeString([], { hour12: false });
    set((s) => ({ log: [`[${ts}] ${m}`, ...s.log].slice(0, 200) }));
  },
  clearLog: () => set({ log: [] }),
  dismissResult: () => set({ lastResult: null }),

  command: (cmd, apply, onResult) => {
    const type = String(cmd.type ?? cmd.command ?? 'command');
    const sourceId = typeof cmd._sourceId === 'string' ? cmd._sourceId : undefined;
    const sourceColor = typeof cmd._sourceColor === 'string' ? (cmd._sourceColor as SourceColorKind) : undefined;
    const seq = ++commandSeq;
    const t0 = typeof performance !== 'undefined' ? performance.now() : Date.now();
    // Rollback target for item 40: previous unit state, restored
    // when a connected command fails and the connection held.
    const before = structuredClone(get().state);
    // Optimistic local model update; the banner reports sent status.
    set((s) => ({ state: apply(structuredClone(s.state)) }));
    if (get().mode !== 'connected') {
      const result: CommandResult = {
        ok: false, command: type, applied: false, modelUpdated: false,
        error: 'disconnected',
        reason: 'Disconnected — the companion is disabled until the unit is connected.',
      };
      // Roll the optimistic change back; nothing reached a unit.
      set({ state: before, lastResult: { ...result, at: Date.now() } });
      blackboxPush({ at: Date.now(), command: type, ok: false, error: 'disconnected', sourceId, sourceColor });
      return Promise.resolve(result);
    }
    const cleanCmd = { ...cmd };
    delete cleanCmd._sourceId;
    delete cleanCmd._sourceColor;
    return sendCommand(get().unitUrl, DESTRUCTIVE_COMMANDS.has(type)
      ? { ...cleanCmd, confirm: true } : cleanCmd)
      .then((result) => {
        const durationMs = Math.round((typeof performance !== 'undefined' ? performance.now() : Date.now()) - t0);
        if (seq !== commandSeq) return result; // a newer command superseded this one
        set((s) => {
          // Server state wins for fields it reports; fields it omits keep
          // the local model values (see normalizeState).
          let state = result.state !== undefined ? normalizeState(result.state, s.state) : s.state;
          if (onResult) state = onResult(result, structuredClone(state));
          if (s.autoFollowMpc && type !== 'set_companion_page') {
            if (state.songOverlayOpen) {
              state.companionPage = 'song';
            } else if ((s.state.songOverlayOpen || state.mpcPage !== s.state.mpcPage) && state.companionPage !== state.mpcPage) {
              state.companionPage = state.mpcPage;
            }
          }
          const hasSelection = Boolean(result.state && typeof result.state === 'object'
            && 'selection' in (result.state as object));
          return {
            lastResult: { ...result, at: Date.now() },
            state,
            ...(hasSelection && state.tracks.some((t) => t.id === state.selection.track)
              ? { selectedTrack: state.selection.track, selectedPad: state.selection.pad }
              : {}),
          };
        });
        if (!result.ok) get().note(`${type} rejected: ${result.error ?? 'unknown error'}`);
        else if (result.warning) get().note(result.warning);
        if (result.ok && !isRestoringUndo && !cmd.preview && !NON_UNDO_COMMANDS.has(type)) {
          const beforeSnap = pickUndoSnapshot(before);
          const afterSnap = pickUndoSnapshot(get().state);
          if (JSON.stringify(beforeSnap) !== JSON.stringify(afterSnap)) {
            const nextUndo = [...get().undoStack, { label: type, before: beforeSnap, after: afterSnap }].slice(-40);
            set({ undoStack: nextUndo, redoStack: [] });
            void sendCommand(get().unitUrl, {
              type: 'set_companion_undo_history',
              history: { past: nextUndo, future: [] },
            }).catch(() => { /* sidecar sync best-effort */ });
          }
        }
        blackboxPush({
          at: Date.now(), command: type, ok: result.ok,
          error: result.ok ? undefined : result.error,
          sourceId, sourceColor, durationMs, slow: durationMs >= 50,
        });
        return result;
      })
      .catch((e: Error) => {
        const durationMs = Math.round((typeof performance !== 'undefined' ? performance.now() : Date.now()) - t0);
        if (seq === commandSeq) {
          // Item 40: roll the local change back to the previous unit
          // state, show the warning, stay connected unless the
          // connection itself failed.
          const stillConnected = get().mode === 'connected';
          set({
            state: before,
            lastResult: {
              ok: false, command: type, applied: false, modelUpdated: false, at: Date.now(),
              error: e.message,
              reason: stillConnected
                ? 'Command did not reach the unit; rolled back to the previous unit state.'
                : 'Connection failed; rolled back to the previous unit state.',
            },
          });
          get().note(e.message);
        }
        blackboxPush({ at: Date.now(), command: type, ok: false, error: e.message, sourceId, sourceColor, durationMs, slow: durationMs >= 50 });
        return null;
      });
  },

  play: () => {
    const { metronome, transport } = get().state;
    // F19 browser preview: count-in clicks, then the playhead click
    // in App takes over. Browser audio only; unit click is monitor-only.
    if (metronome.on && metronome.global
      && metronome.sources.sequence && metronome.countInBars > 0) {
      stopClickPreview();
      cancelClickPreview = previewMetronomeSchedule(
        transport.bpm, 0, metronome.countInBars, metronome.volume);
    }
    void get().command({ type: 'play' }, (s) => {
      s.transport.playing = true; s.songPlaying = false; return s;
    });
  },
  stop: () => {
    stopClickPreview();
    set({ playheadBeat: 0 });
    void get().command({ type: 'stop' }, (s) => {
      s.transport.playing = false; s.songPlaying = false; return s;
    });
  },
  stopAll: () => {
    stopClickPreview(); set({ playheadBeat: 0 });
    void get().command({ type: 'stop_all' }, (s) => {
      s.transport.playing = false; s.songPlaying = false; return s;
    });
    get().note('Stop-all (double-press Stop): transport stop + all-sound-off.');
  },
  setBpm: (bpm) => {
    const v = clampWarn(Math.round(bpm) || 92, 30, 300, 'BPM', get);
    void get().command({ type: 'set_bpm', bpm: v }, (s) => { s.transport.bpm = v; return s; });
  },
  selectSequence: (n) => {
    const name = get().state.sequences.find((q) => q.id === n)?.name ?? `Sequence ${n}`;
    set({ sequenceFlash: `Sequence: ${name}` });
    window.setTimeout(() => { if (get().sequenceFlash === `Sequence: ${name}`) set({ sequenceFlash: null }); }, 1600);
    void get().command({ type: 'select_sequence', sequence: n }, (s) => {
      // F17/F18: store live bars/mutes on the outgoing sequence,
      // recall the incoming sequence's bars and mutes.
      const outgoing = s.sequences.find((q) => q.id === s.transport.sequence);
      if (outgoing) {
        outgoing.bars = s.transport.bars;
        outgoing.mutes = Object.fromEntries(s.tracks.map((t) => [t.id, t.mute]));
      }
      s.transport.sequence = n;
      const incoming = s.sequences.find((q) => q.id === n);
      if (incoming) {
        s.transport.bars = incoming.bars;
        for (const t of s.tracks) t.mute = incoming.mutes[t.id] ?? false;
      }
      return s;
    });
  },
  setSequenceBars: (bars) => {
    const v = clampWarn(Math.round(bars), 1, 64, 'sequence bars', get);
    void get().command({ type: 'set_sequence_bars', bars: v }, (s) => {
      s.transport.bars = v;
      const seq = s.sequences.find((q) => q.id === s.transport.sequence);
      if (seq) seq.bars = v;
      return s;
    });
  },
  triggerPad: (id, bankChoice=false) => {
    // 0.3.34 item 1: SHIFT+PAD is sent as-is; no local refusal block.
    const pad = get().state.pads.find((p) => p.id === id);
    set(bankChoice?{activePad:id}:{selectedPad:id,activePad:id});
    window.setTimeout(() => { if (get().activePad === id) set({ activePad: null }); }, 180);
    if (!bankChoice) {
      // 0.3.34 item 28: real sample audition; no placeholder tone.
      if (pad?.sample.path) {
        const smp = pad.sample;
        const dur = smp.durationSec;
        const startSec = dur > 0 ? smp.trimStart * dur : 0;
        const endSec = dur > 0 ? smp.trimEnd * dur : 0;
        void auditionSample(get().unitUrl, smp.path, startSec, endSec,
          pad.volume)
          .then((err) => { if (err) get().note(err); });
      }
      // F19: pad trigger also starts the global click (browser
      // preview: count-in + one bar, kick odd / snare even).
      const { metronome, transport } = get().state;
      if (metronome.on && metronome.global && metronome.sources.pads) {
        stopClickPreview();
        cancelClickPreview = previewMetronomeSchedule(
          transport.bpm, 1, metronome.countInBars, metronome.volume);
      }
    }
    void get().command({ type: 'trigger_pad', pad: id, bankChoice }, (s) => s);
  },
  selectTrack: (id) => {
    set({ selectedTrack: id });
    void get().command({ type: 'select_track', track: id }, (s) => s);
  },
  selectPad: (id) => {
    set({ selectedPad: id });
    void get().command({ type: 'select_pad', pad: id }, (s) => s);
  },

  setTrack: (id, patch) => {
    const apply = (s: UnitState) => {
      const t = s.tracks.find((x) => x.id === id);
      if (t) Object.assign(t, patch);
      if (patch.mute !== undefined) {
        const seq = s.sequences.find((q) => q.id === s.transport.sequence);
        if (seq) seq.mutes[id] = patch.mute;
      }
      return s;
    };
    if (patch.volume !== undefined) {
      // 0.3.34 item 38: clamp + identity check.
      const v = clampWarn(patch.volume, 0, 1, `track ${id} volume`, get);
      identityWarn('Track', id, get().state.tracks.some((t) => t.id === id), get);
      void get().command({ type: 'set_track_volume', track: id, volume: v }, apply);
    }
    else if (patch.mute !== undefined) void get().command({ type: 'set_mute', track: id, mute: patch.mute }, apply);
    else if (patch.solo !== undefined) void get().command({ type: 'set_solo', track: id, solo: patch.solo }, apply);
    else if (patch.pan !== undefined) {
      const v = clampWarn(patch.pan, -1, 1, `track ${id} pan`, get);
      identityWarn('Track', id, get().state.tracks.some((t) => t.id === id), get);
      void get().command({ type: 'set_track_pan', track: id, pan: v }, apply);
    }
    else if (patch.name !== undefined) void get().command({ type: 'rename_track', track: id, name: patch.name }, apply);
    else if (patch.color !== undefined) void get().command({ type: 'set_track_color', track: id, color: patch.color }, apply);
    else void get().command({ type: 'set_parameter', name: `track.${id}`, value: patch }, apply);
  },
  renameTrack: (id, name) => {
    const clean = name.trim().slice(0, 40);
    if (!clean) { get().note('Track name cannot be empty.'); return; }
    void get().command({ type: 'rename_track', track: id, name: clean }, (s) => {
      const t = s.tracks.find((x) => x.id === id);
      if (t) t.name = clean;
      return s;
    });
    get().note(`Track ${id} renamed to “${clean}” (model).`);
  },
  duplicateTrack: (id) => {
    const newId = Math.max(0, ...get().state.tracks.map((t) => t.id)) + 1;
    void get().command({ type: 'duplicate_track', track: id }, (s) => {
      const from = s.tracks.find((x) => x.id === id);
      if (from) {
        const copy: Track = structuredClone(from);
        copy.id = newId;
        copy.name = `${from.name} copy`.slice(0, 40);
        copy.solo = false;
        copy.notes = from.notes.map((n) => ({ ...n, id: newNoteId() }));
        copy.automation = from.automation.map((a) => ({ ...a, id: newNoteId() }));
        s.tracks.splice(s.tracks.indexOf(from) + 1, 0, copy);
        s.selection.track = newId;
      }
      return s;
    });
    set({ selectedTrack: newId });
    get().note(`Track ${id} duplicated as new track ${newId} (model).`);
    return newId;
  },
  clearTrack: (id) => {
    void get().command({ type: 'clear_track', track: id, confirm: true }, (s) => {
      const t = s.tracks.find((x) => x.id === id);
      if (t) { t.notes = []; t.sample = ''; }
      return s;
    });
    get().note(`Track ${id} notes cleared (model).`);
  },

  addNote: (trackId, pad, step) => {
    const q = get().state.quantize;
    let startTick = step * 24;
    if (q.recQuantizeEnabled) {
      // F05 rec quantize (local mirror of the service math).
      const slot = Math.floor(startTick / q.gridTicks + 0.5);
      let target = slot * q.gridTicks;
      if (slot % 2 !== 0) target += q.swing * q.gridTicks;
      startTick = Math.round(startTick + (target - startTick) * q.strength);
    }
    const note: Note = {
      id: newNoteId(), pad, step: Math.floor(startTick / 24),
      pitch: PAD_PITCH[pad - 1],
      velocity: 0.85, lengthSteps: 1,
      startTick, lengthTicks: 24, fadeInTicks: 0, fadeOutTicks: 0,
      probability: 1,
    };
    void get().command({
      type: 'add_note', track: trackId, pad, step, startTick,
      velocity: Math.round(note.velocity * 127), lengthSteps: note.lengthSteps,
    }, (s) => {
      const t = s.tracks.find((x) => x.id === trackId);
      if (t && !t.notes.some((n) => n.pad === pad && n.step === note.step)) t.notes.push(note);
      return s;
    });
  },
  removeNote: (trackId, noteId) => {
    void get().command(
      { type: 'remove_note', track: trackId, noteId: wireNoteId(noteId) },
      (s) => {
        const t = s.tracks.find((x) => x.id === trackId);
        if (t) t.notes = t.notes.filter((n) => n.id !== noteId);
        return s;
      },
    );
  },
  toggleNote: (trackId, pad, step) => {
    const existing = get().state.tracks.find((t) => t.id === trackId)
      ?.notes.find((n) => n.pad === pad && n.step === step);
    if (existing) { get().removeNote(trackId, existing.id); return false; }
    get().addNote(trackId, pad, step);
    return true;
  },
  moveNote: (trackId, noteId, toStep, toPad) => {
    const track = get().state.tracks.find((t) => t.id === trackId);
    const from = track?.notes.find((n) => n.id === noteId);
    if (!from || (from.step === toStep && from.pad === toPad)) return;
    if (track?.notes.some((n) => n.id !== noteId && n.pad === toPad && n.step === toStep)) {
      get().note(`Pad ${toPad} step ${toStep + 1} already has a note — move refused.`);
      return;
    }
    void get().command({
      type: 'move_note', track: trackId, noteId: wireNoteId(noteId),
      pad: toPad, step: toStep,
      fromStep: from.step, fromPad: from.pad, toStep, toPad,
    }, (s) => {
      const n = s.tracks.find((t) => t.id === trackId)?.notes.find((x) => x.id === noteId);
      if (n) {
        n.step = toStep; n.startTick = toStep * 24;
        n.pad = toPad; n.pitch = PAD_PITCH[toPad - 1];
      }
      return s;
    });
  },

  setPadVolume: (id, volume) => {
    // 0.3.34 item 38: clamp + identity check.
    const v = clampWarn(volume, 0, 1, `pad ${id} volume`, get);
    identityWarn('Pad', id, get().state.pads.some((p) => p.id === id), get);
    void get().command({ type: 'set_pad_volume', pad: id, volume: v }, (s) => {
      const p = s.pads.find((x) => x.id === id);
      if (p) p.volume = v;
      return s;
    });
  },
  setPadSample: (id, patch) => {
    // Keep trim points ordered and inside the sample.
    const clean = { ...patch };
    const cur = get().state.pads.find((p) => p.id === id)?.sample;
    if (cur) {
      const start = clamp(clean.trimStart ?? cur.trimStart, 0, 1);
      const end = clamp(clean.trimEnd ?? cur.trimEnd, 0, 1);
      if (clean.trimStart !== undefined) clean.trimStart = Math.min(start, end - 0.001);
      if (clean.trimEnd !== undefined) clean.trimEnd = Math.max(end, start + 0.001);
      // Keep the frame trim in step with the normalised trim.
      const totalFrames = cur.durationSec > 0 ? cur.durationSec * 44100 : 0;
      if (totalFrames > 0) {
        if (clean.trimStart !== undefined) clean.startSample = Math.round(clean.trimStart * totalFrames);
        if (clean.trimEnd !== undefined) clean.endSample = Math.round(clean.trimEnd * totalFrames);
      }
    }
    const apply = (s: UnitState) => {
      const p = s.pads.find((x) => x.id === id); if (p) Object.assign(p.sample, clean); return s;
    };
    // Map onto the service's per-setting sample commands (F09).
    if (clean.trimStart !== undefined || clean.trimEnd !== undefined) {
      const totalFrames = (cur?.durationSec ?? 0) * 44100;
      void get().command({
        type: 'set_sample_trim', pad: id,
        start: clean.startSample ?? cur?.startSample ?? Math.round((clean.trimStart ?? 0) * totalFrames),
        end: clean.endSample ?? cur?.endSample ?? Math.round((clean.trimEnd ?? 1) * totalFrames),
        trimStart: clean.trimStart, trimEnd: clean.trimEnd,
      }, apply);
    } else if (clean.loop !== undefined) {
      void get().command({ type: 'set_sample_loop', pad: id, loop: clean.loop }, apply);
    } else if (clean.reverse !== undefined) {
      void get().command({ type: 'set_sample_reverse', pad: id, reverse: clean.reverse }, apply);
    } else if (clean.normalize !== undefined) {
      void get().command({ type: 'set_sample_normalize', pad: id, normalize: clean.normalize }, apply);
    } else if (clean.gainDb !== undefined) {
      void get().command({ type: 'set_sample_gain', pad: id, gainDb: clean.gainDb }, apply);
    } else if (clean.tuneSemitones !== undefined || clean.tuneCents !== undefined) {
      const tune = (clean.tuneSemitones ?? cur?.tuneSemitones ?? 0)
        + (clean.tuneCents ?? cur?.tuneCents ?? 0) / 100;
      void get().command({ type: 'set_sample_tune', pad: id, tuneSemitones: tune }, apply);
    } else {
      void get().command({ type: 'set_sample', pad: id, sample: { ...cur, ...clean } }, apply);
    }
  },

  // Chop settings are companion-side inputs to chop_analyze/chop_assign;
  // there is no service command for them, so they stay local.
  setChop: (patch) => set((s) => ({ state: { ...s.state, chop: { ...s.state.chop, ...patch } } })),

  detectChop: async (): Promise<string | null> => {
    // 0.3.34 item 44: connected sample fetch failure says plainly
    // "Sample fetch failed. Chop detect did not run." with a Retry;
    // previous real slices stay unchanged; no model slices ever.
    const { chop, pads } = get().state;
    const source = pads.find((p) => p.id === chop.sourcePad);
    const sourcePath = source?.sample.path || chop.sourcePath;
    const sourceName = source?.sample.name || chop.sourceName;
    const fail = 'Sample fetch failed. Chop detect did not run.';
    if (get().mode !== 'connected') return fail;
    if (!sourcePath) return fail;
    let samples: number[] | null = null;
    let sampleRate = 44100;
    try {
      const bytes = await downloadFileBytes(get().unitUrl, sourcePath);
      const ctx = new AudioContext();
      try {
        const buffer = await ctx.decodeAudioData(bytes);
        sampleRate = buffer.sampleRate;
        const frames = Math.min(buffer.length, 1_500_000);
        samples = new Array(frames).fill(0);
        for (let ch = 0; ch < buffer.numberOfChannels; ch++) {
          const data = buffer.getChannelData(ch);
          for (let i = 0; i < frames; i++) samples[i] += data[i] / buffer.numberOfChannels;
        }
      } finally {
        void ctx.close();
      }
    } catch {
      return fail;
    }
    const result = await get().command({
      type: 'chop_analyze', pad: chop.sourcePad, sample: sourcePath,
      sensitivity: chop.sensitivity, minSliceMs: chop.minSliceMs,
      samples, sampleRate,
    }, (s) => {
      s.chop.sourceName = sourceName || s.chop.sourceName;
      s.chop.sourcePath = sourcePath || s.chop.sourcePath;
      return s;
    }, (res, s) => {
      // Service-measured slices replace the previous map when present.
      const raw = (res.result as { slices?: unknown } | undefined)?.slices;
      if (Array.isArray(raw) && raw.length > 0 && samples) {
        const total = samples.length;
        s.chop.slices = raw.map((entry, i) => {
          const e = entry as { startSample?: number; endSample?: number; peak?: number; rms?: number };
          const startSample = e.startSample ?? 0;
          const endSample = e.endSample ?? total;
          return {
            id: `slice-${i + 1}`, index: i + 1, name: `Slice ${i + 1}`,
            start: clamp(startSample / total, 0, 1),
            end: clamp(endSample / total, 0, 1),
            assignedPad: null, startSample, endSample,
            peak: e.peak, rms: e.rms,
          };
        });
      }
      return s;
    });
    if (!result?.ok) return null; // banner shows the service verdict
    get().note(`Chop analyze: service returned ${get().state.chop.slices.length} slices (pure DSP on supplied samples).`);
    return null;
  },

  nudgeSlice: (sliceId, deltaMs) => {
    const { chop, pads } = get().state;
    const slice = chop.slices.find((x) => x.id === sliceId);
    if (!slice) return;
    const durationSec = pads.find((p) => p.id === chop.sourcePad)?.sample.durationSec || 4;
    const delta = deltaMs / (durationSec * 1000);
    const deltaSamples = Math.round((deltaMs / 1000) * 44100);
    const apply = (s: UnitState) => {
      const idx = s.chop.slices.findIndex((x) => x.id === sliceId);
      if (idx < 0) return s;
      const target = s.chop.slices[idx];
      const prev = s.chop.slices[idx - 1];
      const lo = (prev ? prev.start : 0) + 0.005;
      const hi = target.end - 0.005;
      const next = clamp(target.start + delta, lo, hi);
      const appliedDelta = next - target.start;
      target.start = next;
      if (target.startSample !== undefined) target.startSample += Math.round(appliedDelta * durationSec * 44100);
      if (prev) {
        prev.end = next;
        if (prev.endSample !== undefined) prev.endSample = target.startSample;
      }
      if (target.assignedPad !== null) {
        const pad = s.pads.find((p) => p.id === target.assignedPad);
        if (pad) {
          pad.sample.trimStart = target.start;
          if (target.startSample !== undefined) pad.sample.startSample = target.startSample;
        }
      }
      return s;
    };
    if (slice.assignedPad !== null) {
      // Service nudge_slice acts on an assigned pad's slice start.
      void get().command(
        { type: 'nudge_slice', pad: slice.assignedPad, startDeltaSamples: deltaSamples, sliceId, deltaMs },
        apply,
      );
    } else {
      // Unassigned slice: local model only, said plainly in the banner.
      set((s) => ({
        state: apply(structuredClone(s.state)),
        lastResult: {
          ok: true, command: 'nudge_slice', applied: false, modelUpdated: true,
          at: Date.now(),
          reason: 'Slice is not assigned to a pad yet, so this nudge is in the local model only (the unit nudges assigned pad slices).',
        },
      }));
    }
  },

  assignSlice: (sliceId, pad) => {
    const { chop } = get().state;
    const slice = chop.slices.find((x) => x.id === sliceId);
    if (!slice) return;
    const apply = (s: UnitState) => {
      const target = s.chop.slices.find((x) => x.id === sliceId);
      if (target) {
        target.assignedPad = pad;
        if (pad !== null) {
          const padState = s.pads.find((p) => p.id === pad);
          if (padState) {
            padState.sample.name = s.chop.sourceName || padState.sample.name;
            padState.sample.path = s.chop.sourcePath || padState.sample.path;
            padState.sample.trimStart = target.start;
            padState.sample.trimEnd = target.end;
            padState.sample.startSample = target.startSample ?? padState.sample.startSample;
            padState.sample.endSample = target.endSample ?? padState.sample.endSample;
            padState.sample.sliceIndex = target.index - 1;
            padState.sample.loop = false;
          }
        }
      }
      return s;
    };
    if (pad === null) {
      set((s) => ({
        state: apply(structuredClone(s.state)),
        lastResult: {
          ok: true, command: 'chop_assign', applied: false, modelUpdated: true,
          at: Date.now(),
          reason: 'Unassigning a slice is local-model only; the unit keeps the pad sample until reassigned.',
        },
      }));
      return;
    }
    void get().command({
      type: 'chop_assign', confirm: true, startPad: pad,
      sample: chop.sourcePath, path: chop.sourcePath,
      slices: [{
        startSample: slice.startSample ?? Math.round(slice.start * 441000),
        endSample: slice.endSample ?? Math.round(slice.end * 441000),
        peak: slice.peak ?? 0, rms: slice.rms ?? 0,
      }],
    }, apply);
  },

  autoAssignChop: (plan) => {
    const { chop, pads } = get().state;
    // Default plan: next empty pads from the chosen first pad.
    const empty = pads.filter((x) => !x.sample.name && x.id >= chop.autoAssignStartPad).map((x) => x.id);
    const assignments = plan ?? chop.slices.map((slice, i) => ({
      sliceId: slice.id, bank: 'A', pad: empty[i] ?? Math.min(16, chop.autoAssignStartPad + i),
    }));
    const byId = new Map(assignments.map((a) => [a.sliceId, a]));
    const assigned = chop.slices.filter((s) => byId.has(s.id));
    void get().command({
      type: 'chop_assign', confirm: true, startPad: assignments[0]?.pad ?? chop.autoAssignStartPad,
      sample: chop.sourcePath, path: chop.sourcePath,
      assignments,
      slices: assigned.map((slice) => ({
        startSample: slice.startSample ?? Math.round(slice.start * 441000),
        endSample: slice.endSample ?? Math.round(slice.end * 441000),
        peak: slice.peak ?? 0, rms: slice.rms ?? 0,
        assignedBank: byId.get(slice.id)?.bank, assignedPad: byId.get(slice.id)?.pad,
      })),
    }, (s) => {
      assigned.forEach((slice) => {
        const a = byId.get(slice.id); if (!a) return;
        const target = s.chop.slices.find((x) => x.id === slice.id);
        const padState = a.bank === 'A' ? s.pads.find((x) => x.id === a.pad) : undefined;
        if (target) target.assignedPad = a.pad;
        if (target && padState) {
          padState.sample.name = s.chop.sourceName || padState.sample.name;
          padState.sample.path = s.chop.sourcePath || padState.sample.path;
          padState.sample.trimStart = target.start;
          padState.sample.trimEnd = target.end;
          padState.sample.sliceIndex = target.index - 1;
          padState.sample.loop = false;
        }
      });
      return s;
    });
    get().note(`Auto-assign: ${assignments.map((a, i) => `slice ${i + 1}→${a.bank}${a.pad}`).join(', ')}.`);
  },

  setTuner: (patch) => {
    // Tuner/key readings are local (model estimate or browser mic). The
    // service's tuner_analyze/detect_key need supplied audio samples, so
    // nothing is sent for a model/mic reading.
    set((s) => ({ state: { ...s.state, tuner: { ...s.state.tuner, ...patch } } }));
  },

  setMetronome: (patch) => {
    // 0.3.34 item 38: clamp numeric patch fields with a warning.
    const clean: Partial<MetronomeState> = { ...patch };
    if (clean.volume !== undefined)
      clean.volume = clampWarn(clean.volume, 0, 1, 'metronome volume', get);
    void get().command({ type: 'set_metronome', ...clean }, (s) => {
      Object.assign(s.metronome, clean);
      return s;
    });
  },
  setRouting: (patch) => {
    const routing = { ...get().state.routing, ...patch };
    // 0.3.34 item 34: both-ways/loopback is allowed; the unit requires
    // confirm:true for it (the companion UI note is the warning).
    const dir = String(routing.direction ?? '').toLowerCase();
    const loop = ['both', 'loopback', 'bidirectional', 'mpc_to_pc_and_back'].includes(dir);
    void get().command({ type: 'set_routing', routing, ...(loop ? { confirm: true } : {}), ...patch }, (s) => {
      Object.assign(s.routing, patch);
      return s;
    });
  },

  // ------------------------------------------------ Phase 3 + pages
  setPage: (page) => {
    // When Follow unit is ON, Song also toggles the device Song overlay.
    void get().command(
      { type: 'set_companion_page', page, origin: 'companion', followUnit: get().autoFollowMpc },
      (s) => { s.companionPage = page; return s; },
    );
  },
  setTrackSelection: (patch) => {
    const view = { ...get().state.trackView, ...patch };
    const apply = (s: UnitState) => { s.trackView = view; return s; };
    if (patch.loopEnabled !== undefined || patch.loopStartTick !== undefined
      || patch.loopEndTick !== undefined) {
      void get().command({
        type: 'set_selection_loop', enabled: view.loopEnabled,
        startTick: view.loopStartTick, endTick: view.loopEndTick,
      }, apply);
    } else if (patch.fadeInTicks !== undefined || patch.fadeOutTicks !== undefined
      || patch.fadeTarget !== undefined) {
      // Fade lengths/target are local until Apply sends apply_selection_fades.
      set((s) => ({ state: apply(structuredClone(s.state)) }));
    } else {
      void get().command({
        type: 'set_track_selection', track: view.track,
        startTick: view.startTick, endTick: view.endTick,
      }, apply);
    }
  },
  applySelectionFades: (preview) => {
    const view = get().state.trackView;
    void get().command({
      type: 'apply_selection_fades',
      ...(preview ? { preview: true } : { confirm: true }),
      track: view.track,
      startTick: view.startTick, endTick: view.endTick,
      fadeInTicks: view.fadeInTicks, fadeOutTicks: view.fadeOutTicks,
      fadeTarget: view.fadeTarget,
    }, (s) => {
      if (preview) return s;
      const t = s.tracks.find((x) => x.id === view.track);
      if (t) {
        for (const n of t.notes) {
          if (n.startTick >= view.startTick && n.startTick < view.endTick) {
            n.fadeInTicks = view.fadeInTicks;
            n.fadeOutTicks = view.fadeOutTicks;
          }
        }
      }
      return s;
    }).then((res) => {
      const changed = res?.result && typeof res.result === 'object'
        ? (res.result as Record<string, unknown>).notesChanged : undefined;
      get().note(preview
        ? `Fades preview: ${typeof changed === 'number' ? changed : '?'} notes would change (nothing applied).`
        : `Fades applied to selection (model; banner reports applied).`);
    });
  },
  setNoteProbability: (track, probability, preview) => {
    const view = get().state.trackView;
    void get().command({
      type: 'set_note_probability',
      ...(preview ? { preview: true } : { confirm: true }),
      track, probability,
      startTick: view.startTick, endTick: view.endTick,
    }, (s) => {
      if (preview) return s;
      const t = s.tracks.find((x) => x.id === track);
      if (t) {
        for (const n of t.notes) {
          if (n.startTick >= view.startTick && n.startTick < view.endTick)
            n.probability = probability;
        }
      }
      return s;
    }).then((res) => {
      const changed = res?.result && typeof res.result === 'object'
        ? (res.result as Record<string, unknown>).notesChanged : undefined;
      get().note(preview
        ? `Probability preview: ${typeof changed === 'number' ? changed : '?'} notes at ${Math.round(probability * 100)}% (nothing applied).`
        : `Probability ${Math.round(probability * 100)}%${probability === 0 ? ' (muted)' : ''} on selection (model; banner reports applied).`);
    });
  },
  undoPhase3: () => {
    void get().command({ type: 'undo_phase3' }, (s) => s).then((res) => {
      const undone = res?.result && typeof res.result === 'object'
        ? (res.result as Record<string, unknown>).undone : undefined;
      get().note(typeof undone === 'string'
        ? `Undo: restored snapshot "${undone}" (model; banner reports applied).`
        : res?.ok ? 'Undo: nothing to undo in the shared model.'
          : `Undo refused: ${res?.error ?? 'no snapshot'}`);
    });
  },
  setQuantize: (patch) => {
    const q = { ...get().state.quantize, ...patch };
    void get().command({
      type: 'set_rec_quantize', enabled: q.recQuantizeEnabled,
      gridTicks: q.gridTicks, strength: q.strength, swing: q.swing,
      humanizeTicks: q.humanizeTicks, humanizeVelocity: q.humanizeVelocity,
      humanizeLengthTicks: q.humanizeLengthTicks,
      seed: q.humanizeSeed,
    }, (s) => { s.quantize = q; return s; });
  },
  quantizeNotes: (kind, preview) => {
    const state = get().state;
    const view = state.trackView;
    const q = state.quantize;
    const type = kind === 'quantize' ? 'quantize_notes'
      : kind === 'humanize' ? 'humanize_notes' : 'spread_notes';
    void get().command({
      type, ...(preview ? { preview: true } : { confirm: true }),
      track: view.track,
      startTick: view.startTick, endTick: view.endTick,
      gridTicks: q.gridTicks, strength: q.strength, swing: q.swing,
      humanizeTicks: q.humanizeTicks, humanizeVelocity: q.humanizeVelocity,
      humanizeLengthTicks: q.humanizeLengthTicks,
      seed: q.humanizeSeed,
      spreadMode: q.spreadMode, spreadSemitones: q.spreadSemitones,
    }, (s) => {
      if (preview) return s;
      const t = s.tracks.find((x) => x.id === view.track);
      if (!t) return s;
      const totalTicks = s.transport.bars * 384;
      const targets = t.notes
        .filter((n) => n.startTick >= view.startTick && n.startTick < view.endTick)
        .sort((a, b) => a.startTick - b.startTick);
      // Local mirror of the service math. Humanize uses the same
      // deterministic seed idea (seed + note id hash); the service
      // result state wins when connected.
      const hash = (seed: number, id: string, salt: number) => {
        let h = (seed ^ salt * 2654435761) >>> 0;
        for (const ch of id) h = ((h ^ ch.charCodeAt(0)) * 16777619) >>> 0;
        h ^= h << 13; h ^= h >>> 17; h ^= h << 5;
        return ((h >>> 0) % 100000) / 100000;
      };
      targets.forEach((n, i) => {
        if (kind === 'quantize') {
          const slot = Math.floor(n.startTick / q.gridTicks + 0.5);
          let target = slot * q.gridTicks;
          if (slot % 2 !== 0) target += q.swing * q.gridTicks;
          n.startTick = Math.round(n.startTick + (target - n.startTick) * q.strength);
        } else if (kind === 'humanize') {
          n.startTick += Math.round((hash(q.humanizeSeed, n.id, 1) * 2 - 1) * q.humanizeTicks);
          const vel = Math.round(n.velocity * 127)
            + Math.round((hash(q.humanizeSeed, n.id, 2) * 2 - 1) * q.humanizeVelocity);
          n.velocity = clamp(vel, 1, 127) / 127;
          if (q.humanizeLengthTicks > 0) {
            n.lengthTicks = Math.max(24, n.lengthTicks
              + Math.round((hash(q.humanizeSeed, n.id, 3) * 2 - 1) * q.humanizeLengthTicks));
          }
        } else if (q.spreadMode === 'tune') {
          const frac = targets.length <= 1 ? 0 : i / (targets.length - 1);
          n.pitch = clamp(Math.round(n.pitch - q.spreadSemitones / 2
            + frac * q.spreadSemitones), 0, 127);
        } else if (q.spreadMode === 'slice') {
          n.pad = clamp((n.pad - 1 + i) % 16 + 1, 1, 16);
        } else {
          n.startTick = targets.length <= 1 ? view.startTick
            : Math.round(view.startTick
              + (i / targets.length) * (view.endTick - view.startTick));
        }
        n.startTick = clamp(n.startTick, 0, Math.max(0, totalTicks - n.lengthTicks));
        n.step = Math.floor(n.startTick / 24);
      });
      t.notes.sort((a, b) => a.startTick - b.startTick);
      return s;
    }).then((res) => {
      const changed = res?.result && typeof res.result === 'object'
        ? (res.result as Record<string, unknown>).notesChanged : undefined;
      get().note(preview
        ? `${type} preview: ${typeof changed === 'number' ? changed : '?'} notes would change (nothing applied).`
        : `${type} on track ${view.track} selection (model; banner reports applied).`);
    });
  },
  createSequence: () => {
    const nextId = Math.max(0, ...get().state.sequences.map((q) => q.id)) + 1;
    void get().command({ type: 'create_sequence', name: `Sequence ${nextId}` }, (s) => {
      if (!s.sequences.some((q) => q.id === nextId)) {
        s.sequences.push({
          id: nextId, name: `Sequence ${nextId}`, bars: s.transport.bars,
          mutes: Object.fromEntries(s.tracks.map((t) => [t.id, t.mute])),
          solos: Object.fromEntries(s.tracks.map((t) => [t.id, t.solo])),
          trackNotes: {},
        });
      }
      return s;
    });
  },
  renameSequence: (id, name) => {
    const clean = name.trim().slice(0, 40);
    if (!clean) { get().note('Sequence name cannot be empty.'); return; }
    void get().command({ type: 'rename_sequence', sequence: id, name: clean }, (s) => {
      const seq = s.sequences.find((q) => q.id === id);
      if (seq) seq.name = clean;
      return s;
    });
  },
  duplicateSequence: (id) => {
    const nextId = Math.max(0, ...get().state.sequences.map((q) => q.id)) + 1;
    void get().command({ type: 'duplicate_sequence', sequence: id }, (s) => {
      const from = s.sequences.find((q) => q.id === id);
      if (from && !s.sequences.some((q) => q.id === nextId)) {
        s.sequences.push({ ...structuredClone(from), id: nextId, name: `${from.name} copy` });
      }
      return s;
    });
  },
  deleteSequence: (id) => {
    void get().command({ type: 'delete_sequence', sequence: id, confirm: true }, (s) => {
      s.sequences = s.sequences.filter((q) => q.id !== id);
      s.song = s.song.filter((step) => step.sequence !== id);
      return s;
    });
  },
  addSongStep: (sequence) => {
    const nextId = Math.max(0, ...get().state.song.map((x) => x.id)) + 1;
    void get().command({ type: 'add_song_step', sequence, repeats: 1 }, (s) => {
      s.song.push({ id: nextId, sequence, repeats: 1, tempoBpm: 0, cellMutes: [] });
      s.songSelected = nextId;
      return s;
    });
  },
  addSongStepAtPlayhead: () => {
    const cur = get().state;
    const seqId = cur.transport.sequence;
    let insertIdx = cur.song.length;
    if (cur.song.length === 0) {
      insertIdx = 0;
    } else {
      let barOffset = 0;
      for (let i = 0; i < cur.song.length; i++) {
        const st = cur.song[i];
        const q = cur.sequences.find((x) => x.id === st.sequence);
        const span = (q ? q.bars : 1) * st.repeats;
        if (cur.songPlayheadBar < barOffset + span) {
          insertIdx = i;
          break;
        }
        barOffset += span;
      }
    }
    const nextId = Math.max(0, ...cur.song.map((x) => x.id)) + 1;
    void get().command({ type: 'add_song_step', sequence: seqId, repeats: 1, index: insertIdx }, (s) => {
      s.song.splice(clamp(insertIdx, 0, s.song.length), 0, {
        id: nextId, sequence: seqId, repeats: 1, tempoBpm: 0, cellMutes: [],
      });
      s.songSelected = nextId;
      return s;
    });
  },
  duplicateSongStep: (stepId) => {
    const cur = get().state;
    const idx = cur.song.findIndex((x) => x.id === stepId);
    if (idx < 0) return;
    const orig = cur.song[idx];
    const nextId = Math.max(0, ...cur.song.map((x) => x.id)) + 1;
    void get().command({ type: 'duplicate_song_step', songStepId: stepId }, (s) => {
      const i = s.song.findIndex((x) => x.id === stepId);
      if (i >= 0) {
        const copy: SongStep = {
          ...structuredClone(orig),
          id: nextId,
        };
        s.song.splice(i + 1, 0, copy);
        s.songSelected = nextId;
      }
      return s;
    });
  },
  removeSongStep: (stepId) => {
    void get().command({ type: 'remove_song_step', songStepId: stepId }, (s) => {
      const idx = s.song.findIndex((x) => x.id === stepId);
      s.song = s.song.filter((x) => x.id !== stepId);
      if (s.songSelected === stepId) {
        if (s.song.length === 0) s.songSelected = 0;
        else s.songSelected = s.song[clamp(idx >= 0 ? idx : 0, 0, s.song.length - 1)].id;
      }
      return s;
    });
  },
  moveSongStep: (stepId, toIndex) => {
    void get().command({ type: 'move_song_step', songStepId: stepId, toIndex }, (s) => {
      const i = s.song.findIndex((x) => x.id === stepId);
      if (i >= 0) {
        const [step] = s.song.splice(i, 1);
        s.song.splice(clamp(toIndex, 0, s.song.length), 0, step);
      }
      return s;
    });
  },
  updateSongStep: (stepId, patch) => {
    void get().command({
      type: 'update_song_step', songStepId: stepId, ...patch,
    }, (s) => {
      const step = s.song.find((x) => x.id === stepId);
      if (step) Object.assign(step, patch);
      s.songSelected = stepId;
      return s;
    });
  },
  toggleCellMute: (stepId, trackId) => {
    void get().command({
      type: 'update_song_step', songStepId: stepId, toggleCellMuteTrack: trackId,
    }, (s) => {
      const step = s.song.find((x) => x.id === stepId);
      if (step) {
        const exists = step.cellMutes.includes(trackId);
        step.cellMutes = exists
          ? step.cellMutes.filter((id) => id !== trackId)
          : [...step.cellMutes, trackId].sort((a, b) => a - b);
      }
      return s;
    });
  },
  selectProjectTrack: (trackIndex) => {
    void get().command({ type: 'select_project_track', trackIndex }, (s) => {
      s.selectedProjectTrackIdx = trackIndex;
      return s;
    });
  },
  selectSongPart: (partKey) => {
    set((s) => ({ state: { ...s.state, selectedPartKey: partKey } }));
  },
  setPartMute: (partKey, muted) => {
    void get().command({ type: 'set_part_mute', partKey, muted }, (s) => {
      const cur = new Set(s.partMutes ?? []);
      if (muted) cur.add(partKey); else cur.delete(partKey);
      s.partMutes = [...cur].sort();
      return s;
    });
  },
  setPartSolo: (partKey, soloed) => {
    void get().command({ type: 'set_part_solo', partKey, soloed }, (s) => {
      const cur = new Set(s.partSolos ?? []);
      if (soloed) cur.add(partKey); else cur.delete(partKey);
      s.partSolos = [...cur].sort();
      return s;
    });
  },
  setPartColor: (partKey, color) => {
    void get().command({ type: 'set_part_color', partKey, color }, (s) => {
      s.partColors = { ...(s.partColors ?? {}), [partKey]: color };
      return s;
    });
  },
  setCellPartMute: (stepId, partKey, muted) => {
    void get().command({ type: 'set_cell_part_mute', songStepId: stepId, partKey, muted }, (s) => {
      const step = s.song.find((x) => x.id === stepId);
      if (step) {
        const cur = new Set(step.cellPartMutes ?? []);
        if (muted) cur.add(partKey); else cur.delete(partKey);
        step.cellPartMutes = [...cur].sort();
      }
      return s;
    });
  },
  setCellPartColor: (stepId, partKey, color) => {
    void get().command({ type: 'set_cell_part_color', songStepId: stepId, partKey, color }, (s) => {
      const step = s.song.find((x) => x.id === stepId);
      if (step) {
        step.cellPartColors = { ...(step.cellPartColors ?? {}), [partKey]: color };
      }
      return s;
    });
  },
  setPartVolume: (trackIndex, padIdx, partKey, volume) => {
    const clamped = Math.max(0, Math.min(1, volume));
    const prevMt = get().state.musicalTracks?.find((m) => m.trackIndex === trackIndex);
    const prevVol = prevMt?.volumeForPad?.[padIdx];
    void get().command({ type: 'set_part_volume', trackIndex, padIdx, partKey, volume: clamped }, (s) => {
      const mt = s.musicalTracks?.find((m) => m.trackIndex === trackIndex);
      if (mt) {
        mt.volumeForPad = { ...(mt.volumeForPad ?? {}), [padIdx]: clamped };
      }
      return s;
    }).then((res) => {
      const r = (res ?? {}) as Record<string, unknown>;
      const ok = r.ok === true;
      if (!ok) {
        // Item 18: roll back Companion knob on failure.
        set((st) => {
          const mts = st.state.musicalTracks?.map((m) => {
            if (m.trackIndex !== trackIndex) return m;
            const nextV = { ...(m.volumeForPad ?? {}) };
            if (prevVol === undefined) delete nextV[padIdx];
            else nextV[padIdx] = prevVol;
            return { ...m, volumeForPad: nextV };
          });
          return { state: { ...st.state, musicalTracks: mts } };
        });
        get().note(`Volume patch failed: ${typeof r.error === 'string' ? r.error : 'write rejected'}`);
      } else {
        const patched = r.filePatched !== false;
        const reloaded = r.unitReloaded === true;
        get().note(
          `Volume filePatched=${patched} unitReloaded=${reloaded}. Reload interrupts playback and discards unsaved stock edits.`
        );
      }
    }).catch((err) => {
      set((st) => {
        const mts = st.state.musicalTracks?.map((m) => {
          if (m.trackIndex !== trackIndex) return m;
          const nextV = { ...(m.volumeForPad ?? {}) };
          if (prevVol === undefined) delete nextV[padIdx];
          else nextV[padIdx] = prevVol;
          return { ...m, volumeForPad: nextV };
        });
        return { state: { ...st.state, musicalTracks: mts } };
      });
      get().note(`Volume patch failed: ${err instanceof Error ? err.message : String(err)}`);
    });
  },
  setRowLabelMode: (mode) => {
    void get().command({ type: 'set_row_label_mode', mode }, (s) => {
      s.rowLabelMode = mode;
      return s;
    });
  },
  setSongLoop: (patch) => {
    void get().command({ type: 'set_song_loop', ...patch }, (s) => {
      if (patch.loopEnabled !== undefined) s.songLoopEnabled = patch.loopEnabled;
      if (patch.braceStartBar !== undefined) s.songBraceStartBar = Math.max(0, Math.floor(patch.braceStartBar));
      if (patch.braceLengthBars !== undefined) s.songBraceLengthBars = Math.max(0, Math.floor(patch.braceLengthBars));
      return s;
    });
  },
  seekSongPlayhead: (bar) => {
    const snapped = Math.max(0, Math.round(bar * 4) / 4);
    void get().command({ type: 'seek_song_playhead', bar: snapped }, (s) => {
      s.songPlayheadBar = Math.floor(snapped);
      s.songPlayheadPos = snapped;
      let offset = 0;
      for (const st of s.song) {
        const q = s.sequences.find((x) => x.id === st.sequence);
        const span = (q ? q.bars : 0) * st.repeats;
        if (span > 0 && snapped < offset + span) {
          s.songSelected = st.id;
          if (s.songPlaying) s.songCurrent = st.id;
          break;
        }
        offset += span;
      }
      return s;
    });
  },
  selectSongStep: (stepId) => {
    void get().command({ type: 'set_song_selected', songStepId: stepId }, (s) => {
      s.songSelected = stepId;
      return s;
    });
  },
  clearSong: () => {
    void get().command({ type: 'clear_song', confirm: true }, (s) => {
      s.song = []; s.songPlaying = false; s.songSelected = 0; s.songPlayheadBar = 0; s.songPlayheadPos = 0;
      s.songBraceStartBar = 0; s.songBraceLengthBars = 0;
      return s;
    });
  },
  // Local song restore for Arrange undo/redo (model-side; the unit
  // keeps its own stock undo for device edits).
  setSongFromHistory: (steps) => set((s) => ({
    state: { ...s.state, song: structuredClone(steps), songSelected: steps[0]?.id ?? 0 },
  })),
  playSong: () => {
    get().playSongFromPlayhead();
  },
  playSongFromPlayhead: () => {
    const state = get().state;
    if (state.song.length === 0) { get().note('Song chain is empty — add a sequence step first.'); return; }
    const startBar = Math.max(0, Math.floor(state.songPlayheadBar));
    if (state.metronome.on && state.metronome.global
      && state.metronome.sources.song) {
      const bars = state.song.reduce((sum, step) => {
        const seq = state.sequences.find((q) => q.id === step.sequence);
        return sum + (seq ? seq.bars * step.repeats : 0);
      }, 0);
      stopClickPreview();
      cancelClickPreview = previewMetronomeSchedule(
        state.transport.bpm, Math.min(bars, 8),
        state.metronome.countInBars, state.metronome.volume);
    }
    void get().command({ type: 'play_song', startBar }, (s) => {
      s.transport.playing = true; s.songPlaying = true; s.songPlayheadBar = startBar; s.songPlayheadPos = startBar; return s;
    });
  },
  stopSong: () => {
    stopClickPreview();
    void get().command({ type: 'stop' }, (s) => {
      s.transport.playing = false; s.songPlaying = false; s.songCurrent = 0; s.songPlayheadPos = s.songPlayheadBar; return s;
    });
  },
  setMutes: (mutes) => {
    void get().command({ type: 'set_mutes', mutes }, (s) => {
      for (const t of s.tracks) {
        if (mutes[t.id] !== undefined) t.mute = mutes[t.id];
      }
      const seq = s.sequences.find((q) => q.id === s.transport.sequence);
      if (seq) Object.assign(seq.mutes, mutes);
      return s;
    });
  },
  setSolo: (track, solo) => {
    void get().command({ type: 'set_mutes', solo: { [track]: solo } }, (s) => {
      const t = s.tracks.find((x) => x.id === track);
      if (t) t.solo = solo;
      const seq = s.sequences.find((q) => q.id === s.transport.sequence);
      if (seq) seq.solos[track] = solo;
      return s;
    });
  },
  clearMutes: () => {
    void get().command({ type: 'clear_mutes' }, (s) => {
      for (const t of s.tracks) t.mute = false;
      const seq = s.sequences.find((q) => q.id === s.transport.sequence);
      if (seq) seq.mutes = Object.fromEntries(s.tracks.map((t) => [t.id, false]));
      return s;
    });
  },
  addAutomationPoint: (track, param, tick, value, name, type, owner) => {
    // 0.3.34 item 38: clamp tick/value + identity check.
    const t24 = clampWarn(Math.round(tick), 0, 1536, 'automation tick', get);
    const v24 = clampWarn(value, 0, 1, 'automation value', get);
    identityWarn('Track', track, get().state.tracks.some((t) => t.id === track), get);
    void get().command(
      { type: 'add_automation_point', track, param, tick: t24, value: v24,
        ...(name ? { name } : {}), ...(type ? { type } : {}),
        ...(owner ? { owner } : {}) },
      (s) => {
        const t = s.tracks.find((x) => x.id === track);
        if (t) {
          t.automation.push({
            id: newNoteId(), param,
            name: name || param,
            type: type || 'unknown',
            owner: owner || 'unknown',
            tick: t24, value: v24,
          });
          t.automation.sort((a, b) => a.tick - b.tick);
        }
        return s;
      },
    );
  },
  eraseAutomation: (track, param, startTick, endTick) => {
    void get().command({
      type: 'erase_automation', confirm: true, track, param,
      startTick, endTick,
    }, (s) => {
      const t = s.tracks.find((x) => x.id === track);
      if (t) {
        t.automation = t.automation.filter(
          (a) => !(a.tick >= startTick && a.tick < endTick
            && (!param || a.param === param)));
      }
      return s;
    });
  },
  previewAutomationErase: (track, param, startTick, endTick) => {
    void get().command({
      type: 'preview_automation_erase', track, param, startTick, endTick,
    }, (s) => s).then((res) => {
      const r = res?.result && typeof res.result === 'object'
        ? res.result as Record<string, unknown> : null;
      get().note(r
        ? `Erase preview: ${String(r.pointsWouldErase ?? '?')} of ${String(r.pointsRemaining ?? '?')} ${param} points would erase (nothing applied).`
        : 'Erase preview refused by the service.');
    });
  },
  clearAutomationLane: (track, param) => {
    void get().command({
      type: 'clear_automation', confirm: true, track, param,
    }, (s) => {
      const t = s.tracks.find((x) => x.id === track);
      if (t) {
        t.automation = t.automation.filter(
          (a) => param && a.param !== param);
      }
      return s;
    });
  },
  setPlayhead: (beat) => set({ playheadBeat: beat }),
  setHelperStatus: (helperStatus, present) => set((s) => ({
    helperStatus,
    state: present === undefined
      ? s.state
      : { ...s.state, routing: { ...s.state.routing, helperPresent: present } },
  })),

  connect: async () => {
    const { unitUrl } = get();
    set({ status: `Connecting to ${unitUrl}…` });
    try {
      const s = await fetchState(unitUrl);
      const followOn = get().autoFollowMpc;
      const initialPage = followOn
        ? (s.songOverlayOpen ? 'song' : s.mpcPage)
        : s.companionPage;
      ws?.close();
      ws = openEvents(unitUrl,
        (raw) => { get().applyState(raw); set({ lastSeenAt: Date.now() }); },
        () => { if (get().mode === 'connected') set({ status: 'Event stream closed — polling for unit' }); });
      set({
        state: { ...s, companionPage: initialPage, unit: { ...s.unit, connected: true } },
        mode: 'connected', status: `Connected to ${unitUrl}`, lastResult: null,
        lastSeenAt: Date.now(),
        selectedTrack: s.tracks.some((t) => t.id === s.selection.track) ? s.selection.track : 1,
        selectedPad: s.selection.pad,
      });
      void sendCommand(unitUrl, { type: 'set_follow_unit', followUnit: followOn }).catch(() => {});
      if (pollTimer) window.clearInterval(pollTimer);
      let pollMisses = 0;
      pollTimer = window.setInterval(() => {
        if (get().mode !== 'connected') return;
        const ctrl = new AbortController();
        const abortTimer = window.setTimeout(() => ctrl.abort(), 3500);
        fetch(`${get().unitUrl.replace(/\/+$/, '')}/api/state`, { signal: ctrl.signal })
          .then((r) => {
            if (!r.ok) throw new Error(`HTTP ${r.status}`);
            return r.json();
          })
          .then((fresh) => {
            pollMisses = 0;
            get().applyState(fresh);
            set({ lastSeenAt: Date.now() });
          })
          .catch(() => {
            pollMisses += 1;
            // 0.3.70 Item 3: debounce 3 consecutive poll misses before disconnecting.
            if (pollMisses >= 3) {
              goDisconnected('Unit unreachable (reboot/replug?). Auto-reconnecting every 4 s.');
            }
          })
          .finally(() => { window.clearTimeout(abortTimer); });
      }, 1000);
      // 0.3.26 bank-lag fix: API truth updates in ~73 ms, but the
      // old 5 s full-state poll made the screen lag for seconds.
      // Poll only the lightweight bank truth every 250 ms and
      // update only that field; full state remains 1 s.
      if (bankPollTimer) window.clearInterval(bankPollTimer);
      bankPollTimer = window.setInterval(() => {
        if (get().mode !== 'connected' || bankPollBusy) return;
        bankPollBusy = true;
        sendCommand(get().unitUrl, { type: 'get_pad_bank' })
          .then((result) => {
            const detail = result.result as { letter?: string; held?: boolean;
              watchdog?: string; disconnected?: boolean; stale?: boolean;
              source?: string } | undefined;
            if (!result.ok || !detail?.letter) return;
            const current = get().state.padBank;
            const letter = /^[A-H]$/.test(detail.letter) ? detail.letter : 'unknown';
            const held = detail.held === true;
            const watchdog = detail.watchdog === 'stale' ? 'stale' : 'connected';
            const disconnected = detail.disconnected === true;
            const stale = detail.stale === true || disconnected;
            const source = detail.source ?? (letter === 'unknown'
              ? 'unknown: no stock bank-letter LED seen yet; never treated as A'
              : 'device-led: stock TX controllers 57-64 A-H');
            if (current.letter !== letter || current.held !== held
              || current.watchdog !== watchdog || current.disconnected !== disconnected
              || current.stale !== stale) {
              set((s) => ({ state: { ...s.state, padBank: {
                letter, held, watchdog, disconnected, stale, source,
              } } }));
            }
          })
          .catch(() => { /* full-state poll owns disconnect handling */ })
          .finally(() => { bankPollBusy = false; });
      }, 250);
      get().note('Connected. Commands now go to the unit; the banner reports sent status.');
    } catch (e) {
      goDisconnected(`Could not connect (${e instanceof Error ? e.message : 'network error'}). Auto-reconnecting every 4 s.`);
    }
  },
}));
