#!/usr/bin/env node
// WingmanQOL MCP server (companion-only; v1 tools plus Phase 2 tools).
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
  ['play', 'Start playback.', obj()],
  ['stop', 'Stop playback. Always allowed.', obj()],
  ['trigger_pad', 'Trigger a pad (1-16), optional velocity 0-1.', obj({ pad: int, velocity: num }, ['pad'])],
  ['set_bpm', 'Set tempo, 30-300 BPM.', obj({ bpm: num }, ['bpm'])],
  ['select_sequence', 'Select sequence by id.', obj({ sequence: int }, ['sequence'])],
  ['select_track', 'Select track by id.', obj({ track: int }, ['track'])],
  ['select_pad', 'Select pad by id (1-16).', obj({ pad: int }, ['pad'])],
  ['set_parameter', 'Set a named parameter value.', obj({ name: str, value: {} }, ['name', 'value'])],
  ['set_track_volume', 'Set track volume 0-1.', obj({ track: int, volume: num }, ['track', 'volume'])],
  ['set_pad_volume', 'Set pad volume 0-1.', obj({ pad: int, volume: num }, ['pad', 'volume'])],
  ['set_mute', 'Mute or unmute a track.', obj({ track: int, mute: bool }, ['track', 'mute'])],
  ['set_solo', 'Solo or unsolo a track.', obj({ track: int, solo: bool }, ['track', 'solo'])],
  ['set_knob_fx', 'Set knob FX type and/or amount 0-1.', obj({ type: str, amount: num })],
  ['set_metronome', 'Metronome on/off, volume 0-1, count-in bars 0-2.', obj({ on: bool, volume: num, countInBars: int })],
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
].map(([name, description, inputSchema]) => ({ name, description, inputSchema }));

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
    fail(`Unit refused ${name} (${r.status})${body.error ? `: ${body.error}` : ''}. A Phase 2 service on the unit is required for this tool.`);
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
    case 'get_sequences': return clone(mock.sequences);
    case 'get_parameters': return { ...clone(mock.parameters), selection: clone(mock.selection) };
    case 'screenshot': return { format: 'svg-placeholder', note: 'Mock mode placeholder. A connected unit returns a PNG frame.', state: clone(s.transport) };
    case 'play': s.transport.playing = true; return clone(s);
    case 'stop': s.transport.playing = false; return clone(s);
    case 'trigger_pad': { const p = needPad(args.pad); mock.lastTriggeredPad = { pad: p.id, velocity: clamp01(args.velocity ?? 1, 'velocity'), at: new Date().toISOString() }; mock.selection.pad = p.id; return { triggered: mock.lastTriggeredPad, state: clone(s) }; }
    case 'set_bpm': if (!(args.bpm >= 30 && args.bpm <= 300)) fail('bpm must be 30-300'); s.transport.bpm = args.bpm; return clone(s);
    case 'select_sequence': if (!mock.sequences.some((q) => q.id === args.sequence)) fail(`unknown sequence ${args.sequence}`); s.transport.sequence = args.sequence; return clone(s);
    case 'select_track': needTrack(args.track); mock.selection.track = args.track; return { selection: clone(mock.selection), state: clone(s) };
    case 'select_pad': needPad(args.pad); mock.selection.pad = args.pad; return { selection: clone(mock.selection), state: clone(s) };
    case 'set_parameter': mock.parameters[args.name] = args.value; return { parameters: clone(mock.parameters), state: clone(s) };
    case 'set_track_volume': needTrack(args.track).volume = clamp01(args.volume, 'volume'); return clone(s);
    case 'set_pad_volume': needPad(args.pad).volume = clamp01(args.volume, 'volume'); return clone(s);
    case 'set_mute': needTrack(args.track).mute = Boolean(args.mute); return clone(s);
    case 'set_solo': needTrack(args.track).solo = Boolean(args.solo); return clone(s);
    case 'set_knob_fx': if (args.type !== undefined) mock.parameters['knob_fx.type'] = args.type; if (args.amount !== undefined) mock.parameters['knob_fx.amount'] = clamp01(args.amount, 'amount'); return { parameters: clone(mock.parameters), state: clone(s) };
    case 'set_metronome': if (args.on !== undefined) s.metronome.on = Boolean(args.on); if (args.volume !== undefined) s.metronome.volume = clamp01(args.volume, 'volume'); if (args.countInBars !== undefined) { if (![0,1,2].includes(args.countInBars)) fail('countInBars must be 0, 1 or 2'); s.metronome.countInBars = args.countInBars; } return clone(s);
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
    default: fail(`unknown tool ${name}`);
  }
}

async function callUnitTool(name, args) {
  // Phase 2 tools map 1:1 onto same-named service commands and
  // return the full envelope (applied/modelUpdated included).
  if (PHASE2_TOOLS.has(name)) return unitPhase2Command(name, args);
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
