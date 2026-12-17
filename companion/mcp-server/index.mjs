#!/usr/bin/env node
// WingmanQOL MCP server (companion-only; v1 + Phase 2 + Phase 3 tools).
// Minimal MCP JSON-RPC implementation: initialize, ping, tools/list, tools/call
// over stdio (newline-delimited) and HTTP POST /mcp. No external dependencies,
// so it runs anywhere Node 18+ runs, including offline.
// Modes: MOCK=1 (or no UNIT_URL) serves in-memory mock state.
//        UNIT_URL=http://192.168.155.1:7411 proxies the unit API.
// No auth: unit API reachable only via the USB network link.
import { createServer } from 'node:http';
import { createInterface } from 'node:readline';
import { createMock, clone } from './mock-state.mjs';

const UNIT_URL = (process.env.UNIT_URL || '').replace(/\/+$/, '');
const MOCK = process.env.MOCK === '1' || !UNIT_URL;
const mock = createMock();

const obj = (props = {}, required = []) => ({ type: 'object', properties: props, required, additionalProperties: false });
const num = { type: 'number' }, int = { type: 'integer' }, str = { type: 'string' }, bool = { type: 'boolean' };
const confirm = { type: 'boolean', description: 'Must be true to allow this destructive operation.' };

export const TOOLS = [
  ['get_state', 'Full unit state snapshot.', obj()],
  ['get_project', 'Current project name, path and dirty flag.', obj()],
  ['get_tracks', 'All tracks with volume, pan, mute and solo.', obj()],
  ['get_pads', 'All 16 pads with names and volumes.', obj()],
  ['get_sequences', 'Sequence list with bar counts.', obj()],
  ['get_parameters', 'Known parameter values (knob FX, master, selection).', obj()],
  ['screenshot', 'Unit screen image (PNG from the unit; placeholder in mock mode).', obj()],
  ['play', 'Start playback via MIDI Start+Clock to stock (applied:true when MIDI route ready).', obj()],
  ['stop', 'Stop playback. Always allowed.', obj()],
  ['stop_all', 'Stop all playback (device double-press Stop): transport stop + all-sound-off. Always allowed.', obj()],
  ['trigger_pad', 'Trigger a pad (1-16) via MIDI ch1 notes 36-51, optional velocity 0-1.', obj({ pad: int, velocity: num }, ['pad'])],
  ['set_bpm', 'Set tempo, 30-300 BPM.', obj({ bpm: num }, ['bpm'])],
  ['select_sequence', 'Select sequence by id via MIDI Program Change (sequence-1).', obj({ sequence: int }, ['sequence'])],
  ['select_track', 'Select track by id.', obj({ track: int }, ['track'])],
  ['select_pad', 'Select pad by id (1-16).', obj({ pad: int }, ['pad'])],
  ['set_parameter', 'Set a named parameter value.', obj({ name: str, value: {} }, ['name', 'value'])],
  ['set_track_volume', 'Set track volume 0-1.', obj({ track: int, volume: num }, ['track', 'volume'])],
  ['set_pad_volume', 'Set pad volume 0-1.', obj({ pad: int, volume: num }, ['pad', 'volume'])],
  ['set_mute', 'Mute or unmute a track.', obj({ track: int, mute: bool }, ['track', 'mute'])],
  ['set_solo', 'Solo or unsolo a track.', obj({ track: int, solo: bool }, ['track', 'solo'])],
  ['set_knob_fx', 'Set knob FX type and/or amount 0-1.', obj({ type: str, amount: num })],
  ['set_metronome', 'Metronome on/off, volume 0-1, count-in bars 0-2, global whenever-playback and per-source (pads/sequence/song) toggles. Click is monitor-only, kept out of recordings.', obj({ on: bool, volume: num, countInBars: int, global: bool, sources: { type: 'object', properties: { pads: bool, sequence: bool, song: bool }, additionalProperties: false } })],
  ['list_files', 'List files under a path (default /).', obj({ path: str })],
  ['upload_sample', 'Upload a sample (base64). Overwriting an existing file needs confirm:true.', obj({ path: str, contentBase64: str, confirm }, ['path'])],
  ['download_file', 'Download a file as base64.', obj({ path: str }, ['path'])],
  ['load_project', 'Load a project. Destructive: needs confirm:true.', obj({ path: str, confirm }, ['path'])],
  ['save_project', 'Save the current project. Destructive: needs confirm:true.', obj({ path: str, confirm })],
  ['assign_sample_to_pad', 'Assign a sample file to a pad (1-16). Destructive: needs confirm:true.', obj({ pad: int, path: str, confirm }, ['pad', 'path'])],
  ['get_routing', 'Current Audinaut routing direction, buffer, preset, helper presence.', obj()],
  ['set_routing_preset', 'Apply a routing preset by name. Loopback presets are refused.', obj({ preset: str }, ['preset'])],
  ['set_direction', 'Set routing direction: mpc_to_pc or pc_to_mpc. Both-ways/loopback is refused (feedback).', obj({ direction: str }, ['direction'])],
  ['set_buffer', 'Set routing buffer size in samples (64/128/256/512/1024).', obj({ buffer: int }, ['buffer'])],
  ['start_job', 'Start a background job (e.g. stem_separation, warp).', obj({ type: str, params: { type: 'object' } }, ['type'])],
  ['job_status', 'Status and progress of a job.', obj({ id: str }, ['id'])],
  ['cancel_job', 'Cancel a running job.', obj({ id: str }, ['id'])],
  // Phase 2 tools. In unit mode each maps to a same-named service
  // command via POST /api/command and returns the full service
  // envelope, so applied/modelUpdated is never hidden. Until a
  // Phase 2 service is installed on the unit (separate go-ahead),
  // the unit will refuse these as unknown commands; mock mode
  // exercises them against in-memory state only.
  ['rename_track', 'Rename a track (1-16).', obj({ track: int, name: str }, ['track', 'name'])],
  ['set_track_pan', 'Set track pan, -1 (left) to 1 (right).', obj({ track: int, pan: num }, ['track', 'pan'])],
  ['duplicate_track', 'Copy a track (mixer settings and notes) onto another track, replacing it. Destructive: needs confirm:true.', obj({ track: int, targetTrack: int, confirm }, ['track', 'targetTrack'])],
  ['clear_track', 'Clear a track: remove its notes and reset its name. Destructive: needs confirm:true.', obj({ track: int, confirm }, ['track'])],
  ['get_notes', 'List notes, optionally for one track only.', obj({ track: int })],
  ['add_note', 'Add a note to a track. midi 0-127, startBeat >= 0, lengthBeats > 0, velocity 0-1.', obj({ track: int, midi: int, startBeat: num, lengthBeats: num, velocity: num }, ['track', 'midi', 'startBeat', 'lengthBeats'])],
  ['delete_note', 'Delete one note by id. Destructive: needs confirm:true.', obj({ noteId: int, confirm }, ['noteId'])],
  ['clear_notes', 'Delete every note on a track. Destructive: needs confirm:true.', obj({ track: int, confirm }, ['track'])],
  ['get_chops', 'Chop points for a pad (1-16).', obj({ pad: int }, ['pad'])],
  ['chop_sample', 'Chop a pad sample into slices, replacing any existing chop map. Destructive: needs confirm:true.', obj({ pad: int, slices: int, durationSeconds: num, confirm }, ['pad', 'slices'])],
  ['set_chop_point', 'Move one chop slice start (and optionally end), in seconds.', obj({ pad: int, index: int, startSeconds: num, endSeconds: num }, ['pad', 'index', 'startSeconds'])],
  ['get_tuner', 'Tuner reading and reference pitch.', obj()],
  ['set_tuner_reference', 'Set tuner reference pitch in Hz (400-480, default 440).', obj({ referenceHz: num }, ['referenceHz'])],
  ['get_key', 'Current musical key (root, scale, lock).', obj()],
  ['set_key', 'Set musical key root and scale, optional lock.', obj({ root: str, scale: str, lock: bool }, ['root', 'scale'])],
  ['get_sample_trim', 'Sample trim for a pad (1-16): start/end seconds and fades.', obj({ pad: int }, ['pad'])],
  ['set_sample_trim', 'Set sample trim metadata for a pad. Non-destructive until apply_sample_trim.', obj({ pad: int, startSeconds: num, endSeconds: num, fadeInMs: num, fadeOutMs: num }, ['pad', 'startSeconds', 'endSeconds'])],
  ['apply_sample_trim', 'Apply the trim to the pad sample itself. Destructive: needs confirm:true.', obj({ pad: int, confirm }, ['pad'])],
  // Phase 3 + page sync. Same service-command mapping as Phase 2:
  // unit mode POSTs /api/command and returns the full envelope, so
  // applied:false (stock hooks unpinned) is never hidden.
  ['phase3_status', 'Phase 3 items 1-8 honest status: proven/partial/model-only/capture-ready routes and next hardware proof. Nothing sent.', obj()],
  ['phase3_capture', 'Phase 3 capture marker for item 1-8: marker only, exact safe throwaway actions and log evidence needed. No identity guessed.', obj({ item: int }, ['item'])],
  ['phase3_confirm', 'Phase 3 manual-first confirmation for item 1-8: known documented behaviour, unknown Wingman claim, consolidated route, automated checks, manual prompts, pass/fail/unknown criteria, safety. Queued marker only, verdict unknown until evidence.', obj({ item: int }, ['item'])],
  ['phase3_confirm_all', 'Phase 3 manual-first confirmation plans for all groups 1-8 in one consolidated build. Nine queued markers, no documented-stock retest, verdicts unknown until evidence.', obj()],
  ['capture_pad_bank', 'Legacy PAD BANK marker. Identity measured ch1 note 35; use phase3_capture item 8 for synthetic proof.', obj()],
  ['capture_buttons_plan', 'Capture complete 16 Dec 2026: 11 measured Ch1 buttons + MAIN VOLUME CC19; returns measured identities and remaining routes (REC GAIN unknown-CC, SHIFT+button, LED TX, popup/mode/overlay, synthetic proof).', obj()],
  ['remote_tap', 'Synthetic measured panel button press via helper. Keys incl minus55 plus54 chop75 loop74 sixteen_levels40 sample_select36 note_repeat11 tap_tempo53 erase9 sample_record73 seq_record80 (Ch1). SHIFT combos only previously proven set.', obj({ key: str, shift: bool }, ['key'])],
  ['remote_control', 'Synthetic measured absolute control via helper: k1 CC16 k2 CC17 k3 CC18 main_volume CC19 fader CC20, value 0-1 (or raw 0-127 with raw:true); encoder steps -32..32.', obj({ key: str, value: num, raw: bool, steps: int }, ['key'])],
  ['pad_bank_hold', 'Synthetic PAD BANK hold down/up/heartbeat, measured ch1 note 35, lease watchdog. While held trigger_pad bankChoice pads1-8 choose A-H.', obj({ action: str }, ['action'])],
  ['get_pad_bank', 'Device bank letter from stock LED controllers 57-64 A-H, or unknown until seen.', obj()],
  ['preview_automation_erase', 'F23 preview automation erase count in range/param without deleting.', obj({ track: int, param: str, startTick: int, endTick: int }, ['track'])],
  ['get_page', 'Shared page state: companionPage, mpcPage, sync applied flag.', obj()],
  ['set_companion_page', 'Select the companion sidebar page (tracks, step-edit, sample, chop, mixer, browser, tuner-key, metronome, routing, mirror, phase3, settings). Unit screen sync is applied:false until pinned.', obj({ page: str }, ['page'])],
  ['set_mpc_page', 'Record a page change from the unit; the companion follows in the shared model. Input hook unpinned: applied:false.', obj({ page: str }, ['page'])],
  ['get_track_view', 'F04 Track View selection, loop and fades.', obj()],
  ['set_track_selection', 'F04 set Track View selection range in ticks (24/step).', obj({ track: int, startTick: int, endTick: int }, ['startTick', 'endTick'])],
  ['set_selection_loop', 'F04 set selection loop range and enabled flag.', obj({ enabled: bool, startTick: int, endTick: int, useSelection: bool })],
  ['apply_selection_fades', 'F04 apply fade in/out ticks to notes in the selection (volume, filter or both). Destructive: needs confirm:true.', obj({ track: int, startTick: int, endTick: int, fadeInTicks: int, fadeOutTicks: int, fadeTarget: str, confirm, preview: bool })],
  ['set_rec_quantize', 'F05 rec quantize settings: enabled, gridTicks, strength 0-1, swing 0-0.75, humanize ticks/velocity/length, deterministic seed.', obj({ enabled: bool, gridTicks: int, strength: num, swing: num, humanizeTicks: int, humanizeVelocity: int, humanizeLengthTicks: int, seed: int })],
  ['quantize_notes', 'F05 quantize notes on a track towards the grid. Destructive: needs confirm:true.', obj({ track: int, startTick: int, endTick: int, gridTicks: int, strength: num, swing: num, confirm, preview: bool }, ['track'])],
  ['humanize_notes', 'F05 deterministic humanize (seeded timing/velocity/length offsets). Destructive: needs confirm:true.', obj({ track: int, startTick: int, endTick: int, humanizeTicks: int, humanizeVelocity: int, humanizeLengthTicks: int, seed: int, confirm }, ['track'])],
  ['spread_notes', 'F05 spread notes by tick (even redistribution), tune (semitone spread) or slice, keeping order. Destructive: needs confirm:true.', obj({ track: int, startTick: int, endTick: int, spreadMode: str, spreadSemitones: int, confirm }, ['track', 'startTick', 'endTick'])],
  ['create_sequence', 'F17 create a sequence (name, bars, select).', obj({ name: str, bars: int, select: bool })],
  ['rename_sequence', 'F17 rename a sequence.', obj({ sequence: int, name: str }, ['sequence', 'name'])],
  ['duplicate_sequence', 'F17 duplicate a sequence with its bars and mutes.', obj({ sequence: int, name: str }, ['sequence'])],
  ['delete_sequence', 'F17 delete a sequence and its song steps. Destructive: needs confirm:true.', obj({ sequence: int, confirm }, ['sequence'])],
  ['set_song_chain', 'F17 replace the song chain: steps of {sequence, repeats, hold, tempoBpm, mode}.', obj({ steps: { type: 'array', items: { type: 'object', properties: { sequence: int, repeats: int, hold: bool, tempoBpm: int, mode: str }, required: ['sequence'] } } }, ['steps'])],
  ['add_song_step', 'F17 append/insert a sequence in the song chain (repeats, hold, tempoBpm, mode optional).', obj({ sequence: int, repeats: int, index: int, hold: bool, tempoBpm: int, mode: str }, ['sequence'])],
  ['remove_song_step', 'F17 remove a song step by id.', obj({ songStepId: int }, ['songStepId'])],
  ['move_song_step', 'F17 move a song step to a new index.', obj({ songStepId: int, toIndex: int }, ['songStepId', 'toIndex'])],
  ['update_song_step', 'F17 update one song step: repeats, hold, tempoBpm (0 = follow transport), mode (loop/once), sequence.', obj({ songStepId: int, repeats: int, hold: bool, tempoBpm: int, mode: str, sequence: int }, ['songStepId'])],
  ['clear_song', 'F17 clear the song chain. Destructive: needs confirm:true.', obj({ confirm })],
  ['play_song', 'F17 play the song chain; F19 global metronome schedule included when on.', obj()],
  ['get_mutes', 'F18 mutes for the current sequence.', obj()],
  ['set_mutes', 'F18 set track mutes and/or solos (objects track id -> boolean), stored per sequence, recalled on switch; queue timing reported.', obj({ mutes: { type: 'object' }, solo: { type: 'object' } })],
  ['clear_mutes', 'F18 clear all track mutes on the current sequence.', obj()],
  ['get_metronome_schedule', 'F19 click schedule model: count-in first, kick odd beats, snare even, monitor-only out of recordings.', obj({ bars: int, countInBars: int, bpm: num, trigger: str })],
  ['get_automation', 'F23 automation points on a track, optionally one parameter.', obj({ track: int, param: str }, ['track'])],
  ['add_automation_point', 'F23 add an automation point (tick, value 0-1; name/type/owner optional, type/owner default unknown fail-closed).', obj({ track: int, param: str, tick: int, value: num, name: str, type: str, owner: str }, ['track', 'param', 'tick', 'value'])],
  ['erase_automation', 'F23 erase automation points in a tick range (collision-safe: track + parameter only). Destructive: needs confirm:true.', obj({ track: int, param: str, startTick: int, endTick: int, confirm }, ['track'])],
  ['clear_automation', 'F23 clear automation on a track (optionally one parameter). Destructive: needs confirm:true.', obj({ track: int, param: str, confirm }, ['track'])],
  ['undo_phase3', '0.3.26 one-level snapshot undo for last transform/range erase in shared model. Unit route unproven, applied:false.', obj()],
  ['set_committed_popup', '0.3.31 claimed-popup model state (time-correct/project-save/sample-save); unclaimed fail-closed unknown. Helper route opt-in default off, hardware unproven, applied:false.', obj({ popup: str }, ['popup'])],
  ['get_committed_popup', '0.3.31 helper popup-read opt-in state (default off until hardware proof): claimed popups only, stale/unclaimed unknown, fail-closed, applied:false until hardware proof.', obj()],
  ['clear_selection_loop', '0.3.26 clear selection loop; loop also clears on sequence switch. Model only, applied:false.', obj()],
  ['get_midi_status', 'MIDI stock-control status: ALSA route detection to stock input port, required stock settings checklist (MIDI Port USB, Pad MIDI In On, Sync In MIDI Clock, Receive Program Change Sequence), ready flag.', obj()],
  ['set_midi_settings', 'Record user-confirmed stock MIDI settings checklist booleans. Settings themselves are set on the unit and work standalone.', obj({ midiPortUsb: bool, padMidiIn: bool, midiSyncIn: bool, receiveProgramChange: bool })],
  ['set_note_probability', 'F04 set note probability 0-1 on the selection or one note (0 mutes the note). Destructive: needs confirm:true. preview:true reports the would-be change.', obj({ track: int, probability: num, startTick: int, endTick: int, noteId: int, confirm, preview: bool }, ['track', 'probability'])],
  ['update_song_step', 'F17 update one song step: repeats, hold, tempoBpm (0 = follow transport), mode (loop/once), sequence; sets selected step.', obj({ songStepId: int, repeats: int, hold: bool, tempoBpm: int, mode: str, sequence: int }, ['songStepId'])],
].map(([name, description, inputSchema]) => ({ name, description, inputSchema }));

