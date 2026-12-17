import { create } from 'zustand';
import {
  PAD_PITCH, clamp, normalizeState,
  type ChopSlice, type ChopState, type CommandResult, type FileNode,
  type MetronomeState, type Note, type PadSample, type PageId,
  type QuantizeState, type Track, type TrackViewState,
  type TunerState, type UnitState,
} from './types';
import { mockFiles, mockState, sequences } from './mock';
import { downloadFileBytes, fetchState, openEvents, sendCommand } from './api';
import { previewMetronomeSchedule, previewPad } from './audio';

export type Mode = 'mock' | 'connected';

/** This companion build. Shown right of "Companion" in the
 * header and compared with the unit mod version: a mismatch
 * means this tab is stale and must be hard-reloaded. */
export const COMPANION_VERSION = '0.3.32';

/** Last command verdict, shown in the applied/model-only banner. */
export interface LastResult extends CommandResult { at: number; mock: boolean; }

interface Store {
  state: UnitState; mode: Mode; unitUrl: string; status: string;
  selectedTrack: number; selectedPad: number; playheadBeat: number; activePad: number | null;
  files: FileNode[];
  helperStatus: string; log: string[]; lastResult: LastResult | null;
  shiftHeld: boolean; shiftStatus: string; padBankStatus: string; sequenceFlash: string | null;
  lastSeenAt: number | null; manualMock: boolean; autoFollowMpc: boolean;
  setShift: (v: boolean) => void; setAutoFollowMpc: (v: boolean) => void; shiftHold: (action: 'down' | 'up' | 'heartbeat') => void; padBankHold: (action: 'down' | 'up' | 'heartbeat') => void; remoteTap: (key: string) => void;
  remoteControl: (key: string, value: number) => void;
  remoteEncoder: (steps: number) => void;
  setUnitUrl: (v: string) => void;
  applyState: (raw: unknown) => void; note: (m: string) => void;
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
  detectChop: () => Promise<void>;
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
  removeSongStep: (stepId: number) => void;
  moveSongStep: (stepId: number, toIndex: number) => void;
  updateSongStep: (stepId: number,
    patch: { repeats?: number; hold?: boolean; tempoBpm?: number;
             mode?: 'loop' | 'once' }) => void;
  clearSong: () => void;
  playSong: () => void;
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
  setMidiSetting: (key: string, confirmed: boolean) => void;
  setPlayhead: (beat: number) => void; addMockFile: (name: string) => void;
  setHelperStatus: (s: string, present?: boolean) => void;
  connect: () => Promise<void>; useMock: () => void;
}

let ws: WebSocket | null = null;
let cancelClickPreview: (() => void) | null = null;
const stopClickPreview = () => { cancelClickPreview?.(); cancelClickPreview = null; };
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
    if (s.mode !== 'connected' && !s.manualMock) void s.connect();
  }, 4000);
}

