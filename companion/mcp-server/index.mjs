#!/usr/bin/env node
// WingmanQOL MCP server (companion-only; v1 + Phase 2 + Phase 3 tools).
// Minimal MCP JSON-RPC implementation: initialize, ping, tools/list, tools/call
// over stdio (newline-delimited) and HTTP POST /mcp. No external dependencies,
// so it runs anywhere Node 18+ runs, including offline.
// UNIT_URL=https://192.168.155.1:7443 proxies the unit API over HTTPS
// (0.3.35: the unit service binds HTTPS only; HTTP 7411 removed).
// The unit certificate is self-signed, so Node needs
// NODE_TLS_REJECT_UNAUTHORIZED=0 for this self-signed test cert --
// see README; that setting only affects this process.
// No auth: unit API reachable only via the USB network link.
import { createServer } from 'node:http';
import { createInterface } from 'node:readline';

const UNIT_URL = (process.env.UNIT_URL || '').replace(/\/+$/, '');
if (!UNIT_URL) {
  console.error('wingman-qol MCP needs UNIT_URL (the unit on the USB network link), e.g. UNIT_URL=https://192.168.155.1:7443');
  process.exit(1);
}
if (!UNIT_URL.startsWith('https://')) {
  console.error('wingman-qol MCP: UNIT_URL must start with https:// (0.3.35 removed HTTP 7411; the unit binds HTTPS only), got: ' + UNIT_URL);
  process.exit(1);
}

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
  ['screenshot', 'Unit screen image (PNG from the unit).', obj()],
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
  ['set_knob_fx', 'Set knob FX type/params and/or amount 0-1 (sidecar-only; unit DSP hook unpinned).', obj({ fx: str, amount: num, name: str })],
  ['set_metronome', 'Metronome on/off, volume 0-1, count-in bars 0-2, global whenever-playback and per-source (pads/sequence/song) toggles. Click is monitor-only, kept out of recordings.', obj({ on: bool, volume: num, countInBars: int, global: bool, sources: { type: 'object', properties: { pads: bool, sequence: bool, song: bool }, additionalProperties: false } })],
  ['list_files', 'List files under a path (default /).', obj({ path: str })],
  ['upload_sample', 'Upload a sample (base64). Overwriting an existing file needs confirm:true.', obj({ path: str, contentBase64: str, confirm }, ['path'])],
  ['download_file', 'Download a file as base64.', obj({ path: str }, ['path'])],
  ['load_project', 'Load a project. Destructive: needs confirm:true.', obj({ path: str, confirm }, ['path'])],
  ['save_project', 'Save the current project. No confirm needed; an automatic safety snapshot is taken before a multi-track save.', obj({})],
  ['assign_sample_to_pad', 'Assign a sample file to a pad (1-16). Destructive: needs confirm:true.', obj({ pad: int, path: str, confirm }, ['pad', 'path'])],
  ['get_routing', 'Current Audinaut routing direction, buffer, preset, helper presence.', obj()],
  ['set_routing_preset', 'Apply a routing preset by name. Loopback presets are refused.', obj({ preset: str }, ['preset'])],
  ['set_direction', 'Set routing direction: mpc_to_pc, pc_to_mpc, or both ways/loopback (confirm:true accepts the feedback warning).', obj({ direction: str, confirm }, ['direction'])],
  ['set_buffer', 'Set routing buffer size in samples (64/128/256/512/1024).', obj({ buffer: int }, ['buffer'])],
  ['start_job', 'Start a background job (e.g. stem_separation, warp).', obj({ type: str, params: { type: 'object' } }, ['type'])],
  ['job_status', 'Status and progress of a job.', obj({ id: str }, ['id'])],
  ['cancel_job', 'Cancel a running job.', obj({ id: str }, ['id'])],
  // Phase 2 tools. In unit mode each maps to a same-named service
  // command via POST /api/command and returns the full service
  // envelope, so applied/modelUpdated is never hidden. Until a