export const PHASE3_TOOLS = new Set([
  'phase3_status', 'phase3_capture', 'phase3_confirm', 'phase3_confirm_all', 'capture_pad_bank', 'capture_buttons_plan', 'remote_tap', 'remote_control', 'pad_bank_hold', 'get_pad_bank', 'preview_automation_erase',
  'get_page', 'set_companion_page', 'set_mpc_page',
  'get_track_view', 'set_track_selection', 'set_selection_loop',
  'apply_selection_fades', 'set_rec_quantize', 'quantize_notes',
  'humanize_notes', 'spread_notes', 'create_sequence', 'rename_sequence',
  'duplicate_sequence', 'delete_sequence', 'set_song_chain',
  'add_song_step', 'remove_song_step', 'move_song_step', 'clear_song',
  'play_song', 'get_mutes', 'set_mutes', 'clear_mutes',
  'get_metronome_schedule', 'get_automation', 'add_automation_point',
  'erase_automation', 'clear_automation', 'undo_phase3', 'set_committed_popup', 'get_committed_popup', 'clear_selection_loop',
  'get_midi_status', 'set_midi_settings', 'set_note_probability',
  'update_song_step',
  // Envelope-preserving unit mapping for MIDI-applied commands:
  'play', 'stop', 'stop_all', 'trigger_pad', 'select_sequence', 'set_bpm',
]);
export const PHASE2_TOOLS = new Set([
  'rename_track', 'set_track_pan', 'duplicate_track', 'clear_track',
  'get_notes', 'add_note', 'delete_note', 'clear_notes',
  'get_chops', 'chop_sample', 'set_chop_point',
  'get_tuner', 'set_tuner_reference', 'get_key', 'set_key',
  'get_sample_trim', 'set_sample_trim', 'apply_sample_trim',
]);
// Destructive tools refused without confirm:true, in both modes,
// before any unit traffic. upload_sample is conditional (overwrite
// only) and is gated separately where the file list is known.
const DESTRUCTIVE = {
  load_project: 'load_project (replaces the current project)',
  save_project: 'save_project (overwrites the saved project)',
  assign_sample_to_pad: 'assign_sample_to_pad (replaces the pad sample)',
  duplicate_track: 'duplicate_track (replaces the target track)',
  clear_track: 'clear_track (removes the track notes and name)',
  delete_note: 'delete_note (removes the note)',
  clear_notes: 'clear_notes (removes every note on the track)',
  chop_sample: 'chop_sample (replaces the existing chop map)',
  apply_sample_trim: 'apply_sample_trim (trims the sample itself)',
  apply_selection_fades: 'apply_selection_fades (rewrites note fades)',
  quantize_notes: 'quantize_notes (moves notes)',
  humanize_notes: 'humanize_notes (moves notes)',
  spread_notes: 'spread_notes (moves notes)',
  delete_sequence: 'delete_sequence (removes the sequence and its song steps)',
  clear_song: 'clear_song (removes the song chain)',
  erase_automation: 'erase_automation (removes automation points)',
  clear_automation: 'clear_automation (removes automation points)',
  set_note_probability: 'set_note_probability (rewrites note probabilities)',
};

