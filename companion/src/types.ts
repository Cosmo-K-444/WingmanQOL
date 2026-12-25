// Phase 2 + Phase 3 companion state shape, plus shared page state
// for the sidebar redesign (companionPage / mpcPage).
//
// The unit service may still answer with the Phase 1 shape (one track, no
// notes / sample trim / chop / tuner fields). `normalizeState` upgrades any
// partial snapshot to the full Phase 2 shape, merging a local fallback for
// fields the service does not report yet, so the UI never crashes on an
// older service and never silently drops the local Phase 2 model.

/** MPC hardware pad orientation: PAD 1 bottom-left, PAD 16 top-right.
 *  Display order for 4x4 grids (top row first). */
export const PAD_DISPLAY_ORDER = [13,14,15,16, 9,10,11,12, 5,6,7,8, 1,2,3,4];
export function padsInDisplayOrder<T extends {id:number}>(pads:T[]):T[] {
  const byId=new Map(pads.map(p=>[p.id,p]));
  return PAD_DISPLAY_ORDER.map(id=>byId.get(id)).filter((p):p is T=>!!p);
}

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
  /** Tick position (96/quarter, 24/step); step is derived from it. */
  startTick: number;
  lengthTicks: number;
  /** F04 note fades in ticks, 0 = none. */
  fadeInTicks: number;
  fadeOutTicks: number;
  /** F04 note probability 0-1; 0 = muted note. */
  probability: number;
}

export interface AutomationPoint {
  id: string;
  param: string;
  /** F23 parameter display name (empty = param lane). */
  name: string;
  /** F23 parameter type; unknown = fail-closed. */
  type: string;
  /** F23 parameter owner; unknown = fail-closed. */
  owner: string;
  tick: number;
  value: number; // 0-1
}

export interface Track {
  id: number;
  name: string;
  color: string;
  /** Sample path assigned to the track, if any (service `sample`). */
  sample: string;
  /** MIDI note -> WAV sample path map from stock .xpj layersv.sampleFile. */
  noteSamples: Record<number, string>;
  trackType: string;
  midiClock: boolean;
  muteGroup: number;
  volume: number; // 0-1
  pan: number; // -1..1
  mute: boolean;
  solo: boolean;
  notes: Note[];
  automation: AutomationPoint[];
}

export type PageId = 'song' | 'tracks' | 'sample' | 'step-edit' | 'mixer'
  | 'pad-fx' | 'chop' | 'sample-select' | 'sample-record' | 'seq-record'
  | 'file' | 'routing' | 'mirror' | 'phase3' | 'settings';

export const PAGES: { id: PageId; label: string }[] = [
  { id: 'song', label: 'Song Arrange' },
  { id: 'tracks', label: 'Tracks' },
  { id: 'sample', label: 'Pad Sample' },
  { id: 'step-edit', label: 'Sequence' },
  { id: 'mixer', label: 'Mixer' },
  { id: 'pad-fx', label: 'Pad FX' },
  { id: 'chop', label: 'Chop' },
  { id: 'sample-select', label: 'Sample Select' },
  { id: 'sample-record', label: 'Sample Record' },
  { id: 'seq-record', label: 'Seq Record' },
  { id: 'file', label: 'File' },
  { id: 'routing', label: 'Routing' },
  { id: 'mirror', label: 'Mirror' },
  { id: 'phase3', label: 'Phase 3' },
  { id: 'settings', label: 'Settings' },
];
export const isPageId = (v: unknown): v is PageId =>
  typeof v === 'string' && PAGES.some((p) => p.id === v);