// Phase 2 service is installed on the unit (separate go-ahead),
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
  // every command reports its real status.
  ['phase3_status', 'Phase 3 items 1-8 status: real / model / partial, named plainly.', obj()],
  ['remote_tap', 'Synthetic measured panel button press via helper. Keys incl minus55 plus54 chop75 loop74 sixteen_levels40 sample_select36 note_repeat11 tap_tempo53 erase9 sample_record73 seq_record80 (Ch1). SHIFT combos only previously proven set.', obj({ key: str, shift: bool }, ['key'])],
  ['remote_control', 'Synthetic measured absolute control via helper: k1 CC16 k2 CC17 k3 CC18 main_volume CC19 fader CC20, value 0-1 (or raw 0-127 with raw:true); encoder steps -32..32.', obj({ key: str, value: num, raw: bool, steps: int }, ['key'])],
  ['pad_bank_hold', 'Synthetic PAD BANK hold down/up/heartbeat, measured ch1 note 35, lease watchdog. While held trigger_pad bankChoice pads1-8 choose A-H.', obj({ action: str }, ['action'])],
  ['get_pad_bank', 'Device bank letter from stock LED controllers 57-64 A-H, or unknown until seen.', obj()],
  ['preview_automation_erase', 'F23 preview automation erase count in range/param without deleting.', obj({ track: int, param: str, startTick: int, endTick: int }, ['track'])],
  ['get_page', 'Shared page state: companionPage, mpcPage, sync applied flag.', obj()],
  ['set_companion_page', 'Select the companion sidebar page (tracks, step-edit, sample, chop, mixer, browser, tuner-key, metronome, routing, mirror, phase3, settings). Measured SAMPLE/SEQ pages also send the helper surface trigger.', obj({ page: str }, ['page'])],
  ['set_mpc_page', 'Record a page change from the unit; the companion follows in the shared model.', obj({ page: str }, ['page'])],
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
  ['update_song_step', 'F17 update one song step: repeats, overrideBars (0=full, 1..bars=truncated), hold, tempoBpm (0 = follow transport), mode (loop/once), sequence.', obj({ songStepId: int, repeats: int, overrideBars: int, hold: bool, tempoBpm: int, mode: str, sequence: int }, ['songStepId'])],
  ['clear_song', 'F17 clear the song chain. Destructive: needs confirm:true.', obj({ confirm })],
  ['play_song', 'F17 play the song chain; F19 global metronome schedule included when on.', obj()],
  ['get_mutes', 'F18 mutes for the current sequence.', obj()],
  ['set_mutes', 'F18 set track mutes and/or solos (objects track id -> boolean), stored per sequence, recalled on switch; queue timing reported.', obj({ mutes: { type: 'object' }, solo: { type: 'object' } })],
  ['clear_mutes', 'F18 clear all track mutes on the current sequence.', obj()],
  ['get_metronome_schedule', 'F19 click schedule model: count-in first, kick odd beats, snare even, monitor-only out of recordings.', obj({ bars: int, countInBars: int, bpm: num, trigger: str })],
  ['get_automation', 'F23 automation points on a track, optionally one parameter.', obj({ track: int, param: str }, ['track'])],
  ['add_automation_point', 'F23 add an automation point (tick, value 0-1; name/type/owner optional).', obj({ track: int, param: str, tick: int, value: num, name: str, type: str, owner: str }, ['track', 'param', 'tick', 'value'])],
  ['erase_automation', 'F23 erase automation points in a tick range (collision-safe: track + parameter only). Destructive: needs confirm:true.', obj({ track: int, param: str, startTick: int, endTick: int, confirm }, ['track'])],
  ['clear_automation', 'F23 clear automation on a track (optionally one parameter). Destructive: needs confirm:true.', obj({ track: int, param: str, confirm }, ['track'])],
  ['undo_phase3', 'One-level snapshot undo for last transform/range erase in shared model.', obj()],
  ['set_committed_popup', 'Claimed-popup model state (time-correct/project-save/sample-save). Model test route.', obj({ popup: str }, ['popup'])],
  ['get_committed_popup', 'Helper popup-read opt-in state: follows helper-committed-popup for claimed popups; stale/unmapped keeps last known.', obj()],
  ['clear_selection_loop', 'Clear selection loop; loop also clears on sequence switch.', obj()],
  ['get_midi_status', 'MIDI stock-control status: ALSA route auto-detection to stock input port, ready flag.', obj()],
  ['set_midi_settings', 'MIDI settings are auto-detected from the ALSA route; reports the detected route status.', obj()],
  ['set_note_probability', 'F04 set note probability 0-1 on the selection or one note (0 mutes the note). Destructive: needs confirm:true. preview:true reports the would-be change.', obj({ track: int, probability: num, startTick: int, endTick: int, noteId: int, confirm, preview: bool }, ['track', 'probability'])],
  ['update_song_step', 'F17 update one song step: repeats, overrideBars (0=full, 1..bars=truncated), hold, tempoBpm (0 = follow transport), mode (loop/once), sequence; sets selected step.', obj({ songStepId: int, repeats: int, overrideBars: int, hold: bool, tempoBpm: int, mode: str, sequence: int }, ['songStepId'])],
  // 0.3.36 File (DFOS Trash/Snapshots/Expansions) & Extended Page Tools
  ['explode_track', 'Explode track notes into per-pad tracks. Destructive: needs confirm:true.', obj({ track: int, confirm }, ['track'])],
  ['set_track_meta', 'Set trackType (drum/keygroup/plugin/midi/cv/audio), midiClock, muteGroup.', obj({ track: int, trackType: str, midiClock: bool, muteGroup: int }, ['track'])],
  ['set_sequence_extra', 'Set sequence bank A-H, tempoMode (seq/global), stepEdit, locators.', obj({ bank: str, tempoMode: str, stepEdit: bool })],
  ['capture_sequence_state', 'Capture sequence state into sidecar.', obj()],
  ['recall_sequence_state', 'Recall sequence state from sidecar.', obj()],
  ['set_chop_128', 'Update 128-slice A-H chop config/slices.', obj({ mode: str, threshold: num, link: bool })],
  ['chop_extract', 'Extract chopped slices to pad assignments. Destructive: needs confirm:true.', obj({ confirm })],
  ['chop_assign_all', 'Assign all chopped slices across banks A-H. Destructive: needs confirm:true.', obj({ confirm })],
  ['chop_remap', 'Remap chopped slices to pads/banks.', obj()],
  ['start_sample_job', 'Start sample warp/process job (wingman-dsp/rubberband-r2/r3/signalsmith).', obj({ engine: str, pad: int, destructive: bool, confirm }, ['engine'])],
  ['start_stem_job', 'Start stem separation job (spleeter/ht-demucs/scnet/open-unmix).', obj({ engine: str, target: str, pad: int }, ['engine'])],
  ['cancel_sample_job', 'Cancel a sample/stem job.', obj({ jobId: str }, ['jobId'])],
  ['set_sample_select', 'Set Sample Select prefs, pool, tags, homeFolder.', obj({ homeFolder: str, hideAutorun: bool })],
  ['match_key_apply', 'Compute/apply Match Key semitone shift to pad.', obj({ pad: int, targetNote: str, semitones: int, detectedKey: str, autoWarp: bool })],
  ['load_kit', 'Load Kit (.xpm) into model with missing-pad clearing. Destructive: needs confirm:true.', obj({ path: str, confirm }, ['path'])],
  ['load_keygroup', 'Load Keygroup into pads. Destructive: needs confirm:true.', obj({ path: str, confirm }, ['path'])],
  ['load_sxq', 'Load demo .sxq sequence. Destructive: needs confirm:true.', obj({ path: str, confirm }, ['path'])],
  ['load_pad_bank', 'Load pad bank A-H. Destructive: needs confirm:true.', obj({ bank: str, confirm }, ['bank'])],
  ['set_mixer_extra', 'Set Mixer inserts, sends, returns, outputs, killEq, muteGroups, multiSelect, autoMode/Shape (sidecar-only; unit DSP hook unpinned).', obj({ autoMode: str, autoShape: str, inserts: { type: 'object' }, sends: { type: 'object' }, returns: { type: 'object' }, outputs: { type: 'object' }, killEq: { type: 'object' }, muteGroups: { type: 'object' }, multiSelect: { type: 'array', items: int } })],
  ['set_part_volume', 'Patch exact .xpj mixable.volume (0-1) for trackIndex + padIdx with backup and verify (unitReloaded:false).', obj({ trackIndex: int, padIdx: int, partKey: str, volume: num }, ['volume'])],
  ['set_mute_group_active', 'Toggle Mute Group 1-4 in Song-playback-only partMutes_.', obj({ group: int, active: bool, bank: str }, ['group', 'active'])],
  ['set_pad_eq', 'Set per-part 3-band Pad EQ (±12 dB), Kill Low/Mid/High, preset, and envelope points (sidecar-only; unit DSP hook unpinned).', obj({ partKey: str, low: num, mid: num, high: num, killLow: bool, killMid: bool, killHigh: bool, enabled: bool, presetName: str, savePresetAs: str, envelope: { type: 'array' } }, ['partKey'])],
  ['set_pad_fx', 'Set Pad FX stack (max 4), bypass flags, latch, fixedFader, fixedValue (0-100), flexBeat, knobFx options, hides (sidecar-only; unit hook unpinned).', obj({ stack: { type: 'array', items: str }, bypass: { type: 'array', items: bool }, latch: bool, fixedFader: bool, fixedValue: num, flexBeat: bool, amount: num, knobFxSelected: str, knobFxHold: bool, knobFxBypass: bool, hidePadFx: bool, hideFlexBeat: bool, hideColorComp: bool, hideKnobFx: bool, hideMasterSlot: bool })],
  ['print_pad_fx', 'Print Pad FX into pad. Destructive: needs confirm:true.', obj({ pad: int, confirm })],
  ['print_knob_fx', 'Print Knob FX into pad. Destructive: needs confirm:true.', obj({ pad: int, confirm })],
  ['remove_pad_fx', 'Remove Pad FX stack. Destructive: needs confirm:true.', obj({ confirm })],
  ['set_sample_record', 'Set Sample Record config (inputSource, thresholdDb, seqLengthBars, targetPad, toSeq, inputFx, looperCountInBars).', obj({ inputSource: str, thresholdDb: num, seqLengthBars: int, targetPad: int, toSeq: bool, inputFx: { type: 'array', items: str }, looperCountInBars: int })],
  ['set_keys_scale', 'Set F14 KEYS / 16 Levels Scale / Chord / Arp config (sidecar-only; stock pad intercept unpinned).', obj({ enabled: bool, mode: str, rootNote: int, scale: str, chordType: str, arpEnabled: bool, arpRate: str, midiChannel: int })],
  ['play_scale_note', 'Send ALSA MIDI NoteOn for Companion-triggered Scale/Chord note(s).', obj({ note: int, notes: { type: 'array', items: int }, channel: int, velocity: int })],
  ['stop_scale_note', 'Send ALSA MIDI NoteOff for Companion-triggered Scale/Chord note(s).', obj({ note: int, notes: { type: 'array', items: int }, channel: int })],
  ['set_midi_learn_slot', 'Set F15 MIDI Learn slot 0-63 (default takeover pickup, jump/pickup/scale, knobSpeed).', obj({ slot: int, channel: int, cc: int, target: str, takeover: str, knobSpeed: num, enabled: bool }, ['slot'])],
  ['clear_midi_learn_slot', 'Clear F15 MIDI Learn slot 0-63.', obj({ slot: int }, ['slot'])],
  ['set_midi_out_channel', 'Set F16 MIDI out channel per track (0=Off, 1-16) and PC sequence select channel (default Ch 1).', obj({ pcSequenceChannel: int, track: int, channel: int })],
  ['set_fader_function', 'Set F33 assignable fader function (sidecar-only; stock DSP hook unpinned).', obj({ mode: str, target: str, cc: int, min: int, max: int })],
  ['sample_record_action', 'Trigger Sample Record action (arm/start/stop/flatten/keep/discard).', obj({ action: str, confirm }, ['action'])],
  ['set_seq_record', 'Set Seq Record flags (trackMuteStaysOpen, perSeqMuteRecall, noteRepeatRate).', obj({ trackMuteStaysOpen: bool, perSeqMuteRecall: bool, noteRepeatRate: str })],
  ['toggle_overdub_new_track', 'Toggle Overdub into new track (SHIFT+B1).', obj({ enabled: bool })],
  ['finish_overdub_pass', 'Finish overdub pass with recorded note count.', obj({ notesRecorded: int }, ['notesRecorded'])],
  ['tracks_full_choice', 'Handle Tracks Full choice (keep-current, stop, new-sequence).', obj({ choice: str }, ['choice'])],
  ['trash_file', 'Move card/internal file or folder to DFOS Trash (refuses loaded project/system). Destructive: needs confirm:true.', obj({ root: str, path: str, confirm }, ['path'])],
  ['list_trash', 'List DFOS Trash items.', obj()],
  ['restore_trash', 'Restore item from DFOS Trash. Destructive: needs confirm:true.', obj({ id: str, overwrite: bool, confirm }, ['id'])],
  ['rename_file', 'Rename card/internal file or folder (updates sidecars).', obj({ root: str, path: str, newName: str }, ['path', 'newName'])],
  ['move_file', 'Move file or folder. Destructive: needs confirm:true.', obj({ root: str, src: str, dst: str, overwrite: bool, confirm }, ['src', 'dst'])],
  ['copy_file', 'Copy file or folder.', obj({ root: str, src: str, dst: str, overwrite: bool }, ['src', 'dst'])],
  ['mkdir_file', 'Create folder under card or internal user area.', obj({ root: str, path: str }, ['path'])],
  ['list_snapshots', 'List Wingman safety snapshots.', obj()],
  ['restore_snapshot', 'Restore snapshot into WingmanQOL/restored. Destructive: needs confirm:true.', obj({ name: str, confirm }, ['name'])],
  ['scan_expansions', 'Scan EXPANSIONS, Kit Home, current & internal Kits.', obj({ current: str, kitHome: str })],
  ['inspect_kit', 'Inspect .xpm kit/keygroup, .sxq sequence, or .xpn expansion.', obj({ root: str, path: str }, ['path'])],
  ['unpack_xpn', 'Unpack .xpn expansion archive safely. Destructive: needs confirm:true.', obj({ path: str, dest: str, overwrite: bool, confirm }, ['path'])],
  ['debug_blackbox', 'Read Debug Black Box telemetry & crash-dump inventory.', obj()],
].map(([name, description, inputSchema]) => ({ name, description, inputSchema }));