class ToolError extends Error {}
const fail = (msg) => { throw new ToolError(msg); };
const clamp01 = (v, label) => { if (typeof v !== 'number' || Number.isNaN(v)) fail(`${label} must be a number`); return Math.max(0, Math.min(1, v)); };
const needPad = (id) => { const p = mock.state.pads.find((x) => x.id === id); if (!p) fail(`pad must be 1-16, got ${id}`); return p; };
const needTrack = (id) => { const t = mock.state.tracks.find((x) => x.id === id); if (!t) fail(`unknown track ${id}`); return t; };
const needConfirm = (args, what) => { if (args.confirm !== true) fail(`Refused: ${what} is destructive and needs confirm:true in the tool call.`); };
const needFinite = (v, label) => { if (typeof v !== 'number' || !Number.isFinite(v)) fail(`${label} must be a finite number`); return v; };
const needIntRange = (v, label, lo, hi) => { if (!Number.isInteger(v) || v < lo || v > hi) fail(`${label} must be an integer ${lo}-${hi}, got ${v}`); return v; };
const needName = (v, label) => { const s = typeof v === 'string' ? v.trim() : ''; if (!s || s.length > 64) fail(`${label} must be a non-empty string of at most 64 characters`); return s; };
const KEY_ROOTS = ['C', 'C#', 'Db', 'D', 'D#', 'Eb', 'E', 'F', 'F#', 'Gb', 'G', 'G#', 'Ab', 'A', 'A#', 'Bb', 'B'];
const KEY_SCALES = ['major', 'minor', 'harmonic_minor', 'melodic_minor', 'dorian', 'phrygian', 'lydian', 'mixolydian', 'locrian', 'major_pentatonic', 'minor_pentatonic', 'blues', 'chromatic'];
// Phase 2 mock state lives here, not in mock-state.mjs, so the mock
// fixture stays the Phase 1 shape and Phase 2 stays self-contained.
function phase2() {
  if (!mock.phase2) {
    mock.phase2 = {
      notes: [
        { id: 1, track: 1, midi: 36, startBeat: 0, lengthBeats: 0.5, velocity: 1 },
        { id: 2, track: 1, midi: 36, startBeat: 2, lengthBeats: 0.5, velocity: 0.9 },
        { id: 3, track: 2, midi: 38, startBeat: 1, lengthBeats: 0.25, velocity: 0.95 },
      ],
      nextNoteId: 4,
      chops: {}, // pad id -> [{index, startSeconds, endSeconds}]
      tuner: { referenceHz: 440, detected: { note: 'A4', midi: 69, frequencyHz: 440, cents: 0 }, source: 'mock' },
      key: { root: 'C', scale: 'minor', lock: false },
      trims: {}, // pad id -> {startSeconds, endSeconds, fadeInMs, fadeOutMs, applied}
    };
  }
  return mock.phase2;
}
const trimFor = (p2, pad) => p2.trims[pad] || { startSeconds: 0, endSeconds: null, fadeInMs: 0, fadeOutMs: 0, applied: false };
const PAGES = ['tracks','step-edit','sample','chop','mixer','browser','tuner-key','metronome','routing','mirror','phase3','settings'];
const needPage = (page) => { if (!PAGES.includes(page)) fail(`page must be one of ${PAGES.join(', ')}, got ${page}`); return page; };
// F19 schedule model: count-in first, kick odd beats, snare even.
function metronomeSchedule(bpm, bars, countInBars) {
  const events = [];
  for (let b = 0; b < countInBars + bars; b++) {
    for (let beat = 1; beat <= 4; beat++) {
      const beatIndex = b * 4 + (beat - 1);
      events.push({
        bar: b - countInBars, beat, tick: beatIndex * 96,
        timeSec: beatIndex * 60 / bpm,
        sound: beat % 2 === 1 ? 'kick' : 'snare',
        countIn: b < countInBars,
      });
    }
  }
  return events;
}
// Deterministic humanize hash (seed + note id + salt) -> [0,1).
function humanizeUnit(seed, noteId, salt) {
  let h = (seed ^ (noteId + 1) * 2654435761 ^ salt * 1597334677) >>> 0;
  h ^= h << 13; h ^= h >>> 17; h ^= h << 5;
  return ((h >>> 0) % 100000) / 100000;
}
function phase3() {
  if (!mock.phase3) {
    mock.phase3 = {
      automation: {}, // track id -> [{id,param,tick,value}]
      nextAutomationId: 1,
      nextSequenceId: 5,
      nextSongStepId: 3,
    };
  }
  return mock.phase3;
}
const syncSequence = () => {
  const seq = mock.sequences.find((q) => q.id === mock.state.transport.sequence);
  if (seq) {
    seq.bars = mock.state.transport.bars ?? seq.bars;
    seq.mutes = Object.fromEntries(mock.state.tracks.map((t) => [t.id, t.mute]));
    seq.solos = Object.fromEntries(mock.state.tracks.map((t) => [t.id, t.solo]));
  }
};
function guardDirection(direction) {
  const d = String(direction).toLowerCase();
  if (['both', 'loopback', 'bidirectional', 'mpc_to_pc_and_back'].includes(d) || d.includes('loopback'))
    fail('Refused: routing both ways at once feeds the output straight back into the input and can howl (feedback loop). Pick one direction: mpc_to_pc or pc_to_mpc.');
  if (!['mpc_to_pc', 'pc_to_mpc'].includes(d)) fail(`direction must be mpc_to_pc or pc_to_mpc, got ${direction}`);
  return d;
}
// Light rate limit on spammy tools; stop is always allowed.
const hits = [];
function rateLimit(name) {
  if (!['trigger_pad', 'set_parameter'].includes(name)) return;
  const now = Date.now();
  while (hits.length && now - hits[0] > 10000) hits.shift();
  if (hits.length >= 120) fail('Rate limited: too many pad/parameter calls in 10s. Slow down; stop is always allowed.');
  hits.push(now);
}

async function unit(path, opts = {}) {
  const r = await fetch(`${UNIT_URL}${path}`, { ...opts, headers: { 'Content-Type': 'application/json', ...(opts.headers || {}) } });
  if (!r.ok) fail(`Unit request ${path} failed (${r.status})`);
  return r;
}
async function unitCommand(cmd) {
  const r = await unit('/api/command', { method: 'POST', body: JSON.stringify(cmd) });
  const body = await r.json().catch(() => ({}));
  if (body && body.state) return body.state;
  const s = await unit('/api/state'); return s.json();
}
// Phase 2 unit mapping: POST /api/command {"command": <tool name>, ...}
// and return the whole envelope ({ok, command, applied, modelUpdated,
// reason, state}) so a model-only change is never shown as applied.
// A service without Phase 2 commands answers ok:false / HTTP 400
// (unknown command); that error is surfaced, never faked as success.
async function unitPhase2Command(name, args) {
  const r = await fetch(`${UNIT_URL}/api/command`, {
    method: 'POST',
    headers: { 'Content-Type': 'application/json' },
    body: JSON.stringify({ command: name, ...args }),
  });
  const body = await r.json().catch(() => ({}));
  if (!r.ok || body.ok === false)
    fail(`Unit refused ${name} (${r.status})${body.error ? `: ${body.error}` : ''}. A Phase 2/3 service on the unit is required for this tool.`);
  return body;
}

