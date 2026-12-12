// Phase 2 companion state shape.
//
// The unit service may still answer with the Phase 1 shape (one track, no
// notes / sample trim / chop / tuner fields). `normalizeState` upgrades any
// partial snapshot to the full Phase 2 shape, merging a local fallback for
// fields the service does not report yet, so the UI never crashes on an
// older service and never silently drops the local Phase 2 model.

export interface Note {
  id: string;
  /** Pad 1-16 that plays this note. */
  pad: number;
  /** 16th-note step within the sequence, 0-based. */
  step: number;
  /** MIDI pitch (used by the tuner/key model and melodic tracks). */
  pitch: number;
  velocity: number; // 0-1
  lengthSteps: number;
}

export interface Track {
  id: number;
  name: string;
  color: string;
  /** Sample path assigned to the track, if any (service `sample`). */
  sample: string;
  volume: number; // 0-1
  pan: number; // -1..1
  mute: boolean;
  solo: boolean;
  notes: Note[];
}

export interface PadSample {
  name: string;
  path: string;
  durationSec: number;
  /** Normalised trim points, 0-1 of the sample length. */
  trimStart: number;
  trimEnd: number;
  loop: boolean;
  reverse: boolean;
  normalize: boolean;
  gainDb: number; // -24..+12
  tuneSemitones: number; // -12..+12
  tuneCents: number; // -100..+100
  /** Trim in sample frames (service `sampleState.start/end`); 0 end = EOF. */
  startSample: number;
  endSample: number;
  sliceIndex: number; // chop slice this pad came from, -1 = none
  peak: number;
  rms: number;
}

export interface Pad {
  id: number;
  name: string;
  color: string;
  volume: number; // 0-1
  sample: PadSample;
}

export interface ChopSlice {
  id: string;
  index: number; // 1-based
  name: string;
  /** Normalised positions in the source sample, 0-1. */
  start: number;
  end: number;
  /** Pad this slice is assigned to, or null. */
  assignedPad: number | null;
  startSample?: number;
  endSample?: number;
  peak?: number;
  rms?: number;
}

export interface ChopState {
  sourcePad: number;
  sourceName: string;
  sourcePath: string;
  sensitivity: number; // 0-1
  minSliceMs: number;
  slices: ChopSlice[];
  autoAssignStartPad: number;
}

export interface TunerState {
  /** e.g. "A4", or "—" when nothing is detected. */
  note: string;
  cents: number; // -50..+50 from the named note
  frequencyHz: number;
  key: string; // e.g. "A minor"
  scale: string;
  confidence: number; // 0-1
  /** Where the reading came from. "model" = local estimate, not measured. */
  source: 'model' | 'mic' | 'unit';
}

export interface Job { id: string; type: string; status: string; progress: number; }

export interface UnitState {
  unit: { firmware: string; modVersion: string; connected: boolean };
  transport: { playing: boolean; bpm: number; sequence: number; bars: number };
  tracks: Track[]; // always 16 after normalisation
  pads: Pad[]; // always 16 after normalisation
  metronome: { on: boolean; volume: number; countInBars: number };
  routing: { direction: string; buffer: number; preset: string; helperPresent: boolean };
  chop: ChopState;
  tuner: TunerState;
  selection: { track: number; pad: number };
  jobs: Job[];
}

/** Result of POST /api/command, as reported by the unit service. */
export interface CommandResult {
  ok: boolean;
  command: string;
  /** True only when the change actually reached the unit. */
  applied: boolean;
  modelUpdated: boolean;
  reason?: string;
  error?: string;
  warning?: string;
  result?: unknown;
  state?: unknown;
}

export interface FileNode { name: string; path: string; kind: 'folder' | 'file'; children?: FileNode[]; size?: number; }

export const MCP_TOOLS = ['get_state','get_project','get_tracks','get_pads','get_sequences','get_parameters','screenshot','play','stop','trigger_pad','set_bpm','select_sequence','select_track','select_pad','set_parameter','set_track_volume','set_pad_volume','set_mute','set_solo','set_knob_fx','set_metronome','list_files','upload_sample','download_file','load_project','save_project','assign_sample_to_pad','get_routing','set_routing_preset','set_direction','set_buffer','start_job','job_status','cancel_job'] as const;

/** Default MIDI pitch per pad (GM-ish drum map, pads 1-16). */
export const PAD_PITCH = [36, 38, 42, 46, 39, 37, 43, 48, 49, 51, 70, 63, 56, 60, 62, 64];

export function defaultSample(_padId: number): PadSample {
  return {
    name: '', path: '', durationSec: 0,
    trimStart: 0, trimEnd: 1,
    loop: false, reverse: false, normalize: false,
    gainDb: 0, tuneSemitones: 0, tuneCents: 0,
    startSample: 0, endSample: 0, sliceIndex: -1, peak: 0, rms: 0,
  };
}