export interface SequenceNote {
  pitch: number;
  velocity: number; // 0-1
  startTick: number; // 96 PPQ
  lengthTicks: number;
}
export interface MusicalTrackInfo {
  trackIndex: number;
  name: string;
  noteForPad: Record<number, number>;
  sampleNameForNote: Record<number, string>;
  sampleFileForNote: Record<number, string>;
  volumeForPad?: Record<number, number>;
}
export interface SequenceInfo {
  id: number; name: string; bars: number;
  bpm?: number;
  tempoEnable?: boolean;
  mutes: Record<number, boolean>;
  solos: Record<number, boolean>;
  trackNotes: Record<number, SequenceNote[]>;
  projectTrackUsedNotes?: Record<number, number[]>;
}
export interface SongStep {
  id: number; sequence: number; repeats: number;
  overrideBars?: number;
  /** F17 per-step tempo; 0 = follow the transport BPM. */
  tempoBpm: number;
  /** Per-step colour (#rrggbb from fixed 70-colour palette; empty = default). */
  color?: string;
  /** Legacy arrange per-step silenced 1-based track IDs (kept for downgrade). */
  cellMutes: number[];
  /** Exact "<projectTrackIndex>:<bank>:<pad>" silenced in this step only. */
  cellPartMutes?: string[];
  /** Exact "<projectTrackIndex>:<bank>:<pad>" -> "#rrggbb" in this step only. */
  cellPartColors?: Record<string, string>;
  /** True when the step's sequence id no longer exists in the project. */
  missingSequence?: boolean;
  /** Legacy fields kept optional for backwards normalization only. */
  hold?: boolean;
  mode?: 'loop' | 'once';
}
export type FadeTarget = 'volume' | 'filter' | 'both';
export type SpreadMode = 'tick' | 'tune' | 'slice';
export interface TrackViewState {
  track: number; startTick: number; endTick: number;
  loopEnabled: boolean; loopStartTick: number; loopEndTick: number;
  fadeInTicks: number; fadeOutTicks: number;
  fadeTarget: FadeTarget;
}
export interface QuantizeState {
  recQuantizeEnabled: boolean; gridTicks: number; strength: number;
  swing: number; humanizeTicks: number; humanizeVelocity: number;
  humanizeLengthTicks: number;
  humanizeSeed: number;
  spreadMode: SpreadMode;
  spreadSemitones: number;
}
export interface MetronomeState {
  on: boolean; volume: number; countInBars: number;
  /** F19: click whenever playback is triggered. */
  global: boolean;
  sources: { pads: boolean; sequence: boolean; song: boolean };
  routing: string; excludeFromRecordings: boolean;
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

export interface MidiState {
  backendAvailable: boolean;
  backendDetail: string;
  stockClientFound: boolean;
  stockClientName: string;
  ready: boolean;
  note: string;
}
export function defaultMidi(): MidiState {
  return {
    backendAvailable: false, backendDetail: 'not reported by service',
    stockClientFound: false, stockClientName: '',
    ready: false,
    note: 'Pads/transport/sequence use stock MIDI input; the route to stock is auto-detected and works standalone without the companion.',
  };
}

export interface SurfaceState {
  seq: number;
  shiftHeld: boolean;
  selectedPad: number;
  leds: Record<number, number>;
  padColors: string[];
  knobs: { k1: number; k2: number; k3: number; cc19: number };
  fader: number;
  lastRx: { channel: number; note: number; velocity: number; pressed: boolean };
  unmeasuredObserved: { notes: number[]; missingNotes: number[]; cc19Seen: boolean; complete?: boolean };
  unknownCc: { cc: number; value: number; count: number };
}

export function defaultSurface(): SurfaceState {
  return {
    seq: 0,
    shiftHeld: false,
    selectedPad: 1,
    leds: {},
    padColors: Array(16).fill(''),
    knobs: { k1: -1, k2: -1, k3: -1, cc19: -1 },
    fader: -1,
    lastRx: { channel: -1, note: -1, velocity: 0, pressed: false },
    unmeasuredObserved: {
      notes: [],
      missingNotes: [],
      cc19Seen: true,
      complete: true,
    },
    unknownCc: { cc: -1, value: -1, count: 0 },
  };
}

/** 0.3.35 feedback loop detection status (unit state.feedback). */
export interface FeedbackLayerState {
  layer: string;
  active: boolean;
  available: boolean;
  detail: string;
}
export interface FeedbackState {
  /** Exact UI status string (approved spec values a-e). */
  status: string;
  routeStoppedByFeedback: boolean;
  cyclePath: string;
  graphDataMissing: boolean;
  layers: FeedbackLayerState[];
}
export function defaultFeedback(): FeedbackState {
  return {
    status: 'Feedback detector unavailable: no level or audio sample data.',
    routeStoppedByFeedback: false, cyclePath: '', graphDataMissing: false,
    layers: [],
  };
}

export interface BlackBoxSummary {
  buildFingerprint: string;
  loadedProjectPath: string;
  audioDropouts: number;
  slowActionsCount: number;
  maxActionMs: number;
  lastSlowAction: string;
  secretsIncluded: boolean;
  projectAudioIncluded: boolean;
}

export interface UnitState {
  unit: { firmware: string; modVersion: string; connected: boolean };
  transport: { playing: boolean; bpm: number; sequence: number; bars: number };
  tracks: Track[]; // always 16 after normalisation
  pads: Pad[]; // always 16 after normalisation
  metronome: MetronomeState;
  companionPage: PageId;
  mpcPage: PageId;
  currentPage: PageId;
  stockPage: PageId;
  mpcMode: string;
  mpcModeId: string;
  mpcOverlay: string;
  detectedPopup: string;
  detectedPopupId: string;
  /** G7 claimed committed popup: none/time-correct/sample-save/project-save/unknown. */
  committedPopup: string;
  pageSyncApplied: boolean;
  pageSyncReason: string;
  surface: SurfaceState;
  sequences: SequenceInfo[];
  song: SongStep[];
  songPlaying: boolean;
  /** F17 song chain step ids: current/next while playing, last selected. */
  songCurrent: number;
  songNext: number;
  songSelected: number;
  songPlayheadBar: number;
  songPlayheadPos: number;
  songLoopEnabled: boolean;
  songBraceStartBar: number;
  songBraceLengthBars: number;
  songOverlayOpen?: boolean;
  songOverlayError?: string;
  sidecarSyncStatus: 'ok' | 'mismatch' | 'missing_fingerprint' | 'damaged' | 'none';
  sidecarSyncWarning: string;
  songSaveFailed: boolean;
  songAutosaveDirty?: boolean;
  recoveryFiles?: { name: string; path: string; size: number; modified: number }[];
  readOnlyDemoProject?: boolean;
  musicalTracks?: MusicalTrackInfo[];
  mixerBuses?: {
    trackIndex: number;
    name: string;
    kind: 'submix' | 'output';
    programType: number;
    volume?: number;
    pan?: number;
    mute?: boolean;
    readOnly: boolean;
  }[];
  selectedProjectTrackIdx?: number;
  selectedPartKey?: string;
  rowLabelMode?: 'A' | 'B';
  partMutes?: string[];
  partSolos?: string[];
  partColors?: Record<string, string>;
  usedNotesByProjectTrack?: Record<number, number[]>;
  projectFingerprint: string;
  trackView: TrackViewState;
  quantize: QuantizeState;
  routing: { direction: string; buffer: number; preset: string; helperPresent: boolean };
  /** 0.3.35 feedback loop detection status. */
  feedback: FeedbackState;
  chop: ChopState;
  tuner: TunerState;
  selection: { track: number; pad: number };
  padBank: { letter: string; held: boolean; source: string; watchdog: string; disconnected: boolean; stale: boolean };
  midi: MidiState;
  jobs: Job[];
  loadedProjectPath: string;
  blackbox: BlackBoxSummary;
  wingman0336: Record<string, unknown>;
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

export const MCP_TOOLS = ['get_state','get_project','get_tracks','get_pads','get_sequences','get_parameters','screenshot','play','stop','trigger_pad','set_bpm','select_sequence','select_track','select_pad','set_parameter','set_track_volume','set_pad_volume','set_mute','set_solo','set_knob_fx','set_metronome','list_files','upload_sample','download_file','load_project','save_project','assign_sample_to_pad','get_routing','set_routing_preset','set_direction','set_buffer','start_job','job_status','cancel_job',
  'rename_track','set_track_pan','duplicate_track','clear_track','get_notes','add_note','delete_note','clear_notes','get_chops','chop_sample','set_chop_point','get_tuner','set_tuner_reference','get_key','set_key','get_sample_trim','set_sample_trim','apply_sample_trim',
  // Phase 3 + page sync
  'phase3_status','remote_tap','remote_control','pad_bank_hold','get_pad_bank','preview_automation_erase','get_page','set_companion_page','set_mpc_page','get_track_view','set_track_selection','set_selection_loop','apply_selection_fades','set_rec_quantize','quantize_notes','humanize_notes','spread_notes','create_sequence','rename_sequence','duplicate_sequence','delete_sequence','set_song_chain','add_song_step','remove_song_step','move_song_step','update_song_step','clear_song','play_song','get_mutes','set_mutes','clear_mutes','set_note_probability','get_metronome_schedule','get_automation','add_automation_point','erase_automation','clear_automation','undo_phase3','set_committed_popup','get_committed_popup','clear_selection_loop','get_midi_status','set_midi_settings',
  // 0.3.36 consolidated extensions
  'explode_track','set_track_meta','set_sequence_extra','capture_sequence_state','recall_sequence_state','set_chop_128','chop_extract','chop_assign_all','chop_remap','start_sample_job','start_stem_job','cancel_sample_job','set_sample_select','match_key_apply','load_kit','load_keygroup','load_sxq','load_pad_bank','set_mixer_extra','set_part_volume','set_mute_group_active','set_pad_eq','set_pad_fx','print_pad_fx','print_knob_fx','remove_pad_fx','set_sample_record','sample_record_action','set_seq_record','toggle_overdub_new_track','finish_overdub_pass','tracks_full_choice','trash_file','list_trash','restore_trash','rename_file','move_file','copy_file','mkdir_file','list_snapshots','restore_snapshot','scan_expansions','inspect_kit','unpack_xpn','debug_blackbox'] as const;

/** Default MIDI pitch per pad (GM-ish drum map, pads 1-16). */
export const PAD_PITCH = [36, 38, 42, 46, 39, 37, 43, 48, 49, 51, 70, 63, 56, 60, 62, 64];

/** 0.3.34 item 30: companion clicks send confirm:true automatically
 * for destructive commands; MCP/manual API still needs explicit
 * confirm:true; extra popups only for project delete / clear all + table confirms. */
export const DESTRUCTIVE_COMMANDS = new Set([
  'upload_sample', 'load_project', 'assign_sample_to_pad',
  'duplicate_track', 'clear_track', 'delete_note', 'clear_notes',
  'chop_sample', 'chop_assign', 'apply_sample_trim', 'apply_selection_fades',
  'quantize_notes', 'humanize_notes', 'spread_notes', 'delete_sequence',
  'clear_song', 'erase_automation', 'clear_automation',
  'explode_track', 'chop_extract', 'chop_assign_all', 'load_kit',
  'load_keygroup', 'load_sxq', 'load_pad_bank', 'print_pad_fx',
  'print_knob_fx', 'remove_pad_fx', 'trash_file', 'restore_trash',
  'move_file', 'restore_snapshot', 'unpack_xpn',
]);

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

export function defaultSequences(): SequenceInfo[] {
  // 0.3.56: no hard-coded Sequence 1 to Sequence 4 when no project loaded.
  return [];
}
export function defaultSong(): SongStep[] {
  // 0.3.56: no hard-coded default Song steps.
  return [];
}
export function defaultTrackView(): TrackViewState {
  return { track: 1, startTick: 0, endTick: 384, loopEnabled: false,
    loopStartTick: 0, loopEndTick: 384, fadeInTicks: 0, fadeOutTicks: 0,
    fadeTarget: 'volume' };
}
export function defaultQuantize(): QuantizeState {
  return { recQuantizeEnabled: false, gridTicks: 24, strength: 1, swing: 0,
    humanizeTicks: 6, humanizeVelocity: 8, humanizeLengthTicks: 0,
    humanizeSeed: 1, spreadMode: 'tick', spreadSemitones: 12 };
}
export function defaultMetronome(): MetronomeState {
  return { on: false, volume: 0.5, countInBars: 1, global: true,
    sources: { pads: true, sequence: true, song: true },
    routing: 'monitor-only', excludeFromRecordings: true };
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
  const startTick = Math.max(0, Math.round(num(n.startTick, num(n.step, 0) * 24)));
  const lengthTicks = Math.max(1, Math.round(num(n.lengthTicks, num(n.lengthSteps, 1) * 24)));
  return {
    id: typeof n.id === 'number' ? String(n.id) : str(n.id, `t${trackId}-n${i + 1}`),
    pad,
    step: Math.floor(startTick / 24),
    pitch: clamp(Math.round(num(n.pitch, PAD_PITCH[pad - 1])), 0, 127),
    // Service velocity is 1-127; the UI model uses 0-1.
    velocity: clamp(rawVelocity > 1 ? rawVelocity / 127 : rawVelocity, 0, 1),
    lengthSteps: Math.max(1, Math.round(lengthTicks / 24)),
    startTick, lengthTicks,
    fadeInTicks: Math.max(0, Math.round(num(n.fadeInTicks, 0))),
    fadeOutTicks: Math.max(0, Math.round(num(n.fadeOutTicks, 0))),
    probability: clamp(num(n.probability, 1), 0, 1),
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
 * Upgrade a raw snapshot (Phase 1 or Phase 2 shape) to the full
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
  const feedback = rec(s.feedback);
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
      noteSamples: (() => {
        const out: Record<number, string> = {};
        if (t.noteSamples && typeof t.noteSamples === 'object' && !Array.isArray(t.noteSamples)) {
          for (const [k, v] of Object.entries(t.noteSamples as Rec)) {
            const note = Number(k);
            if (Number.isInteger(note) && typeof v === 'string' && v) out[note] = v;
          }
          return out;
        }
        return fb?.noteSamples ?? out;
      })(),
      trackType: str(t.trackType, fb?.trackType ?? 'drum'),
      midiClock: bool(t.midiClock, fb?.midiClock ?? false),
      muteGroup: Math.max(0, Math.round(num(t.muteGroup, fb?.muteGroup ?? 0))),
      volume: clamp(num(t.volume, fb?.volume ?? 0.8), 0, 1),
      pan: clamp(num(t.pan, fb?.pan ?? 0), -1, 1),
      mute: bool(t.mute, fb?.mute ?? false),
      solo: bool(t.solo, fb?.solo ?? false),
      notes: Array.isArray(t.notes)
        ? arr(t.notes).map((n, j) => normNote(n, id, j))
        : structuredClone(fb?.notes ?? []),
      automation: Array.isArray(t.automation)
        ? arr(t.automation).map((rawPoint, j) => {
            const a = rec(rawPoint);
            return {
              id: typeof a.id === 'number' ? String(a.id) : str(a.id, `auto-${id}-${j + 1}`),
              param: str(a.param, 'volume'),
              name: str(a.name, str(a.param, 'volume')),
              type: str(a.type, 'unknown'),
              owner: str(a.owner, 'unknown'),
              tick: Math.max(0, Math.round(num(a.tick, num(a.step, 0) * 24))),
              value: clamp(num(a.value, 0), 0, 1),
            };
          })
        : structuredClone(fb?.automation ?? []),
    };
  };
  // Keep the service's real track order (no Submix/Outputs), and always
  // pad missing lane ids 1..16 as empty lanes so all 16 lanes show.
  const tracks: Track[] = [];
  const seen = new Set<number>();
  for (const t of rawTracks) {
    const id = Math.round(num(t.id, 0));
    if (id >= 1 && !seen.has(id)) { seen.add(id); tracks.push(normTrack(t, id)); }
  }
  for (let id = 1; id <= 16; id++) {
    if (!seen.has(id)) {
      seen.add(id);
      tracks.push({
        id,
        name: `Track ${id}`,
        color: '',
        sample: '',
        noteSamples: {},
        trackType: 'drum',
        midiClock: false,
        muteGroup: 0,
        volume: 0.8,
        pan: 0,
        mute: false,
        solo: false,
        notes: [],
        automation: [],
      });
    }
  }
  tracks.sort((a, b) => a.id - b.id);