async function callTool(name, args = {}) {
  rateLimit(name);
  // Guards run before any unit traffic, in both modes.
  if (DESTRUCTIVE[name]) needConfirm(args, DESTRUCTIVE[name]);
  if (name === 'set_direction') args = { ...args, direction: guardDirection(args.direction) };
  if (name === 'set_routing_preset' && /loopback|both/i.test(String(args.preset)))
    fail('Refused: that preset routes both ways at once and can feed back. Pick a one-direction preset.');
  if (name === 'upload_sample' && MOCK && mock.files.has(args.path)) needConfirm(args, `upload_sample overwriting ${args.path}`);

  if (!MOCK) return callUnitTool(name, args);
  const s = mock.state;
  switch (name) {
    case 'get_state': return clone(s);
    case 'get_project': return clone(mock.project);
    case 'get_tracks': return clone(s.tracks);
    case 'get_pads': return clone(s.pads);
    case 'get_sequences': return { sequences: clone(mock.sequences), song: clone(s.song), current: s.transport.sequence };
    case 'get_parameters': return { ...clone(mock.parameters), selection: clone(mock.selection) };
    case 'screenshot': return { format: 'svg-placeholder', note: 'Mock mode placeholder. A connected unit returns a PNG frame.', state: clone(s.transport) };
    case 'play': {
      s.transport.playing = true;
      const out = { state: clone(s) };
      if (s.metronome.on && s.metronome.global && s.metronome.sources.sequence) {
        out.metronomeTrigger = 'sequence';
        out.metronomeSchedule = metronomeSchedule(s.transport.bpm, s.transport.bars ?? 4, s.metronome.countInBars);
        out.metronomeNote = 'Click is monitor-only and stays out of recordings.';
      }
      return out;
    }
    case 'stop': case 'stop_all': s.transport.playing = false; return clone(s);
    case 'trigger_pad': { const p = needPad(args.pad); mock.lastTriggeredPad = { pad: p.id, velocity: clamp01(args.velocity ?? 1, 'velocity'), at: new Date().toISOString() }; mock.selection.pad = p.id; return { triggered: mock.lastTriggeredPad, state: clone(s) }; }
    case 'set_bpm': if (!(args.bpm >= 30 && args.bpm <= 300)) fail('bpm must be 30-300'); s.transport.bpm = args.bpm; return clone(s);
    case 'select_sequence': {
      const target = mock.sequences.find((q) => q.id === args.sequence);
      if (!target) fail(`unknown sequence ${args.sequence}`);
      syncSequence();
      s.transport.sequence = args.sequence;
      s.transport.bars = target.bars;
      for (const t of s.tracks) t.mute = target.mutes?.[t.id] ?? false;
      for (const t of s.tracks) t.solo = target.solos?.[t.id] ?? false;
      return clone(s);
    }
    case 'select_track': needTrack(args.track); mock.selection.track = args.track; return { selection: clone(mock.selection), state: clone(s) };
    case 'select_pad': needPad(args.pad); mock.selection.pad = args.pad; return { selection: clone(mock.selection), state: clone(s) };
    case 'set_parameter': mock.parameters[args.name] = args.value; return { parameters: clone(mock.parameters), state: clone(s) };
    case 'set_track_volume': needTrack(args.track).volume = clamp01(args.volume, 'volume'); return clone(s);
    case 'set_pad_volume': needPad(args.pad).volume = clamp01(args.volume, 'volume'); return clone(s);
    case 'set_mute': needTrack(args.track).mute = Boolean(args.mute); syncSequence(); return clone(s);
    case 'set_solo': needTrack(args.track).solo = Boolean(args.solo); return clone(s);
    case 'set_knob_fx': if (args.type !== undefined) mock.parameters['knob_fx.type'] = args.type; if (args.amount !== undefined) mock.parameters['knob_fx.amount'] = clamp01(args.amount, 'amount'); return { parameters: clone(mock.parameters), state: clone(s) };
    case 'set_metronome': {
      if (args.on !== undefined) s.metronome.on = Boolean(args.on);
      if (args.volume !== undefined) s.metronome.volume = clamp01(args.volume, 'volume');
      if (args.countInBars !== undefined) { if (![0,1,2].includes(args.countInBars)) fail('countInBars must be 0, 1 or 2'); s.metronome.countInBars = args.countInBars; }
      if (args.global !== undefined) s.metronome.global = Boolean(args.global);
      if (args.sources !== undefined) {
        if (!args.sources || typeof args.sources !== 'object') fail('sources must be an object');
        for (const k of ['pads','sequence','song']) if (args.sources[k] !== undefined) s.metronome.sources[k] = Boolean(args.sources[k]);
      }
      return clone(s);
    }
    case 'list_files': { const base = args.path || '/'; return { path: base, files: [...mock.files.keys()].filter((p) => p.startsWith(base)).map((p) => ({ path: p, size: mock.files.get(p).length })) }; }
    case 'upload_sample': { const buf = args.contentBase64 ? Buffer.from(args.contentBase64, 'base64') : Buffer.alloc(0); mock.files.set(args.path, buf); return { uploaded: args.path, size: buf.length }; }
    case 'download_file': { const buf = mock.files.get(args.path); if (!buf) fail(`no such file ${args.path}`); return { path: args.path, size: buf.length, contentBase64: buf.toString('base64') }; }
    case 'load_project': mock.project = { name: String(args.path).split('/').pop().replace(/\.wmqol$/, ''), path: args.path, dirty: false }; return { project: clone(mock.project), state: clone(s) };
    case 'save_project': if (args.path) mock.project.path = args.path; mock.project.dirty = false; mock.files.set(mock.project.path, Buffer.from('mock project')); return { project: clone(mock.project), state: clone(s) };
    case 'assign_sample_to_pad': { const p = needPad(args.pad); p.name = String(args.path).split('/').pop().replace(/\.[^.]+$/, ''); return { pad: clone(p), state: clone(s) }; }
    case 'get_routing': return clone(s.routing);
    case 'set_routing_preset': s.routing.preset = args.preset; return clone(s.routing);
    case 'set_direction': s.routing.direction = args.direction; return clone(s.routing);
    case 'set_buffer': if (![64,128,256,512,1024].includes(args.buffer)) fail('buffer must be one of 64,128,256,512,1024'); s.routing.buffer = args.buffer; return clone(s.routing);
    case 'start_job': { const job = { id: `job-${Date.now().toString(36)}`, type: args.type, status: 'running', progress: 0, startedAt: Date.now() }; s.jobs.push(job); return clone(job); }
    case 'job_status': { const j = s.jobs.find((x) => x.id === args.id); if (!j) fail(`unknown job ${args.id}`); if (j.status === 'running') { j.progress = Math.min(100, Math.floor((Date.now() - j.startedAt) / 50)); if (j.progress >= 100) j.status = 'done'; } return clone(j); }
    case 'cancel_job': { const j = s.jobs.find((x) => x.id === args.id); if (!j) fail(`unknown job ${args.id}`); if (j.status === 'running') j.status = 'cancelled'; return clone(j); }
    // --- Phase 2 (mock state only; unit mode maps to service commands) ---
    case 'rename_track': { const t = needTrack(args.track); t.name = needName(args.name, 'name'); return { mock: true, track: clone(t), state: clone(s) }; }
    case 'set_track_pan': { const t = needTrack(args.track); const pan = needFinite(args.pan, 'pan'); if (pan < -1 || pan > 1) fail('pan must be -1 to 1'); t.pan = pan; return { mock: true, track: clone(t), state: clone(s) }; }
    case 'duplicate_track': {
      const src = needTrack(args.track); const dst = needTrack(args.targetTrack);
      if (src.id === dst.id) fail('targetTrack must differ from track');
      const p2 = phase2();
      Object.assign(dst, { name: `${src.name} copy`, volume: src.volume, pan: src.pan, mute: src.mute, solo: src.solo });
      p2.notes = p2.notes.filter((n) => n.track !== dst.id);
      for (const n of p2.notes.filter((n) => n.track === src.id)) p2.notes.push({ ...n, id: p2.nextNoteId++, track: dst.id });
      return { mock: true, track: clone(dst), notes: clone(p2.notes.filter((n) => n.track === dst.id)), state: clone(s) };
    }
    case 'clear_track': {
      const t = needTrack(args.track); const p2 = phase2();
      const removed = p2.notes.filter((n) => n.track === t.id).length;
      p2.notes = p2.notes.filter((n) => n.track !== t.id);
      t.name = `Track ${t.id}`;
      return { mock: true, track: clone(t), notesRemoved: removed, state: clone(s) };
    }
    case 'get_notes': {
      const p2 = phase2();
      if (args.track !== undefined) needTrack(args.track);
      const notes = p2.notes.filter((n) => args.track === undefined || n.track === args.track);
      return { mock: true, notes: clone(notes) };
    }
    case 'add_note': {
      needTrack(args.track); const p2 = phase2();
      const note = {
        id: p2.nextNoteId++,
        track: args.track,
        midi: needIntRange(args.midi, 'midi', 0, 127),
        startBeat: needFinite(args.startBeat, 'startBeat'),
        lengthBeats: needFinite(args.lengthBeats, 'lengthBeats'),
        velocity: clamp01(args.velocity ?? 1, 'velocity'),
      };
      if (note.startBeat < 0) fail('startBeat must be >= 0');
      if (note.lengthBeats <= 0) fail('lengthBeats must be > 0');
      p2.notes.push(note);
      return { mock: true, note: clone(note) };
    }
    case 'delete_note': {
      const p2 = phase2(); const i = p2.notes.findIndex((n) => n.id === args.noteId);
      if (i < 0) fail(`unknown note ${args.noteId}`);
      const [note] = p2.notes.splice(i, 1);
      return { mock: true, deleted: clone(note) };
    }
    case 'clear_notes': {
      needTrack(args.track); const p2 = phase2();
      const removed = p2.notes.filter((n) => n.track === args.track).length;
      p2.notes = p2.notes.filter((n) => n.track !== args.track);
      return { mock: true, track: args.track, notesRemoved: removed };
    }
    case 'get_chops': { needPad(args.pad); return { mock: true, pad: args.pad, chops: clone(phase2().chops[args.pad] || []) }; }
    case 'chop_sample': {
      needPad(args.pad); const p2 = phase2();
      const slices = needIntRange(args.slices, 'slices', 2, 64);
      const duration = args.durationSeconds === undefined ? 4 : needFinite(args.durationSeconds, 'durationSeconds');
      if (duration <= 0) fail('durationSeconds must be > 0');
      p2.chops[args.pad] = Array.from({ length: slices }, (_, i) => ({
        index: i + 1,
        startSeconds: (duration * i) / slices,
        endSeconds: (duration * (i + 1)) / slices,
      }));
      return { mock: true, pad: args.pad, chops: clone(p2.chops[args.pad]) };
    }
    case 'set_chop_point': {
      needPad(args.pad); const p2 = phase2();
      const chop = (p2.chops[args.pad] || []).find((c) => c.index === args.index);
      if (!chop) fail(`no chop ${args.index} on pad ${args.pad}; run chop_sample first`);
      const start = needFinite(args.startSeconds, 'startSeconds');
      const end = args.endSeconds === undefined ? chop.endSeconds : needFinite(args.endSeconds, 'endSeconds');
      if (start < 0 || end <= start) fail('chop needs 0 <= startSeconds < endSeconds');
      chop.startSeconds = start; chop.endSeconds = end;
      return { mock: true, pad: args.pad, chop: clone(chop), chops: clone(p2.chops[args.pad]) };
    }
    case 'get_tuner': return { mock: true, tuner: clone(phase2().tuner) };
    case 'set_tuner_reference': {
      const hz = needFinite(args.referenceHz, 'referenceHz');
      if (hz < 400 || hz > 480) fail('referenceHz must be 400-480');
      phase2().tuner.referenceHz = hz;
      return { mock: true, tuner: clone(phase2().tuner) };
    }
    case 'get_key': return { mock: true, key: clone(phase2().key) };
    case 'set_key': {
      if (!KEY_ROOTS.includes(args.root)) fail(`root must be one of ${KEY_ROOTS.join(', ')}`);
      if (!KEY_SCALES.includes(args.scale)) fail(`scale must be one of ${KEY_SCALES.join(', ')}`);
      phase2().key = { root: args.root, scale: args.scale, lock: args.lock === undefined ? phase2().key.lock : Boolean(args.lock) };
      return { mock: true, key: clone(phase2().key) };
    }
    case 'get_sample_trim': { needPad(args.pad); return { mock: true, pad: args.pad, trim: clone(trimFor(phase2(), args.pad)) }; }
    case 'set_sample_trim': {
      needPad(args.pad); const p2 = phase2();
      const start = needFinite(args.startSeconds, 'startSeconds');
      const end = needFinite(args.endSeconds, 'endSeconds');
      if (start < 0 || end <= start) fail('trim needs 0 <= startSeconds < endSeconds');
      const fadeInMs = args.fadeInMs === undefined ? 0 : needFinite(args.fadeInMs, 'fadeInMs');
      const fadeOutMs = args.fadeOutMs === undefined ? 0 : needFinite(args.fadeOutMs, 'fadeOutMs');
      if (fadeInMs < 0 || fadeInMs > 10000 || fadeOutMs < 0 || fadeOutMs > 10000) fail('fades must be 0-10000 ms');
      p2.trims[args.pad] = { startSeconds: start, endSeconds: end, fadeInMs, fadeOutMs, applied: false };
      return { mock: true, pad: args.pad, trim: clone(p2.trims[args.pad]) };
    }
    case 'apply_sample_trim': {
      needPad(args.pad); const p2 = phase2();
      if (!p2.trims[args.pad]) fail(`no trim set for pad ${args.pad}; run set_sample_trim first`);
      p2.trims[args.pad].applied = true;
      return { mock: true, pad: args.pad, trim: clone(p2.trims[args.pad]), note: 'Mock only: no sample file was changed.' };
    }

    // --- Phase 3 + page sync (mock; unit mode maps to service) ---
    case 'phase3_status': return { mock: true, applied: false, items: [
      { item: 1, title: 'Track View selection/loop/fades', status: 'model-only' },
      { item: 2, title: 'Rec Quantize/Humanize/Spread', status: 'model-only' },
      { item: 3, title: 'Sequences and Song', status: 'partial-route' },
      { item: 4, title: 'Mutes per sequence', status: 'model-only' },
      { item: 5, title: 'Metronome and count-in', status: 'model-only' },
      { item: 6, title: 'Erasing automation', status: 'model-only' },
      { item: 7, title: 'Page following', status: 'partial-route' },
      { item: 8, title: 'PAD BANK plus pad bank choice', status: 'partial-route' }] };
    case 'phase3_capture': return {mock:true,applied:false,item:args.item,marker:`phase3_item${args.item}`,instruction:'Follow Phase 3 page throwaway actions for this item; report screen/lights exactly.'};
    case 'phase3_confirm': return {mock:true,applied:false,item:args.item,verdict:'unknown',marker:`phase3_confirm_item${args.item}`,automatedChecks:'synthetic measured presses, Mirror, LED/surface log, API, project compare, audio where available',manualPrompts:'screen names, lights, ear timing, conditional setup, first throwaway proof',passCriteria:'evidence matches claimed behaviour',failCriteria:'evidence contradicts claimed behaviour',unknownCriteria:'evidence missing'};
    case 'phase3_confirm_all': return {mock:true,applied:false,verdict:'unknown',manualFirst:true,markersQueued:9,items:[1,2,3,4,5,6,7,8].map((item)=>({item,verdict:'unknown',appliedRoute:false,manualFirst:true,doNotRetestDocumented:true}))};
    case 'capture_pad_bank': return { mock: true, applied: false, identityMeasured: true, identity:'channel 1 note 35', instruction: 'Use phase3_capture item 8.' };
    case 'capture_buttons_plan': return {
      mock: true, applied: false, appliedRoute: false, complete: true,
      marker: 'buttons_plan_start', markerSent: false,
      unmeasuredNotes: [], measuredNotes: [9,11,36,40,53,54,55,73,74,75,80],
      measuredButtons: [['minus',55],['plus',54],['chop',75],['loop',74],['sixteen_levels',40],['sample_select',36],['note_repeat',11],['tap_tempo',53],['erase',9],['sample_record',73],['seq_record',80]].map(([key,note])=>({key,channel:1,note})),
      mainVolumeCc: 19,
      observedSurfaceNotes: [], observedLogNotes: [], observedNotes: [],
      missingNotes: [], cc19Observed: true, correlatedTxLeds: {},
      remainingCaptureRoutes: ['REC GAIN turn (unknown-CC capture)','SHIFT+button page functions','LED TX mapping for new buttons','popup/mode/overlay hardware proof','synthetic proof of new buttons after install'],
      protocol: [
        { step: 1, label: 'REC GAIN unknown-CC capture', safety: 'capture', instruction: 'Turn REC GAIN slowly; unknownCc snapshot records last CC/value/count if it sends CC.' },
        { step: 2, label: 'SHIFT+button functions', safety: 'capture', instruction: 'Capture SHIFT combinations one at a time; page functions unproven.' },
        { step: 3, label: 'LED TX mapping', safety: 'capture', instruction: 'Correlate TX LED CCs for newly measured buttons.' },
        { step: 4, label: 'Popup/mode/overlay proof', safety: 'capture', instruction: 'Popup-read on: open Time Correct, compare Mirror/API/screen-state.' },
      ],
      safety: 'Capture complete 16 Dec 2026; remaining routes only.',
    };
    case 'remote_tap': {
      const notes = {b1:12,b2:13,b3:14,shift:49,pad_fx:1,knob_fx:0,sample:6,seq:7,mute:43,stop:81,play:82,encoder_push:111,pad_bank:35,minus:55,plus:54,chop:75,loop:74,sixteen_levels:40,sample_select:36,note_repeat:11,tap_tempo:53,erase:9,sample_record:73,seq_record:80};
      // One-tap SHIFT combo route: "shift+<key>". Only the measured
      // shift-safe keys pass; note_repeat/erase/sample_record/
      // seq_record and pads stay refused (fail-closed).
      let key = String(args.key);
      let shifted = false;
      if (key.startsWith('shift+')) {
        shifted = true;
        key = key.slice('shift+'.length);
        const shiftSafe = new Set(['b1','b2','b3','pad_fx','knob_fx','sample','seq','mute','stop','encoder_push','minus','plus','chop','loop','sixteen_levels','sample_select','tap_tempo']);
        if (!shiftSafe.has(key)) fail(`Refused: shift+${key} is not a shift-safe combo; it stays refused.`);
      }
      if (!(key in notes)) fail(`unknown surface button ${key}`);
      return { mock:true, applied:false, key, shifted, channel:1, note:notes[key], trigger:`button ${key}${shifted ? ' (shift combo)' : ''}` };
    }
    case 'remote_control': {
      const ccs = {k1:16,k2:17,k3:18,main_volume:19,fader:20};
      if (args.key === 'encoder') return { mock:true, applied:false, key:'encoder', cc:100, steps:args.steps };
      if (!(args.key in ccs)) fail(`unknown surface control ${args.key}`);
      return { mock:true, applied:false, key:args.key, cc:ccs[args.key], value:args.value };
    }
    case 'pad_bank_hold': return {mock:true,applied:false,action:args.action,confirmed:false,note:'Mock only; no unit PAD BANK sent.'};
    case 'get_pad_bank': return {mock:true,letter:'A',held:false,source:'mock',watchdog:'connected',disconnected:false};
    case 'preview_automation_erase': {
      const pts = (phase3().automation[args.track] || []).filter((a) =>
        a.tick >= (args.startTick ?? 0) && a.tick < (args.endTick ?? 1e9) &&
        (!args.param || a.param === args.param));
      return { mock: true, applied: false, preview: true, pointsWouldErase: pts.length };
    }
    case 'get_page': return { mock: true, companionPage: s.companionPage, mpcPage: s.mpcPage, syncApplied: false, pages: PAGES };
    case 'set_companion_page': {
      s.companionPage = needPage(args.page); s.page.companionPage = s.companionPage;
      return { mock: true, applied: false, companionPage: s.companionPage, mpcPage: s.mpcPage,
        reason: 'Page model only: MPC screen dispatch hook unpinned; not applied to unit.' };
    }
    case 'set_mpc_page': {
      s.mpcPage = needPage(args.page); s.companionPage = s.mpcPage;
      s.page.mpcPage = s.mpcPage; s.page.companionPage = s.companionPage;
      return { mock: true, applied: false, companionPage: s.companionPage, mpcPage: s.mpcPage,
        reason: 'Page model only: unit input hook unpinned; companion follows the shared model.' };
    }
    case 'get_track_view': return { mock: true, trackView: clone(s.trackView) };
    case 'set_track_selection': {
      if (args.track !== undefined) { needTrack(args.track); s.trackView.track = args.track; }
      const start = needIntRange(args.startTick, 'startTick', 0, 100000);
      const end = needIntRange(args.endTick, 'endTick', 1, 100000);
      if (end <= start) fail('selection needs startTick < endTick');
      s.trackView.startTick = start; s.trackView.endTick = end;
      return { mock: true, applied: false, trackView: clone(s.trackView) };
    }
    case 'set_selection_loop': {
      if (args.useSelection) { s.trackView.loop.startTick = s.trackView.startTick; s.trackView.loop.endTick = s.trackView.endTick; }
      if (args.startTick !== undefined) s.trackView.loop.startTick = needIntRange(args.startTick, 'startTick', 0, 100000);
      if (args.endTick !== undefined) s.trackView.loop.endTick = needIntRange(args.endTick, 'endTick', 1, 100000);
      if (s.trackView.loop.endTick <= s.trackView.loop.startTick) fail('loop needs startTick < endTick');
      if (args.enabled !== undefined) s.trackView.loop.enabled = Boolean(args.enabled);
      return { mock: true, applied: false, trackView: clone(s.trackView) };
    }
    case 'apply_selection_fades': {
      const track = args.track ?? s.trackView.track; needTrack(track);
      const start = args.startTick ?? s.trackView.startTick;
      const end = args.endTick ?? s.trackView.endTick;
      const fadeIn = args.fadeInTicks ?? s.trackView.fadeInTicks;
      const fadeOut = args.fadeOutTicks ?? s.trackView.fadeOutTicks;
      if (!(fadeIn >= 0) || !(fadeOut >= 0)) fail('fades must be >= 0 ticks');
      const fadeTarget = args.fadeTarget ?? s.trackView.fadeTarget ?? 'volume';
      if (!['volume', 'filter', 'both'].includes(fadeTarget)) fail('fadeTarget must be volume, filter or both');
      s.trackView.fadeInTicks = fadeIn; s.trackView.fadeOutTicks = fadeOut;
      s.trackView.fadeTarget = fadeTarget;
      let changed = 0;
      for (const n of phase2().notes) {
        const tick = n.startBeat * 96;
        if (n.track === track && tick >= start && tick < end) {
          n.fadeInTicks = fadeIn; n.fadeOutTicks = fadeOut; changed++;
        }
      }
      return { mock: true, applied: false, track, notesChanged: changed, fadeInTicks: fadeIn, fadeOutTicks: fadeOut, fadeTarget };
    }
    case 'set_note_probability': {
      const track = args.track ?? s.trackView.track; needTrack(track);
      const probability = needFinite(args.probability, 'probability');
      if (probability < 0 || probability > 1) fail('probability must be 0-1 (0 mutes the note)');
      const start = args.startTick ?? s.trackView.startTick;
      const end = args.endTick ?? s.trackView.endTick;
      let changed = 0;
      for (const n of phase2().notes) {
        const tick = n.startBeat * 96;
        const match = (args.noteId === undefined || n.id === args.noteId)
          && (args.noteId !== undefined || (tick >= start && tick < end));
        if (n.track === track && match) { n.probability = probability; changed++; }
      }
      return { mock: true, applied: false, track, notesChanged: changed,
        probability, muted: probability === 0, preview: Boolean(args.preview) };
    }
    case 'set_rec_quantize': {
      const q = s.quantize;
      if (args.enabled !== undefined) q.recQuantizeEnabled = Boolean(args.enabled);
      if (args.gridTicks !== undefined) q.gridTicks = needIntRange(args.gridTicks, 'gridTicks', 1, 384);
      if (args.strength !== undefined) q.strength = clamp01(args.strength, 'strength');
      if (args.swing !== undefined) { const v = needFinite(args.swing, 'swing'); if (v < 0 || v > 0.75) fail('swing must be 0-0.75'); q.swing = v; }
      if (args.humanizeTicks !== undefined) q.humanizeTicks = needIntRange(args.humanizeTicks, 'humanizeTicks', 0, 96);
      if (args.humanizeVelocity !== undefined) q.humanizeVelocity = needIntRange(args.humanizeVelocity, 'humanizeVelocity', 0, 63);
      if (args.humanizeLengthTicks !== undefined) q.humanizeLengthTicks = needIntRange(args.humanizeLengthTicks, 'humanizeLengthTicks', 0, 96);
      if (args.seed !== undefined) q.humanizeSeed = needIntRange(args.seed, 'seed', 0, 1000000000);
      return { mock: true, applied: false, quantize: clone(q) };
    }
    case 'quantize_notes': case 'humanize_notes': case 'spread_notes': {
      needTrack(args.track);
      const q = s.quantize;
      const start = args.startTick ?? 0;
      const end = args.endTick ?? Number.MAX_SAFE_INTEGER;
      if (!(end > start)) fail('range needs startTick < endTick');
      const grid = args.gridTicks ?? q.gridTicks;
      const strength = args.strength ?? q.strength;
      const swing = args.swing ?? q.swing;
      const humanTicks = args.humanizeTicks ?? q.humanizeTicks;
      const humanVel = args.humanizeVelocity ?? q.humanizeVelocity;
      const humanLen = args.humanizeLengthTicks ?? q.humanizeLengthTicks ?? 0;
      const seed = args.seed ?? q.humanizeSeed;
      const spreadMode = args.spreadMode ?? q.spreadMode ?? 'tick';
      const spreadSemitones = args.spreadSemitones ?? q.spreadSemitones ?? 12;
      if (!['tick', 'tune', 'slice'].includes(spreadMode)) fail('spreadMode must be tick, tune or slice');
      if (spreadSemitones < -24 || spreadSemitones > 24) fail('spreadSemitones must be -24..24');
      const targets = phase2().notes
        .filter((n) => n.track === args.track && n.startBeat * 96 >= start && n.startBeat * 96 < end)
        .sort((a, b) => a.startBeat - b.startBeat);
      let changed = 0;
      const moves = targets.map((n, i) => {
        const fromTick = Math.round(n.startBeat * 96);
        let toTick = fromTick;
        if (name === 'quantize_notes') {
          const slot = Math.floor(fromTick / grid + 0.5);
          let target = slot * grid;
          if (slot % 2 !== 0) target += swing * grid;
          toTick = Math.round(fromTick + (target - fromTick) * strength);
        } else if (name === 'humanize_notes') {
          toTick = fromTick + Math.round((humanizeUnit(seed, n.id, 1) * 2 - 1) * humanTicks);
          const vel = Math.round(n.velocity * 127)
            + Math.round((humanizeUnit(seed, n.id, 2) * 2 - 1) * humanVel);
          n.velocity = Math.max(1, Math.min(127, vel)) / 127;
          if (humanLen > 0) {
            const len = (n.lengthBeats ?? 0.5) * 96
              + Math.round((humanizeUnit(seed, n.id, 3) * 2 - 1) * humanLen);
            n.lengthBeats = Math.max(24, len) / 96;
          }
        } else if (spreadMode === 'tune') {
          const frac = targets.length <= 1 ? 0 : i / (targets.length - 1);
          n.midi = Math.max(0, Math.min(127, Math.round(
            n.midi - spreadSemitones / 2 + frac * spreadSemitones)));
        } else if (spreadMode === 'slice') {
          // Slice keeps tick; reports the pad rotation it would make.
          n.pad = ((n.pad ?? 1) - 1 + i) % 16 + 1;
        } else {
          toTick = targets.length <= 1 ? start
            : Math.round(start + (i / targets.length) * (end - start));
        }
        toTick = Math.max(0, toTick);
        if (toTick !== fromTick) changed++;
        n.startBeat = toTick / 96;
        return { noteId: n.id, fromTick, toTick, velocity: n.velocity };
      });
      return { mock: true, applied: false, track: args.track, seed,
        spreadMode, spreadSemitones, humanizeLengthTicks: humanLen,
        notesConsidered: targets.length, notesChanged: changed, moves };
    }
    case 'create_sequence': {
      const p3 = phase3();
      const id = p3.nextSequenceId++;
      const seq = { id, name: args.name ? needName(args.name, 'name') : `Sequence ${id}`,
        bars: args.bars === undefined ? (s.transport.bars ?? 4) : needIntRange(args.bars, 'bars', 1, 64),
        mutes: Object.fromEntries(s.tracks.map((t) => [t.id, t.mute])),
        solos: Object.fromEntries(s.tracks.map((t) => [t.id, t.solo])) };
      mock.sequences.push(seq);
      if (args.select) { syncSequence(); s.transport.sequence = id; s.transport.bars = seq.bars; }
      return { mock: true, applied: false, sequenceId: id, sequences: clone(mock.sequences) };
    }
    case 'rename_sequence': {
      const seq = mock.sequences.find((q) => q.id === args.sequence);
      if (!seq) fail(`unknown sequence ${args.sequence}`);
      seq.name = needName(args.name, 'name');
      return { mock: true, applied: false, sequences: clone(mock.sequences) };
    }
    case 'duplicate_sequence': {
      const from = mock.sequences.find((q) => q.id === args.sequence);
      if (!from) fail(`unknown sequence ${args.sequence}`);
      syncSequence();
      const p3 = phase3();
      const copy = { ...clone(from), id: p3.nextSequenceId++,
        name: args.name ? needName(args.name, 'name') : `${from.name} copy` };
      mock.sequences.push(copy);
      return { mock: true, applied: false, sequenceId: copy.id, sequences: clone(mock.sequences) };
    }
    case 'delete_sequence': {
      if (!mock.sequences.some((q) => q.id === args.sequence)) fail(`unknown sequence ${args.sequence}`);
      if (mock.sequences.length <= 1) fail('cannot delete the last sequence');
      mock.sequences = mock.sequences.filter((q) => q.id !== args.sequence);
      s.song.steps = s.song.steps.filter((step) => step.sequence !== args.sequence);
      if (s.transport.sequence === args.sequence) {
        s.transport.sequence = mock.sequences[0].id;
        s.transport.bars = mock.sequences[0].bars;
      }
      return { mock: true, applied: false, sequences: clone(mock.sequences), song: clone(s.song) };
    }
    case 'set_song_chain': {
      if (!Array.isArray(args.steps) || args.steps.length > 256) fail('steps array (max 256) required');
      const p3 = phase3();
      s.song.steps = args.steps.map((step) => {
        if (!mock.sequences.some((q) => q.id === step.sequence)) fail(`unknown sequence ${step.sequence}`);
        return { id: p3.nextSongStepId++, sequence: step.sequence,
          repeats: step.repeats === undefined ? 1 : needIntRange(step.repeats, 'repeats', 1, 64),
          hold: Boolean(step.hold), tempoBpm: step.tempoBpm === undefined ? 0 : needIntRange(step.tempoBpm, 'tempoBpm', 0, 300),
          mode: step.mode === undefined ? 'loop' : step.mode };
      });
      for (const st of s.song.steps) if (st.tempoBpm !== 0 && st.tempoBpm < 20) fail('tempoBpm must be 0 (follow transport) or 20-300');
      for (const st of s.song.steps) if (st.mode !== 'loop' && st.mode !== 'once') fail('mode must be loop or once');
      s.song.current = 0; s.song.next = 0;
      return { mock: true, applied: false, song: clone(s.song) };
    }
    case 'add_song_step': {
      if (!mock.sequences.some((q) => q.id === args.sequence)) fail(`unknown sequence ${args.sequence}`);
      const p3 = phase3();
      const step = { id: p3.nextSongStepId++, sequence: args.sequence,
        repeats: args.repeats === undefined ? 1 : needIntRange(args.repeats, 'repeats', 1, 64),
        hold: Boolean(args.hold),
        tempoBpm: args.tempoBpm === undefined ? 0 : needIntRange(args.tempoBpm, 'tempoBpm', 0, 300),
        mode: args.mode === undefined ? 'loop' : args.mode };
      if (step.tempoBpm !== 0 && step.tempoBpm < 20) fail('tempoBpm must be 0 (follow transport) or 20-300');
      if (step.mode !== 'loop' && step.mode !== 'once') fail('mode must be loop or once');
      const at = args.index === undefined ? s.song.steps.length
        : needIntRange(args.index, 'index', 0, s.song.steps.length);
      s.song.steps.splice(at, 0, step);
      return { mock: true, applied: false, songStepId: step.id, song: clone(s.song) };
    }
    case 'remove_song_step': {
      const i = s.song.steps.findIndex((step) => step.id === args.songStepId);
      if (i < 0) fail(`unknown song step ${args.songStepId}`);
      s.song.steps.splice(i, 1);
      return { mock: true, applied: false, song: clone(s.song) };
    }
    case 'move_song_step': {
      const i = s.song.steps.findIndex((step) => step.id === args.songStepId);
      if (i < 0) fail(`unknown song step ${args.songStepId}`);
      const to = needIntRange(args.toIndex, 'toIndex', 0, s.song.steps.length - 1);
      const [step] = s.song.steps.splice(i, 1);
      s.song.steps.splice(to, 0, step);
      return { mock: true, applied: false, song: clone(s.song) };
    }
    case 'update_song_step': {
      const step = s.song.steps.find((st) => st.id === args.songStepId);
      if (!step) fail(`unknown song step ${args.songStepId}`);
      if (args.repeats !== undefined) step.repeats = needIntRange(args.repeats, 'repeats', 1, 64);
      if (args.hold !== undefined) step.hold = Boolean(args.hold);
      if (args.tempoBpm !== undefined) {
        step.tempoBpm = needIntRange(args.tempoBpm, 'tempoBpm', 0, 300);
        if (step.tempoBpm !== 0 && step.tempoBpm < 20) fail('tempoBpm must be 0 (follow transport) or 20-300');
      }
      if (args.mode !== undefined) {
        if (args.mode !== 'loop' && args.mode !== 'once') fail('mode must be loop or once');
        step.mode = args.mode;
      }
      if (args.sequence !== undefined) {
        if (!mock.sequences.some((q) => q.id === args.sequence)) fail(`unknown sequence ${args.sequence}`);
        step.sequence = args.sequence;
      }
      s.song.selected = step.id;
      return { mock: true, applied: false, songStepId: step.id, song: clone(s.song) };
    }
    case 'clear_song': s.song.steps = []; s.song.playing = false; s.song.current = 0;
      return { mock: true, applied: false, song: clone(s.song) };
    case 'play_song': {
      if (s.song.steps.length === 0) fail('song chain is empty; add a sequence step first');
      s.transport.playing = true; s.song.playing = true;
      s.song.current = s.song.steps[0].id;
      const out = { mock: true, applied: false, song: clone(s.song) };
      if (s.metronome.on && s.metronome.global && s.metronome.sources.song) {
        const bars = s.song.steps.reduce((sum, step) => {
          const seq = mock.sequences.find((q) => q.id === step.sequence);
          return sum + (seq ? seq.bars * step.repeats : 0);
        }, 0);
        out.metronomeSchedule = metronomeSchedule(s.transport.bpm, bars, s.metronome.countInBars);
        out.metronomeNote = 'Click is monitor-only and stays out of recordings.';
      }
      return out;
    }
    case 'get_mutes': return { mock: true, sequence: s.transport.sequence,
      storedPerSequence: true, queueTiming: 'at-sequence-switch',
      queueTimingNote: 'Model queue timing: mutes and solos commit when the sequence switch loads in the shared model; stock queue timing unmeasured.',
      mutes: Object.fromEntries(s.tracks.map((t) => [t.id, t.mute])),
      solo: Object.fromEntries(s.tracks.map((t) => [t.id, t.solo])) };
    case 'set_mutes': {
      if (!args.mutes && !args.solo) fail('mutes object (track id -> boolean) required');
      const validate = (map, what) => {
        if (!map) return;
        if (typeof map !== 'object' || Array.isArray(map)) fail(`${what} object (track id -> boolean) required`);
        for (const [k, v] of Object.entries(map)) {
          needTrack(Number(k));
          if (typeof v !== 'boolean') fail(`${what} values must be boolean`);
        }
      };
      validate(args.mutes, 'mutes');
      validate(args.solo, 'solo');
      if (args.mutes) for (const [k, v] of Object.entries(args.mutes)) needTrack(Number(k)).mute = v;
      if (args.solo) for (const [k, v] of Object.entries(args.solo)) needTrack(Number(k)).solo = v;
      syncSequence();
      return { mock: true, applied: false, sequence: s.transport.sequence,
        storedPerSequence: true, queueTiming: 'at-sequence-switch',
        queueTimingNote: 'Model queue timing: mutes and solos commit when the sequence switch loads in the shared model; stock queue timing unmeasured.',
        mutes: Object.fromEntries(s.tracks.map((t) => [t.id, t.mute])),
        solo: Object.fromEntries(s.tracks.map((t) => [t.id, t.solo])) };
    }
    case 'clear_mutes': {
      for (const t of s.tracks) { t.mute = false; t.solo = false; }
      syncSequence();
      return { mock: true, applied: false, sequence: s.transport.sequence,
        storedPerSequence: true, queueTiming: 'at-sequence-switch',
        mutes: Object.fromEntries(s.tracks.map((t) => [t.id, t.mute])),
        solo: Object.fromEntries(s.tracks.map((t) => [t.id, t.solo])) };
    }
    case 'get_metronome_schedule': {
      const bars = args.bars === undefined ? (s.transport.bars ?? 4)
        : needIntRange(args.bars, 'bars', 0, 256);
      const countInBars = args.countInBars === undefined ? s.metronome.countInBars
        : needIntRange(args.countInBars, 'countInBars', 0, 2);
      const bpm = args.bpm === undefined ? s.transport.bpm : needFinite(args.bpm, 'bpm');
      if (bpm < 20 || bpm > 300) fail('bpm must be 20-300');
      return { mock: true, applied: false, trigger: args.trigger ?? 'sequence',
        bpm, bars, countInBars, oddBeatSound: 'kick', evenBeatSound: 'snare',
        routing: 'monitor-only', excludeFromRecordings: true,
        recordingNote: 'Click is monitor-only and must stay out of USB/line recordings.',
        schedule: metronomeSchedule(bpm, bars, countInBars) };
    }
    case 'get_automation': {
      needTrack(args.track);
      const points = (phase3().automation[args.track] || [])
        .filter((a) => !args.param || a.param === args.param);
      // Honest model fields: thinning not implemented; count-in gate
      // unmeasured (fail-closed unknown).
      return { mock: true, track: args.track, points: clone(points),
        thinningSupported: false, countInGate: 'unknown' };
    }
    case 'add_automation_point': {
      needTrack(args.track);
      const param = needName(args.param, 'param');
      const tick = needIntRange(args.tick, 'tick', 0, 100000);
      const value = clamp01(args.value, 'value');
      const name = typeof args.name === 'string' && args.name.trim() ? args.name.trim() : param;
      const type = typeof args.type === 'string' && args.type.trim() ? args.type.trim() : 'unknown';
      const owner = typeof args.owner === 'string' && args.owner.trim() ? args.owner.trim() : 'unknown';
      const p3 = phase3();
      const point = { id: p3.nextAutomationId++, param, name, type, owner, tick, value };
      (p3.automation[args.track] ??= []).push(point);
      p3.automation[args.track].sort((a, b) => a.tick - b.tick);
      return { mock: true, applied: false, automationId: point.id,
        thinningSupported: false, countInGate: 'unknown',
        points: clone(p3.automation[args.track]) };
    }
    case 'erase_automation': case 'clear_automation': {
      needTrack(args.track);
      const p3 = phase3();
      const before = (p3.automation[args.track] || []).length;
      const start = args.startTick ?? 0;
      const end = args.endTick ?? Number.MAX_SAFE_INTEGER;
      p3.automation[args.track] = (p3.automation[args.track] || []).filter((a) =>
        !((name === 'clear_automation' || (a.tick >= start && a.tick < end))
          && (!args.param || a.param === args.param)));
      return { mock: true, applied: false, track: args.track,
        pointsErased: before - p3.automation[args.track].length,
        pointsRemaining: p3.automation[args.track].length,
        points: clone(p3.automation[args.track]) };
    }
    case 'get_midi_status': return { result: clone(s.midi), state: clone(s) };
    case 'set_midi_settings': {
      for (const r of s.midi.requiredSettings)
        if (args[r.key] !== undefined) r.confirmed = Boolean(args[r.key]);
      s.midi.settingsConfirmed = s.midi.requiredSettings.every((r) => r.confirmed);
      s.midi.ready = s.midi.settingsConfirmed && s.midi.backend.available;
      return { applied: true, result: clone(s.midi), state: clone(s) };
    }
    case 'undo_phase3': return {mock:true,applied:false,undone:'mock'};
    case 'set_committed_popup': { const claimed=['time-correct','project-save','sample-save'].includes(args.popup); return {mock:true,applied:false,committedPopup:claimed?args.popup:'unknown',popupClaimed:claimed,popupFailClosed:true,popupSource:'model',popupRouteProven:false}; }
    case 'get_committed_popup': return {mock:true,applied:false,committedPopup:'unknown',popupClaimed:false,popupFailClosed:true,popupSource:'model',popupRouteProven:false};
    case 'clear_selection_loop': { phase3().trackView.loop.enabled=false; return {mock:true,applied:false,loop:phase3().trackView.loop}; }
    default: fail(`unknown tool ${name}`);
  }
}