export const PHASE3_TOOLS = new Set([
  'phase3_status', 'remote_tap', 'remote_control', 'pad_bank_hold', 'get_pad_bank', 'preview_automation_erase',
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
  // 0.3.36 extended commands:
  'explode_track', 'set_track_meta', 'set_sequence_extra', 'capture_sequence_state',
  'recall_sequence_state', 'set_chop_128', 'chop_extract', 'chop_assign_all',
  'chop_remap', 'start_sample_job', 'start_stem_job', 'cancel_sample_job',
  'set_sample_select', 'match_key_apply', 'load_kit', 'load_keygroup',
  'load_sxq', 'load_pad_bank', 'set_mixer_extra', 'set_part_volume', 'set_mute_group_active', 'set_pad_eq', 'set_pad_fx', 'print_pad_fx',
  'print_knob_fx', 'remove_pad_fx', 'set_sample_record', 'sample_record_action',
  'set_seq_record', 'toggle_overdub_new_track', 'finish_overdub_pass',
  'tracks_full_choice',
  // 0.3.68 Phase 5:
  'set_keys_scale', 'play_scale_note', 'stop_scale_note',
  'set_midi_learn_slot', 'clear_midi_learn_slot',
  'set_midi_out_channel', 'set_fader_function',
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
  explode_track: 'explode_track (splits track into per-pad tracks)',
  chop_extract: 'chop_extract (overwrites pad slice assignments)',
  chop_assign_all: 'chop_assign_all (overwrites pad assignments)',
  load_kit: 'load_kit (overwrites pad kit assignment)',
  load_keygroup: 'load_keygroup (overwrites pad keygroup assignment)',
  load_sxq: 'load_sxq (loads sequence over target slot)',
  load_pad_bank: 'load_pad_bank (overwrites bank pads)',
  print_pad_fx: 'print_pad_fx (prints Pad FX audio)',
  print_knob_fx: 'print_knob_fx (prints Knob FX audio)',
  remove_pad_fx: 'remove_pad_fx (clears Pad FX stack)',
  trash_file: 'trash_file (moves file/folder to DFOS Trash)',
  restore_trash: 'restore_trash (restores Trash item)',
  move_file: 'move_file (moves file/folder)',
  restore_snapshot: 'restore_snapshot (restores snapshot)',
  unpack_xpn: 'unpack_xpn (unpacks expansion archive)',
};

class ToolError extends Error {}
const fail = (msg) => { throw new ToolError(msg); };
const needConfirm = (args, what) => { if (args.confirm !== true) fail(`Refused: ${what} is destructive and needs confirm:true in the tool call.`); };
function guardDirection(direction, args) {
  const d = String(direction).toLowerCase();
  // 0.3.34 item 34: both-ways/loopback allowed, with the feedback
  // warning accepted via confirm:true.
  if (['both', 'loopback', 'bidirectional', 'mpc_to_pc_and_back'].includes(d) || d.includes('loopback')) {
    if (args.confirm !== true)
      fail('Refused: routing both ways at once feeds the output straight back into the input and can howl (feedback loop). Re-send with confirm:true to accept the warning, or pick mpc_to_pc / pc_to_mpc.');
    return d;
  }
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
  if (name === 'set_direction') args = { ...args, direction: guardDirection(args.direction, args) };
  // 0.3.34 item 34: loopback/both presets allowed with confirm:true.
  if (name === 'set_routing_preset' && /loopback|both/i.test(String(args.preset)) && args.confirm !== true)
    fail('Refused: that preset routes both ways at once and can feed back. Re-send with confirm:true to accept the warning.');

  return callUnitTool(name, args);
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
    case 'trash_file': return (await unit('/api/files/delete', { method: 'POST', body: JSON.stringify(args) })).json();
    case 'list_trash': return (await unit('/api/files/trash')).json();
    case 'restore_trash': return (await unit('/api/files/restore', { method: 'POST', body: JSON.stringify(args) })).json();
    case 'rename_file': return (await unit('/api/files/rename', { method: 'POST', body: JSON.stringify(args) })).json();
    case 'move_file': return (await unit('/api/files/move', { method: 'POST', body: JSON.stringify(args) })).json();
    case 'copy_file': return (await unit('/api/files/copy', { method: 'POST', body: JSON.stringify(args) })).json();
    case 'mkdir_file': return (await unit('/api/files/mkdir', { method: 'POST', body: JSON.stringify(args) })).json();
    case 'list_snapshots': return (await unit('/api/files/snapshots')).json();
    case 'restore_snapshot': return (await unit('/api/files/snapshot-restore', { method: 'POST', body: JSON.stringify(args) })).json();
    case 'scan_expansions': return (await unit(`/api/files/scan-expansions?current=${encodeURIComponent(args.current || '')}&kitHome=${encodeURIComponent(args.kitHome || 'Kits')}`)).json();
    case 'inspect_kit': return (await unit('/api/files/inspect-kit', { method: 'POST', body: JSON.stringify(args) })).json();
    case 'unpack_xpn': return (await unit('/api/files/unpack-xpn', { method: 'POST', body: JSON.stringify(args) })).json();
    case 'debug_blackbox': return (await unit('/api/debug/blackbox')).json();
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
    if (req.method === 'GET' && req.url === '/health') return send(200, { ok: true, mode: 'unit', tools: TOOLS.length });
    if (req.method !== 'POST' || !req.url.startsWith('/mcp')) return send(404, { error: 'not found' });
    let data = '';
    req.on('data', (c) => { data += c; if (data.length > 25 * 1024 * 1024) req.destroy(); });
    req.on('end', async () => {
      let msg; try { msg = JSON.parse(data); } catch { return send(400, { error: 'invalid JSON' }); }
      const out = await handleRpc(msg);
      if (!out) return send(202);
      send(200, out);
    });
  }).listen(port, '127.0.0.1', () => console.error(`wingman-qol MCP http://127.0.0.1:${port}/mcp mode=unit`));
} else {
  const rl = createInterface({ input: process.stdin });
  rl.on('line', async (line) => {
    if (!line.trim()) return;
    let msg; try { msg = JSON.parse(line); } catch { return; }
    const out = await handleRpc(msg);
    if (out) process.stdout.write(`${JSON.stringify(out)}\n`);
  });
  console.error(`wingman-qol MCP stdio mode=unit`);
}