export const useStore = create<Store>((set, get) => ({
  state: mockState(), mode: 'mock',
  unitUrl: typeof window !== 'undefined' && window.location.protocol.startsWith('http')
    ? window.location.origin : 'http://192.168.155.1:7411',
  status: 'Connecting to unit…',
  selectedTrack: 1, selectedPad: 1, playheadBeat: 0, activePad: null,
  files: mockFiles,
  helperStatus: 'Not checked yet',
  log: ['Connecting to the unit automatically; mock mode if unreachable.'],
  lastResult: null, shiftHeld: false,
  shiftStatus: 'SHIFT status not confirmed yet', padBankStatus: 'PAD BANK status not confirmed yet', sequenceFlash: null,
  lastSeenAt: null, manualMock: false,
  autoFollowMpc: (() => {
    try { return typeof window !== 'undefined' && window.localStorage.getItem('wingman-auto-follow-mpc') !== '0'; }
    catch { return true; }
  })(),
  setShift: (shiftHeld) => set({ shiftHeld }),
  setAutoFollowMpc: (autoFollowMpc) => {
    try { window.localStorage.setItem('wingman-auto-follow-mpc', autoFollowMpc ? '1' : '0'); }
    catch { /* companion-only preference */ }
    set((s) => ({
      autoFollowMpc,
      state: autoFollowMpc && s.state.mpcPage !== s.state.companionPage
        ? { ...s.state, companionPage: s.state.mpcPage }
        : s.state,
    }));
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
    if (s.autoFollowMpc && state.mpcPage !== s.state.mpcPage && state.companionPage !== state.mpcPage) {
      state.companionPage = state.mpcPage;
    }
    const hasSelection = Boolean(raw && typeof raw === 'object' && 'selection' in (raw as object));
    return {
      state,
      ...(hasSelection && state.tracks.some((t) => t.id === state.selection.track)
        ? { selectedTrack: state.selection.track, selectedPad: state.selection.pad }
        : {}),
    };
  }),
  note: (m) => set((s) => ({ log: [m, ...s.log].slice(0, 8) })),
  dismissResult: () => set({ lastResult: null }),

  command: (cmd, apply, onResult) => {
    const type = String(cmd.type ?? cmd.command ?? 'command');
    const seq = ++commandSeq;
    // Optimistic local model update; the banner says whether it applied.
    set((s) => ({ state: apply(structuredClone(s.state)) }));
    if (get().mode !== 'connected') {
      const result: CommandResult = {
        ok: true, command: type, applied: false, modelUpdated: true,
        reason: 'Mock mode — local model only, no unit connected, nothing was applied to a unit.',
      };
      set({ lastResult: { ...result, mock: true, at: Date.now() } });
      return Promise.resolve(result);
    }
    return sendCommand(get().unitUrl, cmd)
      .then((result) => {
        if (seq !== commandSeq) return result; // a newer command superseded this one
        set((s) => {
          // Server state wins for fields it reports; fields it omits keep
          // the local model values (see normalizeState).
          let state = result.state !== undefined ? normalizeState(result.state, s.state) : s.state;
          if (onResult) state = onResult(result, structuredClone(state));
          if (s.autoFollowMpc && state.mpcPage !== s.state.mpcPage && state.companionPage !== state.mpcPage) {
            state.companionPage = state.mpcPage;
          }
          const hasSelection = Boolean(result.state && typeof result.state === 'object'
            && 'selection' in (result.state as object));
          return {
            lastResult: { ...result, mock: false, at: Date.now() },
            state,
            ...(hasSelection && state.tracks.some((t) => t.id === state.selection.track)
              ? { selectedTrack: state.selection.track, selectedPad: state.selection.pad }
              : {}),
          };
        });
        if (!result.ok) get().note(`${type} rejected: ${result.error ?? 'unknown error'}`);
        else if (result.warning) get().note(result.warning);
        return result;
      })
      .catch((e: Error) => {
        if (seq === commandSeq) {
          set({
            lastResult: {
              ok: false, command: type, applied: false, modelUpdated: true, mock: false, at: Date.now(),
              error: e.message,
              reason: 'Command did not reach the unit; the change is in the local model only.',
            },
          });
          get().note(e.message);
        }
        return null;
      });
  },

  play: () => {
    const { metronome, transport } = get().state;
    // F19 mock preview: count-in clicks, then the playhead click in
    // App takes over. Browser audio only; unit click is monitor-only.
    if (get().mode === 'mock' && metronome.on && metronome.global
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
    const v = Math.max(30, Math.min(300, Math.round(bpm) || 92));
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
      } else if (get().mode === 'mock') {
        s.transport.bars = sequences.find((q) => q.id === n)?.bars ?? s.transport.bars;
      }
      return s;
    });
  },
  setSequenceBars: (bars) => {
    const v = clamp(Math.round(bars), 1, 64);
    void get().command({ type: 'set_sequence_bars', bars: v }, (s) => {
      s.transport.bars = v;
      const seq = s.sequences.find((q) => q.id === s.transport.sequence);
      if (seq) seq.bars = v;
      return s;
    });
  },
  triggerPad: (id, bankChoice=false) => {
    if (get().shiftHeld) { get().note(`SHIFT+PAD ${id} is not a measured combination, so nothing was sent.`); return; }
    const pad = get().state.pads.find((p) => p.id === id);
    set(bankChoice?{activePad:id}:{selectedPad:id,activePad:id});
    window.setTimeout(() => { if (get().activePad === id) set({ activePad: null }); }, 180);
    if (get().mode === 'mock' && !bankChoice) {
      previewPad(id, pad?.volume ?? 0.8);
      // F19: pad trigger also starts the global click (mock preview:
      // count-in + one bar, kick odd / snare even).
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
    if (patch.volume !== undefined) void get().command({ type: 'set_track_volume', track: id, volume: patch.volume }, apply);
    else if (patch.mute !== undefined) void get().command({ type: 'set_mute', track: id, mute: patch.mute }, apply);
    else if (patch.solo !== undefined) void get().command({ type: 'set_solo', track: id, solo: patch.solo }, apply);
    else if (patch.pan !== undefined) void get().command({ type: 'set_track_pan', track: id, pan: patch.pan }, apply);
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
    void get().command({ type: 'set_pad_volume', pad: id, volume }, (s) => {
      const p = s.pads.find((x) => x.id === id);
      if (p) p.volume = volume;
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

  detectChop: async () => {
    const { chop, pads } = get().state;
    const source = pads.find((p) => p.id === chop.sourcePad);
    const durationSec = source?.sample.durationSec || 4;
    const sourcePath = source?.sample.path || chop.sourcePath;
    const sourceName = source?.sample.name || chop.sourceName;
    const modelSlices = (): ChopSlice[] => {
      const maxByMinSlice = Math.max(1, Math.floor((durationSec * 1000) / Math.max(10, chop.minSliceMs)));
      const count = clamp(Math.min(Math.round(4 + chop.sensitivity * 12), maxByMinSlice), 1, 16);
      // Deterministic model detection: evenly spaced cuts with a small
      // fixed jitter. A local estimate, not measured transients.
      const cuts = [0];
      for (let i = 1; i < count; i++) {
        cuts.push(clamp(i / count + Math.sin(i * 12.9898) * 0.18 / count, cuts[i - 1] + 0.005, 0.995));
      }
      cuts.push(1);
      return cuts.slice(0, -1).map((start, i) => ({
        id: `slice-${Date.now().toString(36)}-${i + 1}`,
        index: i + 1,
        name: `Slice ${i + 1}`,
        start, end: cuts[i + 1],
        assignedPad: null,
        startSample: Math.round(start * durationSec * 44100),
        endSample: Math.round(cuts[i + 1] * durationSec * 44100),
      }));
    };
    const applySlices = (slices: ChopSlice[]) => (s: UnitState) => {
      s.chop.slices = slices;
      s.chop.sourceName = sourceName || s.chop.sourceName;
      s.chop.sourcePath = sourcePath || s.chop.sourcePath;
      return s;
    };

    if (get().mode !== 'connected') {
      const slices = modelSlices();
      await get().command({
        type: 'chop_analyze', pad: chop.sourcePad, sample: sourcePath,
        sensitivity: chop.sensitivity, minSliceMs: chop.minSliceMs,
      }, applySlices(slices));
      get().note(`Chop detect (model): ${slices.length} slices from pad ${chop.sourcePad} at sensitivity ${Math.round(chop.sensitivity * 100)}%, min slice ${chop.minSliceMs} ms.`);
      return;
    }

    // Connected: download the source sample, decode it here, and send the
    // mono samples to the service's pure-DSP chop_analyze. If the sample
    // cannot be fetched/decoded, still send the command (the service will
    // refuse it honestly) and show model slices, labelled as such.
    let samples: number[] | null = null;
    let sampleRate = 44100;
    let fetchError = '';
    if (sourcePath) {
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
      } catch (e) {
        fetchError = e instanceof Error ? e.message : 'sample download/decode failed';
      }
    } else {
      fetchError = 'source pad has no sample path in state';
    }

    const slices = modelSlices();
    const result = await get().command({
      type: 'chop_analyze', pad: chop.sourcePad, sample: sourcePath,
      sensitivity: chop.sensitivity, minSliceMs: chop.minSliceMs,
      ...(samples ? { samples, sampleRate } : {}),
    }, applySlices(slices), (res, s) => {
      // Replace model slices with the service's measured slices, if any.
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
    if (samples && result?.ok) {
      get().note(`Chop analyze: service returned ${get().state.chop.slices.length} slices (pure DSP on supplied samples; applied: false).`);
    } else {
      get().note(`Chop detect: showing ${slices.length} model slices${fetchError ? ` — could not analyse the real sample (${fetchError})` : ''}.`);
    }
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
          mock: get().mode !== 'connected', at: Date.now(),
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
          mock: get().mode !== 'connected', at: Date.now(),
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
    get().note(`Auto-assign (model): ${assignments.map((a, i) => `slice ${i + 1}→${a.bank}${a.pad}`).join(', ')}. Bank overflow beyond A is model-only until bank dispatch is pinned.`);
  },

  setTuner: (patch) => {
    // Tuner/key readings are local (model estimate or browser mic). The
    // service's tuner_analyze/detect_key need supplied audio samples, so
    // nothing is sent for a model/mic reading.
    set((s) => ({ state: { ...s.state, tuner: { ...s.state.tuner, ...patch } } }));
  },

  setMetronome: (patch) => {
    void get().command({ type: 'set_metronome', ...patch }, (s) => {
      Object.assign(s.metronome, patch);
      return s;
    });
  },
  setRouting: (patch) => {
    const routing = { ...get().state.routing, ...patch };
    void get().command({ type: 'set_routing', routing, ...patch }, (s) => {
      Object.assign(s.routing, patch);
      return s;
    });
  },

  // ------------------------------------------------ Phase 3 + pages
  setPage: (page) => {
    // Sidebar selection updates the shared model; MPC screen sync
    // stays applied:false until the dispatch hook is pinned.
    void get().command(
      { type: 'set_companion_page', page, origin: 'companion' },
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
      s.song.push({ id: nextId, sequence, repeats: 1, hold: false, tempoBpm: 0, mode: 'loop' });
      return s;
    });
  },
  removeSongStep: (stepId) => {
    void get().command({ type: 'remove_song_step', songStepId: stepId }, (s) => {
      s.song = s.song.filter((x) => x.id !== stepId);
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
  clearSong: () => {
    void get().command({ type: 'clear_song', confirm: true }, (s) => {
      s.song = []; s.songPlaying = false; return s;
    });
  },
  playSong: () => {
    const state = get().state;
    if (state.song.length === 0) { get().note('Song chain is empty — add a sequence step first.'); return; }
    if (get().mode === 'mock' && state.metronome.on && state.metronome.global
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
    void get().command({ type: 'play_song' }, (s) => {
      s.transport.playing = true; s.songPlaying = true; return s;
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
    void get().command(
      { type: 'add_automation_point', track, param, tick, value,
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
            tick, value,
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
  setMidiSetting: (key, confirmed) => {
    void get().command({ type: 'set_midi_settings', [key]: confirmed }, (s) => {
      const requiredSettings = s.midi.requiredSettings.map((r) =>
        r.key === key ? { ...r, confirmed } : r);
      const settingsConfirmed = requiredSettings.every((r) => r.confirmed);
      return { ...s, midi: { ...s.midi, requiredSettings, settingsConfirmed,
        ready: settingsConfirmed && s.midi.backendAvailable } };
    });
  },
  setPlayhead: (beat) => set({ playheadBeat: beat }),
  addMockFile: (name) => set((s) => ({
    files: s.files.map((f) => (f.path === '/Samples'
      ? { ...f, children: [...(f.children ?? []), { name, path: `/Samples/${name}`, kind: 'file' as const }] }
      : f)),
  })),
  setHelperStatus: (helperStatus, present) => set((s) => ({
    helperStatus,
    state: present === undefined
      ? s.state
      : { ...s.state, routing: { ...s.state.routing, helperPresent: present } },
  })),

  connect: async () => {
    const { unitUrl } = get();
    set({ status: `Connecting to ${unitUrl}…`, manualMock: false });
    try {
      const s = await fetchState(unitUrl);
      ws?.close();
      ws = openEvents(unitUrl,
        (raw) => { get().applyState(raw); set({ lastSeenAt: Date.now() }); },
        () => { if (get().mode === 'connected') set({ status: 'Event stream closed — polling for unit' }); });
      set({
        state: { ...s, unit: { ...s.unit, connected: true } },
        mode: 'connected', status: `Connected to ${unitUrl}`, lastResult: null,
        lastSeenAt: Date.now(),
        selectedTrack: s.tracks.some((t) => t.id === s.selection.track) ? s.selection.track : 1,
        selectedPad: s.selection.pad,
      });
      if (pollTimer) window.clearInterval(pollTimer);
      pollTimer = window.setInterval(() => {
        if (get().mode !== 'connected') return;
        fetchState(get().unitUrl)
          .then((fresh) => { get().applyState(fresh); set({ lastSeenAt: Date.now() }); })
          .catch(() => {
            // Truthful badge: a failed poll means disconnected/mock,
            // never "Unit connected". Auto-reconnect with backoff.
            set({ mode: 'mock', status: 'Unit unreachable — mock mode, auto-reconnecting…' });
            get().note('Unit unreachable (reboot/replug?). Mock mode; auto-reconnect running.');
            scheduleReconnect();
          });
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
              watchdog?: string; disconnected?: boolean } | undefined;
            if (!result.ok || !detail?.letter) return;
            const current = get().state.padBank;
            const letter = /^[A-H]$/.test(detail.letter) ? detail.letter : 'unknown';
            const held = detail.held === true;
            const watchdog = detail.watchdog === 'disconnected-fail-closed'
              ? 'disconnected-fail-closed' : 'connected';
            const disconnected = detail.disconnected === true;
            if (current.letter !== letter || current.held !== held
              || current.watchdog !== watchdog || current.disconnected !== disconnected) {
              set((s) => ({ state: { ...s.state, padBank: {
                letter, held, watchdog, disconnected,
                source: disconnected
                  ? 'disconnected: surface state stale, fail-closed; bank letter not trusted until surface state returns'
                  : letter === 'unknown'
                    ? 'unknown: no stock bank-letter LED seen yet'
                    : 'device-led: stock TX controllers 57-64 A-H',
              } } }));
            }
          })
          .catch(() => { /* full-state poll owns disconnect handling */ })
          .finally(() => { bankPollBusy = false; });
      }, 250);
      get().note('Connected. Commands now go to the unit; the banner reports applied vs model-only.');
    } catch (e) {
      set({ mode: 'mock',
        status: `Could not connect (${e instanceof Error ? e.message : 'network error'}). Mock mode — auto-reconnecting.` });
      scheduleReconnect();
    }
  },
  useMock: () => {
    if (bankPollTimer) window.clearInterval(bankPollTimer);
    bankPollTimer = null;
    ws?.close();
    ws = null;
    set({
      mode: 'mock', manualMock: true, state: mockState(), status: 'Mock mode — no unit needed (manual)',
      playheadBeat: 0, lastResult: null, selectedTrack: 1, selectedPad: 1,
    });
  },
}));