async function callUnitTool(name, args) {
  // Phase 2 tools map 1:1 onto same-named service commands and
  // return the full envelope (applied/modelUpdated included).
  if (PHASE2_TOOLS.has(name) || PHASE3_TOOLS.has(name)) return unitPhase2Command(name, args);
  // Map MCP tools onto the unit HTTP API; every write returns fresh state.
  const state = async () => (await unit('/api/state')).json();
  switch (name) {
    case 'get_state': return state();
    case 'get_tracks': return (await state()).tracks;
    case 'get_pads': return (await state()).pads;
    case 'get_routing': return (await state()).routing;
    case 'get_project': case 'get_sequences': case 'get_parameters': {
      const s = await state(); return { note: 'Derived from unit state in v1.', transport: s.transport, unit: s.unit };
    }
    case 'screenshot': { const r = await unit('/api/screenshot'); const buf = Buffer.from(await r.arrayBuffer()); return { format: r.headers.get('content-type') || 'image/png', contentBase64: buf.toString('base64') }; }
    case 'list_files': return (await unit(`/api/files?path=${encodeURIComponent(args.path || '/')}`)).json();
    case 'download_file': { const r = await unit(`/api/download?path=${encodeURIComponent(args.path)}`); const buf = Buffer.from(await r.arrayBuffer()); return { path: args.path, size: buf.length, contentBase64: buf.toString('base64') }; }
    case 'upload_sample': {
      const fd = new FormData();
      fd.append('file', new Blob([Buffer.from(args.contentBase64 || '', 'base64')]), String(args.path).split('/').pop());
      const r = await fetch(`${UNIT_URL}/api/upload?path=${encodeURIComponent(args.path)}`, { method: 'POST', body: fd });
      if (!r.ok) fail(`Upload failed (${r.status}) — if the file exists, retry with confirm:true.`);
      return { uploaded: args.path };
    }
    default: return unitCommand({ type: name, ...args });
  }
}