export function defaultChop(): ChopState {
  return { sourcePad: 14, sourceName: '', sourcePath: '', sensitivity: 0.6, minSliceMs: 120, slices: [], autoAssignStartPad: 1 };
}

export function defaultTuner(): TunerState {
  return { note: '—', cents: 0, frequencyHz: 0, key: '—', scale: '—', confidence: 0, source: 'model' };
}

type Rec = Record<string, unknown>;
const rec = (v: unknown): Rec => (v && typeof v === 'object' && !Array.isArray(v) ? (v as Rec) : {});
const arr = (v: unknown): unknown[] => (Array.isArray(v) ? v : []);
const num = (v: unknown, d: number): number => (typeof v === 'number' && Number.isFinite(v) ? v : d);
const str = (v: unknown, d: string): string => (typeof v === 'string' && v !== '' ? v : d);
const bool = (v: unknown, d: boolean): boolean => (typeof v === 'boolean' ? v : d);
export const clamp = (v: number, lo: number, hi: number): number => Math.max(lo, Math.min(hi, v));

function normNote(raw: unknown, trackId: number, i: number): Note {
  const n = rec(raw);
  const pad = clamp(Math.round(num(n.pad, 1)), 1, 16);
  const rawVelocity = num(n.velocity, 0.8);
  return {
    id: typeof n.id === 'number' ? String(n.id) : str(n.id, `t${trackId}-n${i + 1}`),
    pad,
    step: Math.max(0, Math.round(num(n.step, num(n.startTick, 0) / 24))),
    pitch: clamp(Math.round(num(n.pitch, PAD_PITCH[pad - 1])), 0, 127),
    // Service velocity is 1-127; the UI model uses 0-1.
    velocity: clamp(rawVelocity > 1 ? rawVelocity / 127 : rawVelocity, 0, 1),
    lengthSteps: Math.max(1, Math.round(num(n.lengthSteps, num(n.lengthTicks, 24) / 24))),
  };
}

function normSample(raw: unknown, fallback: PadSample | undefined, padId: number): PadSample {
  const s = rec(raw);
  const base = fallback ?? defaultSample(padId);
  const path = str(s.path, base.path);
  const durationSec = Math.max(0, num(s.durationSec, base.durationSec));
  const totalFrames = durationSec > 0 ? durationSec * 44100 : 0;
  const startSample = Math.max(0, Math.round(num(s.startSample, num(s.start, base.startSample))));
  const endSample = Math.max(0, Math.round(num(s.endSample, num(s.end, base.endSample))));
  // Service trim is in sample frames (sampleState.start/end, end 0 = EOF);
  // convert to the UI's normalised trim when the duration is known.
  let trimStart = clamp(num(s.trimStart, base.trimStart), 0, 1);
  let trimEnd = clamp(num(s.trimEnd, base.trimEnd), 0, 1);
  if (totalFrames > 0 && (s.start !== undefined || s.end !== undefined)) {
    trimStart = clamp(startSample / totalFrames, 0, 1);
    trimEnd = endSample > 0 ? clamp(endSample / totalFrames, 0, 1) : 1;
  }
  const tuneTotal = num(s.tuneSemitones, base.tuneSemitones + base.tuneCents / 100);
  const tuneSemitones = clamp(Math.trunc(tuneTotal), -12, 12);
  return {
    name: str(s.name, path ? (path.split('/').pop() ?? base.name) : base.name),
    path,
    durationSec,
    trimStart: Math.min(trimStart, trimEnd),
    trimEnd: Math.max(trimStart, trimEnd),
    loop: bool(s.loop, base.loop),
    reverse: bool(s.reverse, base.reverse),
    normalize: bool(s.normalize, base.normalize),
    gainDb: clamp(num(s.gainDb, base.gainDb), -24, 12),
    tuneSemitones,
    tuneCents: s.tuneCents !== undefined
      ? clamp(Math.round(num(s.tuneCents, base.tuneCents)), -100, 100)
      : clamp(Math.round((tuneTotal - tuneSemitones) * 100), -100, 100),
    startSample,
    endSample,
    sliceIndex: Math.round(num(s.sliceIndex, base.sliceIndex)),
    peak: num(s.peak, base.peak),
    rms: num(s.rms, base.rms),
  };
}

