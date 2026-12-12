import { create } from 'zustand';
import {
  PAD_PITCH, clamp, normalizeState,
  type ChopSlice, type ChopState, type CommandResult, type FileNode,
  type Note, type PadSample, type Track, type TunerState, type UnitState,
} from './types';
import { mockFiles, mockState, sequences } from './mock';
import { downloadFileBytes, fetchState, openEvents, sendCommand } from './api';
import { previewPad } from './audio';

export type Mode = 'mock' | 'connected';
export type BottomTab = 'mirror' | 'audinaut' | 'mcp';

/** Last command verdict, shown in the applied/model-only banner. */
export interface LastResult extends CommandResult { at: number; mock: boolean; }

interface Store {
  state: UnitState; mode: Mode; unitUrl: string; status: string;
  selectedTrack: number; selectedPad: number; playheadBeat: number; activePad: number | null;
  files: FileNode[]; bottomTab: BottomTab; showBrowser: boolean; showInspector: boolean; showBottom: boolean;
  helperStatus: string; log: string[]; lastResult: LastResult | null;
  setUnitUrl: (v: string) => void; setBottomTab: (t: BottomTab) => void;
  togglePanel: (p: 'showBrowser' | 'showInspector' | 'showBottom') => void;
  applyState: (raw: unknown) => void; note: (m: string) => void;
  dismissResult: () => void;
  command: (cmd: Record<string, unknown>, apply: (s: UnitState) => UnitState,
    onResult?: (result: CommandResult, s: UnitState) => UnitState) => Promise<CommandResult | null>;
  play: () => void; stop: () => void; setBpm: (bpm: number) => void; selectSequence: (n: number) => void;
  setSequenceBars: (bars: number) => void;
  triggerPad: (id: number) => void; selectTrack: (id: number) => void; selectPad: (id: number) => void;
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
  autoAssignChop: () => void;
  setTuner: (patch: Partial<TunerState>) => void;
  setMetronome: (patch: Partial<UnitState['metronome']>) => void;
  setRouting: (patch: Partial<UnitState['routing']>) => void;
  setPlayhead: (beat: number) => void; addMockFile: (name: string) => void;
  setHelperStatus: (s: string, present?: boolean) => void;
  connect: () => Promise<void>; useMock: () => void;
}

let ws: WebSocket | null = null;
let commandSeq = 0;
let noteSeq = 0;
const newNoteId = () => `n-${Date.now().toString(36)}-${++noteSeq}`;
const wireNoteId = (id: string): number | string => (/^\d+$/.test(id) ? Number(id) : id);