async function handleRpc(msg) {
  if (!msg || msg.jsonrpc !== '2.0') return { jsonrpc: '2.0', id: msg?.id ?? null, error: { code: -32600, message: 'Invalid Request' } };
  if (msg.id === undefined || msg.id === null) return null; // notification
  const reply = (result) => ({ jsonrpc: '2.0', id: msg.id, result });
  try {
    switch (msg.method) {
      case 'initialize': return reply({
        protocolVersion: msg.params?.protocolVersion || '2025-03-26',
        capabilities: { tools: {} },
        serverInfo: { name: 'wingman-qol', version: '0.1.0' },
      });
      case 'ping': return reply({});
      case 'tools/list': return reply({ tools: TOOLS });
      case 'tools/call': {
        const { name, arguments: args } = msg.params || {};
        try {
          const out = await callTool(name, args || {});
          const content = [{ type: 'text', text: JSON.stringify(out, null, 2) }];
          if (name === 'screenshot' && out.contentBase64) content.unshift({ type: 'image', data: out.contentBase64, mimeType: out.format || 'image/png' });
          return reply({ content, structuredContent: out, isError: false });
        } catch (e) {
          return reply({ content: [{ type: 'text', text: e.message }], isError: true });
        }
      }
      default: return { jsonrpc: '2.0', id: msg.id, error: { code: -32601, message: `Method not found: ${msg.method}` } };
    }
  } catch (e) {
    return { jsonrpc: '2.0', id: msg.id, error: { code: -32603, message: e.message } };
  }
}