function normChop(raw: unknown, fallback: ChopState | undefined): ChopState {
  if (!raw || typeof raw !== 'object') return fallback ? structuredClone(fallback) : defaultChop();
  const c = rec(raw);
  const base = fallback ?? defaultChop();
  return {
    sourcePad: clamp(Math.round(num(c.sourcePad, base.sourcePad)), 1, 16),
    sourceName: str(c.sourceName, base.sourceName),
    sourcePath: str(c.sourcePath, base.sourcePath),
    sensitivity: clamp(num(c.sensitivity, base.sensitivity), 0, 1),
    minSliceMs: clamp(Math.round(num(c.minSliceMs, base.minSliceMs)), 10, 5000),
    autoAssignStartPad: clamp(Math.round(num(c.autoAssignStartPad, base.autoAssignStartPad)), 1, 16),
    slices: arr(c.slices).map((rawSlice, i) => {
      const s = rec(rawSlice);
      const start = clamp(num(s.start, 0), 0, 1);
      const end = clamp(num(s.end, 1), 0, 1);
      return {
        id: str(s.id, `slice-${i + 1}`),
        index: Math.round(num(s.index, i + 1)),
        name: str(s.name, `Slice ${i + 1}`),
        start: Math.min(start, end),
        end: Math.max(start, end),
        assignedPad: typeof s.assignedPad === 'number' ? clamp(Math.round(s.assignedPad), 1, 16) : null,
        startSample: typeof s.startSample === 'number' ? s.startSample : undefined,
        endSample: typeof s.endSample === 'number' ? s.endSample : undefined,
        peak: typeof s.peak === 'number' ? s.peak : undefined,
        rms: typeof s.rms === 'number' ? s.rms : undefined,
      };
    }),
  };
}

function normTuner(raw: unknown, fallback: TunerState | undefined): TunerState {
  if (!raw || typeof raw !== 'object') return fallback ? { ...fallback } : defaultTuner();
  const t = rec(raw);
  const base = fallback ?? defaultTuner();
  const source = t.source === 'mic' || t.source === 'unit' ? t.source : 'model';
  return {
    note: str(t.note, base.note),
    cents: clamp(num(t.cents, base.cents), -50, 50),
    frequencyHz: Math.max(0, num(t.frequencyHz, base.frequencyHz)),
    key: str(t.key, base.key),
    scale: str(t.scale, base.scale),
    confidence: clamp(num(t.confidence, base.confidence), 0, 1),
    source,
  };
}

/**
 * Upgrade a raw snapshot (Phase 1 or Phase 2, mock or unit) to the full
 * Phase 2 shape: at least 16 tracks with notes (more if the service has
 * duplicated tracks), 16 pads with sample trim, chop slices and
 * tuner/key. Fields the snapshot omits fall back to the local model
 * (`fallback`) when given, else to neutral defaults. Service spellings
 * are accepted throughout: notes carry numeric ids, velocity 1-127 and
 * lengthTicks; pad trim lives in `sampleState` as sample frames.
 */