  const pads: Pad[] = Array.from({ length: 16 }, (_, i) => {
    const id = i + 1;
    const p = rawPads.find((x) => Math.round(num(x.id, 0)) === id) ?? {};
    const fb = fallback?.pads.find((x) => x.id === id);
    // Service pad: `sample` is a path string, settings in `sampleState`.
    // Older snapshot pad: `sample` is the settings object itself.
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
    metronome: (() => {
      const base = fallback?.metronome ?? defaultMetronome();
      const sources = rec(metronome.sources);
      return {
        on: bool(metronome.on, base.on),
        volume: clamp(num(metronome.volume, base.volume), 0, 1),
        countInBars: clamp(Math.round(num(metronome.countInBars, base.countInBars)), 0, 2),
        global: bool(metronome.global, bool(metronome.wheneverPlayback, base.global)),
        sources: {
          pads: bool(sources.pads, base.sources.pads),
          sequence: bool(sources.sequence, base.sources.sequence),
          song: bool(sources.song, base.sources.song),
        },
        routing: str(metronome.routing, base.routing),
        excludeFromRecordings: bool(metronome.excludeFromRecordings, base.excludeFromRecordings),
      };
    })(),
    companionPage: isPageId(s.companionPage) ? s.companionPage
      : isPageId(rec(s.page).companionPage) ? (rec(s.page).companionPage as PageId)
      : fallback?.companionPage ?? 'tracks',
    mpcPage: isPageId(s.mpcPage) ? s.mpcPage
      : isPageId(rec(s.page).mpcPage) ? (rec(s.page).mpcPage as PageId)
      : fallback?.mpcPage ?? 'tracks',
    currentPage: isPageId(s.currentPage) ? s.currentPage
      : isPageId(rec(s.page).currentPage) ? (rec(s.page).currentPage as PageId)
      : isPageId(s.mpcPage) ? s.mpcPage
      : fallback?.currentPage ?? 'tracks',
    stockPage: isPageId(s.stockPage) ? s.stockPage
      : isPageId(rec(s.page).stockPage) ? (rec(s.page).stockPage as PageId)
      : fallback?.stockPage ?? 'tracks',
    mpcMode: str(rec(s.page).mpcMode, fallback?.mpcMode ?? 'unknown'),
    mpcModeId: str(rec(s.page).mpcModeId, fallback?.mpcModeId ?? '0x0000'),
    mpcOverlay: str(rec(s.page).mpcOverlay, fallback?.mpcOverlay ?? 'unknown'),
    detectedPopup: str(rec(s.page).detectedPopup, fallback?.detectedPopup ?? 'unknown'),
    detectedPopupId: str(rec(s.page).detectedPopupId, fallback?.detectedPopupId ?? '0x0000'),
    committedPopup: str(rec(s.page).committedPopup, fallback?.committedPopup ?? 'unknown'),
    pageSyncApplied: bool(rec(s.page).syncApplied, fallback?.pageSyncApplied ?? false),
    pageSyncReason: str(rec(s.page).syncReason, fallback?.pageSyncReason
      ?? 'Page sync model only: MPC screen dispatch hook unpinned; not applied to unit.'),
    surface: (() => {
      const base = fallback?.surface ?? defaultSurface();
      const sf = rec(s.surface);
      if (!s.surface) return structuredClone(base);
      const rawLeds = rec(sf.leds);
      const leds: Record<number, number> = {};
      for (const [k, v] of Object.entries(rawLeds)) {
        const cc = Number(k);
        if (Number.isInteger(cc) && cc >= 0 && cc < 128 && typeof v === 'number') {
          leds[cc] = clamp(Math.round(v), 0, 127);
        }
      }
      const rawColors = arr(sf.padColors);
      const padColors = Array.from({ length: 16 }, (_, idx) =>
        typeof rawColors[idx] === 'string' ? (rawColors[idx] as string) : (base.padColors[idx] ?? ''));
      const kn = rec(sf.knobs);
      const lr = rec(sf.lastRx);
      const un = rec(sf.unmeasuredObserved);
      const uc = rec(sf.unknownCc);
      return {
        seq: Math.max(0, Math.round(num(sf.seq, base.seq))),
        shiftHeld: bool(sf.shiftHeld, base.shiftHeld),
        selectedPad: clamp(Math.round(num(sf.selectedPad, base.selectedPad)), 1, 16),
        leds,
        padColors,
        knobs: {
          k1: Math.round(num(kn.k1, base.knobs.k1)),
          k2: Math.round(num(kn.k2, base.knobs.k2)),
          k3: Math.round(num(kn.k3, base.knobs.k3)),
          cc19: Math.round(num(kn.cc19, base.knobs.cc19)),
        },
        fader: Math.round(num(sf.fader, base.fader)),
        lastRx: {
          channel: Math.round(num(lr.channel, base.lastRx.channel)),
          note: Math.round(num(lr.note, base.lastRx.note)),
          velocity: Math.round(num(lr.velocity, base.lastRx.velocity)),
          pressed: bool(lr.pressed, base.lastRx.pressed),
        },
        unmeasuredObserved: {
          notes: Array.isArray(un.notes)
            ? arr(un.notes).filter((x): x is number => typeof x === 'number' && Number.isInteger(x))
            : [...base.unmeasuredObserved.notes],
          missingNotes: Array.isArray(un.missingNotes)
            ? arr(un.missingNotes).filter((x): x is number => typeof x === 'number' && Number.isInteger(x))
            : [...base.unmeasuredObserved.missingNotes],
          cc19Seen: bool(un.cc19Seen, base.unmeasuredObserved.cc19Seen),
          complete: bool(un.complete, true),
        },
        unknownCc: {
          cc: Math.round(num(uc.cc, base.unknownCc.cc)),
          value: Math.round(num(uc.value, base.unknownCc.value)),
          count: Math.max(0, Math.round(num(uc.count, base.unknownCc.count))),
        },
      };
    })(),
    sequences: Array.isArray(s.sequences)
      ? arr(s.sequences).map((rawSeq, i) => {
          const q = rec(rawSeq);
          const mutes: Record<number, boolean> = {};
          for (const [k, v] of Object.entries(rec(q.mutes))) {
            const trackId = Number(k);
            if (Number.isInteger(trackId) && typeof v === 'boolean') mutes[trackId] = v;
          }
          const solos: Record<number, boolean> = {};
          for (const [k, v] of Object.entries(rec(q.solos))) {
            const trackId = Number(k);
            if (Number.isInteger(trackId) && typeof v === 'boolean') solos[trackId] = v;
          }
          const trackNotes: Record<number, SequenceNote[]> = {};
          for (const [k, v] of Object.entries(rec(q.trackNotes))) {
            const trackId = Number(k);
            if (!Number.isInteger(trackId) || !Array.isArray(v)) continue;
            trackNotes[trackId] = v.map((rawN) => {
              const n = rec(rawN);
              const rv = num(n.velocity, 0.8);
              return {
                pitch: clamp(Math.round(num(n.pitch, 36)), 0, 127),
                velocity: clamp(rv > 1 ? rv / 127 : rv, 0, 1),
                startTick: Math.max(0, Math.round(num(n.startTick, 0))),
                lengthTicks: Math.max(1, Math.round(num(n.lengthTicks, 24))),
              };
            });
          }
          const projectTrackUsedNotes: Record<number, number[]> = {};
          for (const [k, v] of Object.entries(rec(q.projectTrackUsedNotes))) {
            const pti = Number(k);
            if (!Number.isInteger(pti) || !Array.isArray(v)) continue;
            projectTrackUsedNotes[pti] = v.filter((n): n is number => typeof n === 'number' && Number.isInteger(n));
          }
          return {
            id: Math.max(1, Math.round(num(q.id, i + 1))),
            name: str(q.name, `Sequence ${i + 1}`),
            bars: clamp(Math.round(num(q.bars, 4)), 1, 64),
            bpm: typeof q.bpm === 'number' && Number.isFinite(q.bpm) ? q.bpm : undefined,
            tempoEnable: typeof q.tempoEnable === 'boolean' ? q.tempoEnable : undefined,
            mutes,
            solos,
            trackNotes,
            projectTrackUsedNotes,
          };
        })
      : defaultSequences(),
    song: (() => {
      const rawSong = rec(s.song);
      const steps = Array.isArray(rawSong.steps) ? rawSong.steps
        : Array.isArray(s.song) ? s.song : null;
      if (!steps) return defaultSong();
      return arr(steps).map((rawStep, i) => {
        const st = rec(rawStep);
        const cm = Array.isArray(st.cellMutes)
          ? st.cellMutes
              .map((v) => (typeof v === 'object' && v ? Math.round(num(rec(v).track, 0)) : Math.round(num(v, 0))))
              .filter((v) => v >= 1 && v <= 64)
          : [];
        const cpm = Array.isArray(st.cellPartMutes)
          ? st.cellPartMutes.filter((v): v is string => typeof v === 'string' && v.length > 0)
          : [];
        const cpc: Record<string, string> = {};
        for (const [k, v] of Object.entries(rec(st.cellPartColors))) {
          if (typeof v === 'string' && /^#[0-9a-fA-F]{6}$/.test(v)) cpc[k] = v;
        }
        return {
          id: Math.max(1, Math.round(num(st.id, i + 1))),
          sequence: Math.max(1, Math.round(num(st.sequence, 1))),
          repeats: clamp(Math.round(num(st.repeats, 1)), 1, 64),
          overrideBars: Math.max(0, Math.round(num(st.overrideBars, 0))),
          tempoBpm: clamp(Math.round(num(st.tempoBpm, 0)), 0, 300),
          color: typeof st.color === 'string' && /^#[0-9a-fA-F]{6}$/.test(st.color) ? st.color : '',
          cellMutes: Array.from(new Set(cm)).sort((a, b) => a - b),
          cellPartMutes: Array.from(new Set(cpm)).sort(),
          cellPartColors: cpc,
          missingSequence: typeof st.missingSequence === 'boolean' ? st.missingSequence : undefined,
        };
      });
    })(),
    songPlaying: bool(rec(s.song).playing, fallback?.songPlaying ?? false),
    songCurrent: Math.max(0, Math.round(num(rec(s.song).current, fallback?.songCurrent ?? 0))),
    songNext: Math.max(0, Math.round(num(rec(s.song).next, fallback?.songNext ?? 0))),
    songSelected: Math.max(0, Math.round(num(rec(s.song).selected, fallback?.songSelected ?? 0))),
    songPlayheadBar: Math.max(0, Math.round(num(rec(s.song).playheadBar, fallback?.songPlayheadBar ?? 0))),
    songPlayheadPos: Math.max(0, num(rec(s.song).playheadPos, num(rec(s.song).playheadBar, fallback?.songPlayheadPos ?? 0))),
    songLoopEnabled: bool(rec(s.song).loopEnabled, fallback?.songLoopEnabled ?? true),
    songBraceStartBar: Math.max(0, Math.round(num(rec(s.song).braceStartBar, fallback?.songBraceStartBar ?? 0))),
    songBraceLengthBars: Math.max(0, Math.round(num(rec(s.song).braceLengthBars, fallback?.songBraceLengthBars ?? 0))),
    songOverlayOpen: typeof s.songOverlayOpen === 'boolean'
      ? s.songOverlayOpen
      : bool(rec(s.song).overlayOpen, fallback?.songOverlayOpen ?? false),
    songOverlayError: typeof s.songOverlayError === 'string'
      ? s.songOverlayError
      : (typeof rec(s.song).overlayError === 'string'
        ? String(rec(s.song).overlayError)
        : (fallback?.songOverlayError ?? '')),
    sidecarSyncStatus: (() => {
      const v = s.sidecarSyncStatus ?? rec(s.song).sidecarSyncStatus;
      return v === 'ok' || v === 'mismatch' || v === 'missing_fingerprint' || v === 'damaged'
        ? v : (fallback?.sidecarSyncStatus ?? 'none');
    })(),
    sidecarSyncWarning: typeof s.sidecarSyncWarning === 'string'
      ? s.sidecarSyncWarning
      : (typeof rec(s.song).sidecarSyncWarning === 'string' ? String(rec(s.song).sidecarSyncWarning) : (fallback?.sidecarSyncWarning ?? '')),
    songSaveFailed: typeof s.songSaveFailed === 'boolean'
      ? s.songSaveFailed
      : bool(rec(s.song).songSaveFailed, false),
    songAutosaveDirty: typeof s.songAutosaveDirty === 'boolean'
      ? s.songAutosaveDirty
      : bool(rec(s.song).songAutosaveDirty, fallback?.songAutosaveDirty ?? false),
    recoveryFiles: Array.isArray(s.recoveryFiles)
      ? arr(s.recoveryFiles).map((v) => {
          const r = rec(v);
          return {
            name: str(r.name, ''),
            path: str(r.path, ''),
            size: Math.round(num(r.size, 0)),
            modified: Math.round(num(r.modified, 0)),
          };
        }).filter((r) => r.name !== '')
      : (fallback?.recoveryFiles ?? []),
    readOnlyDemoProject: typeof s.readOnlyDemoProject === 'boolean'
      ? s.readOnlyDemoProject
      : bool(rec(s.song).readOnlyDemoProject, fallback?.readOnlyDemoProject ?? false),
    musicalTracks: (() => {
      const raw = rec(s.song).musicalTracks;
      if (!Array.isArray(raw)) return fallback?.musicalTracks ?? [];
      return arr(raw).map((m) => {
        const o = rec(m);
        const noteForPad: Record<number, number> = {};
        for (const [k, v] of Object.entries(rec(o.noteForPad))) {
          if (typeof v === 'number') noteForPad[Number(k)] = v;
        }
        const sampleNameForNote: Record<number, string> = {};
        for (const [k, v] of Object.entries(rec(o.sampleNameForNote))) {
          if (typeof v === 'string') sampleNameForNote[Number(k)] = v;
        }
        const sampleFileForNote: Record<number, string> = {};
        for (const [k, v] of Object.entries(rec(o.sampleFileForNote))) {
          if (typeof v === 'string') sampleFileForNote[Number(k)] = v;
        }
        const volumeForPad: Record<number, number> = {};
        for (const [k, v] of Object.entries(rec(o.volumeForPad))) {
          if (typeof v === 'number') volumeForPad[Number(k)] = v;
        }
        return {
          trackIndex: Math.round(num(o.trackIndex, 0)),
          name: str(o.name, ''),
          noteForPad,
          sampleNameForNote,
          sampleFileForNote,
          volumeForPad,
        };
      });
    })(),
    selectedProjectTrackIdx: Math.max(0, Math.round(num(rec(s.song).selectedProjectTrackIdx, fallback?.selectedProjectTrackIdx ?? 0))),
    selectedPartKey: typeof rec(s.song).selectedPartKey === 'string' ? String(rec(s.song).selectedPartKey) : (fallback?.selectedPartKey ?? ''),
    rowLabelMode: rec(s.song).rowLabelMode === 'A' ? 'A' : (rec(s.song).rowLabelMode === 'B' ? 'B' : (fallback?.rowLabelMode ?? 'B')),
    partMutes: Array.isArray(rec(s.song).partMutes)
      ? arr(rec(s.song).partMutes).filter((v): v is string => typeof v === 'string')
      : (fallback?.partMutes ?? []),
    partSolos: Array.isArray(rec(s.song).partSolos)
      ? arr(rec(s.song).partSolos).filter((v): v is string => typeof v === 'string')
      : (fallback?.partSolos ?? []),
    partColors: (() => {
      const raw = rec(s.song).partColors;
      if (!raw || typeof raw !== 'object' || Array.isArray(raw)) return fallback?.partColors ?? {};
      const out: Record<string, string> = {};
      for (const [k, v] of Object.entries(rec(raw))) {
        if (typeof v === 'string' && /^#[0-9a-fA-F]{6}$/.test(v)) out[k] = v;
      }
      return out;
    })(),
    usedNotesByProjectTrack: (() => {
      const raw = rec(s.song).usedNotesByProjectTrack;
      if (!raw || typeof raw !== 'object' || Array.isArray(raw)) return fallback?.usedNotesByProjectTrack ?? {};
      const out: Record<number, number[]> = {};
      for (const [k, v] of Object.entries(rec(raw))) {
        if (Array.isArray(v)) out[Number(k)] = v.filter((x): x is number => typeof x === 'number' && Number.isInteger(x));
      }
      return out;
    })(),
    projectFingerprint: typeof s.projectFingerprint === 'string'
      ? s.projectFingerprint
      : (typeof rec(s.song).projectFingerprint === 'string' ? String(rec(s.song).projectFingerprint) : (fallback?.projectFingerprint ?? '')),
    trackView: (() => {
      const base = fallback?.trackView ?? defaultTrackView();
      const v = rec(s.trackView);
      const loop = rec(v.loop);
      if (!s.trackView) return { ...base };
      return {
        track: Math.max(1, Math.round(num(v.track, base.track))),
        startTick: Math.max(0, Math.round(num(v.startTick, base.startTick))),
        endTick: Math.max(1, Math.round(num(v.endTick, base.endTick))),
        loopEnabled: bool(loop.enabled, base.loopEnabled),
        loopStartTick: Math.max(0, Math.round(num(loop.startTick, base.loopStartTick))),
        loopEndTick: Math.max(1, Math.round(num(loop.endTick, base.loopEndTick))),
        fadeInTicks: Math.max(0, Math.round(num(v.fadeInTicks, base.fadeInTicks))),
        fadeOutTicks: Math.max(0, Math.round(num(v.fadeOutTicks, base.fadeOutTicks))),
        fadeTarget: v.fadeTarget === 'filter' || v.fadeTarget === 'both'
          ? (v.fadeTarget as FadeTarget) : base.fadeTarget,
      };
    })(),
    quantize: (() => {
      const base = fallback?.quantize ?? defaultQuantize();
      const q = rec(s.quantize);
      if (!s.quantize) return { ...base };
      return {
        recQuantizeEnabled: bool(q.recQuantizeEnabled, base.recQuantizeEnabled),
        gridTicks: clamp(Math.round(num(q.gridTicks, base.gridTicks)), 1, 384),
        strength: clamp(num(q.strength, base.strength), 0, 1),
        swing: clamp(num(q.swing, base.swing), 0, 0.75),
        humanizeTicks: clamp(Math.round(num(q.humanizeTicks, base.humanizeTicks)), 0, 96),
        humanizeVelocity: clamp(Math.round(num(q.humanizeVelocity, base.humanizeVelocity)), 0, 63),
        humanizeLengthTicks: clamp(Math.round(num(q.humanizeLengthTicks, base.humanizeLengthTicks)), 0, 96),
        humanizeSeed: Math.max(0, Math.round(num(q.humanizeSeed, base.humanizeSeed))),
        spreadMode: q.spreadMode === 'tune' || q.spreadMode === 'slice'
          ? (q.spreadMode as SpreadMode) : base.spreadMode,
        spreadSemitones: clamp(num(q.spreadSemitones, base.spreadSemitones), -24, 24),
      };
    })(),
    routing: {
      direction: str(routing.direction, fallback?.routing.direction ?? 'mpc_to_pc'),
      buffer: Math.round(num(routing.buffer, fallback?.routing.buffer ?? 256)),
      preset: str(routing.preset, fallback?.routing.preset ?? 'default'),
      helperPresent: bool(routing.helperPresent, fallback?.routing.helperPresent ?? false),
    },
    feedback: (() => {
      const fb = fallback?.feedback ?? defaultFeedback();
      const layers = arr(feedback.layers).map(rec).map((l) => ({
        layer: str(l.layer, ''),
        active: bool(l.active, false),
        available: bool(l.available, false),
        detail: str(l.detail, ''),
      })).filter((l) => l.layer !== '');
      return {
        status: str(feedback.status, fb.status),
        routeStoppedByFeedback:
          bool(feedback.routeStoppedByFeedback, fb.routeStoppedByFeedback),
        // cyclePath '' is meaningful (no cycle): keep it exactly.
        cyclePath: typeof feedback.cyclePath === 'string'
          ? feedback.cyclePath : fb.cyclePath,
        graphDataMissing:
          bool(feedback.graphDataMissing, fb.graphDataMissing),
        layers: layers.length ? layers : fb.layers,
      };
    })(),
    chop,
    tuner: normTuner(s.tuner, fallback?.tuner),
    selection: {
      track: Math.max(1, Math.round(num(selection.track, fallback?.selection.track ?? 1))),
      pad: clamp(Math.round(num(selection.pad, fallback?.selection.pad ?? 1)), 1, 16),
    },
    padBank: (() => { const b=rec(s.padBank); const letter=str(b.letter, fallback?.padBank.letter ?? 'unknown');
      return { letter: /^[A-H]$/.test(letter)?letter:'unknown', held: bool(b.held, fallback?.padBank.held ?? false),
        source: str(b.source, fallback?.padBank.source ?? 'unknown: no stock bank-letter LED seen yet; never treated as A'),
        watchdog: str(b.watchdog, fallback?.padBank.watchdog ?? 'connected'),
        disconnected: bool(b.disconnected, fallback?.padBank.disconnected ?? false),
        stale: bool(b.stale, fallback?.padBank.stale ?? false) }; })(),
    midi: (() => {
      const base = fallback?.midi ?? defaultMidi();
      const m = rec(s.midi); const backend = rec(m.backend);
      if (!s.midi) return structuredClone(base);
      return {
        backendAvailable: bool(backend.available, false),
        backendDetail: str(backend.detail, base.backendDetail),
        stockClientFound: bool(backend.stockClientFound, false),
        stockClientName: str(backend.stockClientName, ''),
        ready: bool(m.ready, false),
        note: str(m.note, base.note),
      };
    })(),
    jobs: arr(s.jobs).map((rawJob, i) => {
      const j = rec(rawJob);
      return {
        id: str(j.id, `job-${i + 1}`),
        type: str(j.type, 'job'),
        status: str(j.status, 'unknown'),
        progress: clamp(num(j.progress, 0), 0, 1),
      };
    }),
    loadedProjectPath: str(s.loadedProjectPath, fallback?.loadedProjectPath ?? ''),
    blackbox: (() => {
      const bb = rec(s.blackbox);
      const fb = fallback?.blackbox;
      return {
        buildFingerprint: str(bb.buildFingerprint, fb?.buildFingerprint ?? 'unknown'),
        loadedProjectPath: str(bb.loadedProjectPath, fb?.loadedProjectPath ?? ''),
        audioDropouts: Math.max(0, Math.round(num(bb.audioDropouts, fb?.audioDropouts ?? 0))),
        slowActionsCount: Math.max(0, Math.round(num(bb.slowActionsCount, fb?.slowActionsCount ?? 0))),
        maxActionMs: Math.max(0, num(bb.maxActionMs, fb?.maxActionMs ?? 0)),
        lastSlowAction: str(bb.lastSlowAction, fb?.lastSlowAction ?? ''),
        secretsIncluded: bool(bb.secretsIncluded, false),
        projectAudioIncluded: bool(bb.projectAudioIncluded, false),
      };
    })(),
    wingman0336: s.wingman0336 && typeof s.wingman0336 === 'object' && !Array.isArray(s.wingman0336)
      ? (s.wingman0336 as Record<string, unknown>)
      : structuredClone(fallback?.wingman0336 ?? {}),
    mixerBuses: Array.isArray(s.mixerBuses)
      ? arr(s.mixerBuses).map((v) => {
          const b = rec(v);
          return {
            trackIndex: Math.round(num(b.trackIndex, 0)),
            name: str(b.name, 'Bus'),
            kind: b.kind === 'output' ? 'output' as const : 'submix' as const,
            programType: Math.round(num(b.programType, 8)),
            volume: typeof b.volume === 'number' ? b.volume : undefined,
            pan: typeof b.pan === 'number' ? b.pan : undefined,
            mute: typeof b.mute === 'boolean' ? b.mute : undefined,
            readOnly: true,
          };
        })
      : (fallback?.mixerBuses ?? []),
  };
}

export const NOTE_NAMES = ['C', 'C#', 'D', 'D#', 'E', 'F', 'F#', 'G', 'G#', 'A', 'A#', 'B'];
export function pitchName(midi: number): string {
  return `${NOTE_NAMES[((midi % 12) + 12) % 12]}${Math.floor(midi / 12) - 1}`;
}