export const useStore = create<Store>((set, get) => ({
  state: mockState(), mode: 'mock',
  unitUrl: typeof window !== 'undefined' && window.location.protocol.startsWith('http')
    ? window.location.origin : 'http://192.168.155.1:7411',
  status: 'Connecting to unit…',
  selectedTrack: 1, selectedPad: 1, playheadBeat: 0, activePad: null,
  files: mockFiles, bottomTab: 'mirror', showBrowser: true, showInspector: true, showBottom: true,
  helperStatus: 'Not checked yet',
  log: ['Connecting to the unit automatically; mock mode if unreachable.'],
  lastResult: null,
  setUnitUrl: (v) => set({ unitUrl: v }),
  setBottomTab: (t) => set({ bottomTab: t, showBottom: true }),
  togglePanel: (p) => set((s) => ({ [p]: !s[p] }) as Partial<Store>),
  // Merge a pushed snapshot over the local model: fields the service does
  // not report (chop settings, tuner) keep their local values.
  applyState: (raw) => set((s) => {
    const state = normalizeState(raw, s.state);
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

  play: () => { void get().command({ type: 'play' }, (s) => { s.transport.playing = true; return s; }); },
  stop: () => {
    set({ playheadBeat: 0 });
    void get().command({ type: 'stop' }, (s) => { s.transport.playing = false; return s; });
  },
  setBpm: (bpm) => {
    const v = Math.max(30, Math.min(300, Math.round(bpm) || 92));
    void get().command({ type: 'set_bpm', bpm: v }, (s) => { s.transport.bpm = v; return s; });
  },
  selectSequence: (n) => {
    void get().command({ type: 'select_sequence', sequence: n }, (s) => {
      s.transport.sequence = n;
      if (get().mode === 'mock') s.transport.bars = sequences.find((q) => q.id === n)?.bars ?? s.transport.bars;
      return s;
    });
  },
  setSequenceBars: (bars) => {
    const v = clamp(Math.round(bars), 1, 64);
    void get().command({ type: 'set_sequence_bars', bars: v }, (s) => { s.transport.bars = v; return s; });
  },
  triggerPad: (id) => {
    const pad = get().state.pads.find((p) => p.id === id);
    set({ selectedPad: id, activePad: id });
    window.setTimeout(() => { if (get().activePad === id) set({ activePad: null }); }, 180);
    if (get().mode === 'mock') previewPad(id, pad?.volume ?? 0.8);
    void get().command({ type: 'trigger_pad', pad: id }, (s) => s);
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
    const note: Note = {
      id: newNoteId(), pad, step, pitch: PAD_PITCH[pad - 1],
      velocity: 0.85, lengthSteps: 1,
    };
    void get().command({
      type: 'add_note', track: trackId, pad, step,
      velocity: Math.round(note.velocity * 127), lengthSteps: note.lengthSteps,
    }, (s) => {
      const t = s.tracks.find((x) => x.id === trackId);
      if (t && !t.notes.some((n) => n.pad === pad && n.step === step)) t.notes.push(note);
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
      if (n) { n.step = toStep; n.pad = toPad; n.pitch = PAD_PITCH[toPad - 1]; }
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

  autoAssignChop: () => {
    const { chop } = get().state;
    const capacity = Math.max(0, 16 - chop.autoAssignStartPad + 1);
    const assigned = chop.slices.slice(0, capacity);
    void get().command({
      type: 'chop_assign', confirm: true, startPad: chop.autoAssignStartPad,
      sample: chop.sourcePath, path: chop.sourcePath,
      slices: assigned.map((slice) => ({
        startSample: slice.startSample ?? Math.round(slice.start * 441000),
        endSample: slice.endSample ?? Math.round(slice.end * 441000),
        peak: slice.peak ?? 0, rms: slice.rms ?? 0,
      })),
    }, (s) => {
      assigned.forEach((slice, i) => {
        const padId = chop.autoAssignStartPad + i;
        const target = s.chop.slices.find((x) => x.id === slice.id);
        const padState = s.pads.find((p) => p.id === padId);
        if (target && padState) {
          target.assignedPad = padId;
          padState.sample.name = s.chop.sourceName || padState.sample.name;
          padState.sample.path = s.chop.sourcePath || padState.sample.path;
          padState.sample.trimStart = target.start;
          padState.sample.trimEnd = target.end;
          padState.sample.startSample = target.startSample ?? padState.sample.startSample;
          padState.sample.endSample = target.endSample ?? padState.sample.endSample;
          padState.sample.sliceIndex = target.index - 1;
          padState.sample.loop = false;
        }
      });
      return s;
    });
    const skipped = chop.slices.length - assigned.length;
    get().note(`Auto-assign (model): ${assigned.length} slices to pads ${chop.autoAssignStartPad}–${chop.autoAssignStartPad + assigned.length - 1}${skipped > 0 ? `; ${skipped} slices left unassigned (past pad 16)` : ''}.`);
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
    set({ status: `Connecting to ${unitUrl}…` });
    try {
      // No local fallback on first connect: mock notes/trim must not be
      // presented as the unit's state. Missing Phase 2 fields default.
      const s = await fetchState(unitUrl);
      ws?.close();
      ws = openEvents(unitUrl,
        (raw) => get().applyState(raw),
        () => {
          if (get().mode === 'connected') {
            set({ status: 'Event stream closed — state may be stale' });
          }
        });
      set({
        state: { ...s, unit: { ...s.unit, connected: true } },
        mode: 'connected', status: `Connected to ${unitUrl}`, lastResult: null,
        selectedTrack: s.tracks.some((t) => t.id === s.selection.track) ? s.selection.track : 1,
        selectedPad: s.selection.pad,
      });
      get().note('Connected. Commands now go to the unit; the banner reports applied vs model-only.');
    } catch (e) {
      set({
        status: `Could not connect (${e instanceof Error ? e.message : 'network error'}). Still in mock mode.`,
      });
    }
  },
  useMock: () => {
    ws?.close();
    ws = null;
    set({
      mode: 'mock', state: mockState(), status: 'Mock mode — no unit needed',
      playheadBeat: 0, lastResult: null, selectedTrack: 1, selectedPad: 1,
    });
  },
}));