export function normalizeState(raw: unknown, fallback?: UnitState): UnitState {
  const s = rec(raw);
  const unit = rec(s.unit);
  const transport = rec(s.transport);
  const sequence = rec(s.sequence);
  const metronome = rec(s.metronome);
  const routing = rec(s.routing);
  const selection = rec(s.selection);
  const rawTracks = arr(s.tracks).map(rec);
  const rawPads = arr(s.pads).map(rec);

  const normTrack = (t: Rec, id: number): Track => {
    const fb = fallback?.tracks.find((x) => x.id === id);
    return {
      id,
      name: str(t.name, fb?.name ?? `Track ${id}`),
      color: str(t.color, fb?.color ?? ''),
      sample: typeof t.sample === 'string' ? t.sample : (fb?.sample ?? ''),
      volume: clamp(num(t.volume, fb?.volume ?? 0.8), 0, 1),
      pan: clamp(num(t.pan, fb?.pan ?? 0), -1, 1),
      mute: bool(t.mute, fb?.mute ?? false),
      solo: bool(t.solo, fb?.solo ?? false),
      notes: Array.isArray(t.notes)
        ? arr(t.notes).map((n, j) => normNote(n, id, j))
        : structuredClone(fb?.notes ?? []),
    };
  };
  // Keep the service's track order (duplicates insert after their source),
  // then pad up to the 16-track exploded view.
  const tracks: Track[] = [];
  const seen = new Set<number>();
  for (const t of rawTracks) {
    const id = Math.round(num(t.id, 0));
    if (id >= 1 && !seen.has(id)) { seen.add(id); tracks.push(normTrack(t, id)); }
  }
  for (let id = 1; id <= 16; id++) {
    if (!seen.has(id)) { seen.add(id); tracks.push(normTrack({}, id)); }
  }

  const pads: Pad[] = Array.from({ length: 16 }, (_, i) => {
    const id = i + 1;
    const p = rawPads.find((x) => Math.round(num(x.id, 0)) === id) ?? {};
    const fb = fallback?.pads.find((x) => x.id === id);
    // Service pad: `sample` is a path string, settings in `sampleState`.
    // Companion/mock pad: `sample` is the settings object itself.
    const sampleRaw = p.sampleState !== undefined
      ? { ...rec(p.sampleState), path: typeof p.sample === 'string' && p.sample ? p.sample : rec(p.sampleState).path }
      : typeof p.sample === 'string'
        ? { path: p.sample }
        : p.sample;
    return {
      id,
      name: str(p.name, fb?.name ?? `Pad ${id}`),
      color: str(p.color, fb?.color ?? ''),
      volume: clamp(num(p.volume, fb?.volume ?? 0.8), 0, 1),
      sample: normSample(sampleRaw, fb?.sample, id),
    };
  });

  // The service has no chop object in state; slices live on pads as
  // sampleState.sliceIndex/start/end. Rebuild the slice list from pads
  // when neither the snapshot nor the local model has one.
  let chop = normChop(s.chop, fallback?.chop);
  if (chop.slices.length === 0) {
    const sliced = pads.filter((p) => p.sample.sliceIndex >= 0 && p.sample.path);
    if (sliced.length > 0) {
      const maxEnd = Math.max(...sliced.map((p) => p.sample.endSample), 1);
      chop = {
        ...chop,
        sourceName: sliced[0].sample.name,
        sourcePath: sliced[0].sample.path,
        autoAssignStartPad: sliced[0].id,
        slices: sliced
          .slice()
          .sort((a, b) => a.sample.sliceIndex - b.sample.sliceIndex)
          .map((p) => ({
            id: `slice-${p.sample.sliceIndex + 1}`,
            index: p.sample.sliceIndex + 1,
            name: `Slice ${p.sample.sliceIndex + 1}`,
            start: clamp(p.sample.startSample / maxEnd, 0, 1),
            end: clamp((p.sample.endSample || maxEnd) / maxEnd, 0, 1),
            assignedPad: p.id,
            startSample: p.sample.startSample,
            endSample: p.sample.endSample,
            peak: p.sample.peak,
            rms: p.sample.rms,
          })),
      };
    }
  }

  return {
    unit: {
      firmware: str(unit.firmware, fallback?.unit.firmware ?? 'unknown'),
      modVersion: str(unit.modVersion, fallback?.unit.modVersion ?? 'unknown'),
      connected: bool(unit.connected, fallback?.unit.connected ?? false),
    },
    transport: {
      playing: bool(transport.playing, fallback?.transport.playing ?? false),
      bpm: clamp(num(transport.bpm, fallback?.transport.bpm ?? 120), 20, 300),
      sequence: clamp(Math.round(num(transport.sequence, fallback?.transport.sequence ?? 1)), 1, 128),
      bars: clamp(Math.round(num(transport.bars, num(sequence.bars, fallback?.transport.bars ?? 4))), 1, 64),
    },
    tracks,
    pads,
    metronome: {
      on: bool(metronome.on, fallback?.metronome.on ?? false),
      volume: clamp(num(metronome.volume, fallback?.metronome.volume ?? 0.5), 0, 1),
      countInBars: clamp(Math.round(num(metronome.countInBars, fallback?.metronome.countInBars ?? 0)), 0, 2),
    },
    routing: {
      direction: str(routing.direction, fallback?.routing.direction ?? 'mpc_to_pc'),
      buffer: Math.round(num(routing.buffer, fallback?.routing.buffer ?? 256)),
      preset: str(routing.preset, fallback?.routing.preset ?? 'default'),
      helperPresent: bool(routing.helperPresent, fallback?.routing.helperPresent ?? false),
    },
    chop,
    tuner: normTuner(s.tuner, fallback?.tuner),
    selection: {
      track: Math.max(1, Math.round(num(selection.track, fallback?.selection.track ?? 1))),
      pad: clamp(Math.round(num(selection.pad, fallback?.selection.pad ?? 1)), 1, 16),
    },
    jobs: arr(s.jobs).map((rawJob, i) => {
      const j = rec(rawJob);
      return {
        id: str(j.id, `job-${i + 1}`),
        type: str(j.type, 'job'),
        status: str(j.status, 'unknown'),
        progress: clamp(num(j.progress, 0), 0, 1),
      };
    }),
  };
}

export const NOTE_NAMES = ['C', 'C#', 'D', 'D#', 'E', 'F', 'F#', 'G', 'G#', 'A', 'A#', 'B'];
export function pitchName(midi: number): string {
  return `${NOTE_NAMES[((midi % 12) + 12) % 12]}${Math.floor(midi / 12) - 1}`;
}