if (process.argv.includes('--http')) {
  const port = Number(process.env.MCP_HTTP_PORT || 47822);
  createServer((req, res) => {
    const send = (code, body) => { res.writeHead(code, { 'Content-Type': 'application/json' }); res.end(body ? JSON.stringify(body) : ''); };
    if (req.method === 'GET' && req.url === '/health') return send(200, { ok: true, mode: MOCK ? 'mock' : 'unit', tools: TOOLS.length });
    if (req.method !== 'POST' || !req.url.startsWith('/mcp')) return send(404, { error: 'not found' });
    let data = '';
    req.on('data', (c) => { data += c; if (data.length > 25 * 1024 * 1024) req.destroy(); });
    req.on('end', async () => {
      let msg; try { msg = JSON.parse(data); } catch { return send(400, { error: 'invalid JSON' }); }
      const out = await handleRpc(msg);
      if (!out) return send(202);
      send(200, out);
    });
  }).listen(port, '127.0.0.1', () => console.error(`wingman-qol MCP http://127.0.0.1:${port}/mcp mode=${MOCK ? 'mock' : 'unit'}`));
} else {
  const rl = createInterface({ input: process.stdin });
  rl.on('line', async (line) => {
    if (!line.trim()) return;
    let msg; try { msg = JSON.parse(line); } catch { return; }
    const out = await handleRpc(msg);
    if (out) process.stdout.write(`${JSON.stringify(out)}\n`);
  });
  console.error(`wingman-qol MCP stdio mode=${MOCK ? 'mock' : 'unit'}`);
}
