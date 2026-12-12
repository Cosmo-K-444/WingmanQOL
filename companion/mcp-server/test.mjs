// MCP smoke test against mock state over stdio + HTTP.
// Run: npm run test:mcp   (from companion/)
import { spawn } from 'node:child_process';
import { createInterface } from 'node:readline';
import assert from 'node:assert';

const EXPECTED = ['get_state','get_project','get_tracks','get_pads','get_sequences','get_parameters','screenshot','play','stop','trigger_pad','set_bpm','select_sequence','select_track','select_pad','set_parameter','set_track_volume','set_pad_volume','set_mute','set_solo','set_knob_fx','set_metronome','list_files','upload_sample','download_file','load_project','save_project','assign_sample_to_pad','get_routing','set_routing_preset','set_direction','set_buffer','start_job','job_status','cancel_job',
  // Phase 2
  'rename_track','set_track_pan','duplicate_track','clear_track','get_notes','add_note','delete_note','clear_notes','get_chops','chop_sample','set_chop_point','get_tuner','set_tuner_reference','get_key','set_key','get_sample_trim','set_sample_trim','apply_sample_trim'];

const child = spawn(process.execPath, ['mcp-server/index.mjs'], { env: { ...process.env, MOCK: '1' }, stdio: ['pipe', 'pipe', 'inherit'] });
const pending = new Map(); let seq = 0;
createInterface({ input: child.stdout }).on('line', (line) => {
  const msg = JSON.parse(line);
  if (pending.has(msg.id)) { pending.get(msg.id)(msg); pending.delete(msg.id); }
});
const rpc = (method, params) => new Promise((resolve) => {
  const id = ++seq; pending.set(id, resolve);
  child.stdin.write(`${JSON.stringify({ jsonrpc: '2.0', id, method, params })}\n`);
});
const call = async (name, args = {}) => (await rpc('tools/call', { name, arguments: args })).result;
const data = (r) => JSON.parse(r.content.find((c) => c.type === 'text').text);

try {
  const init = await rpc('initialize', { protocolVersion: '2025-03-26', capabilities: {}, clientInfo: { name: 'test', version: '0' } });
  assert.equal(init.result.serverInfo.name, 'wingman-qol');
  child.stdin.write(`${JSON.stringify({ jsonrpc: '2.0', method: 'notifications/initialized' })}\n`);

  const list = await rpc('tools/list', {});
  assert.deepEqual(list.result.tools.map((t) => t.name), EXPECTED, 'tool list must match v1 + Phase 2 exactly');
  console.log(`ok tools/list (${EXPECTED.length} tools)`);

  const state = data(await call('get_state'));
  assert.equal(state.transport.bpm, 92); assert.equal(state.pads.length, 16); assert.equal(state.tracks.length, 16);
  console.log('ok get_state');

  const trig = data(await call('trigger_pad', { pad: 1, velocity: 0.9 }));
  assert.equal(trig.triggered.pad, 1);
  console.log('ok trigger_pad');

  const bpm = data(await call('set_bpm', { bpm: 120 }));
  assert.equal(bpm.transport.bpm, 120);
  console.log('ok set_bpm');

  const refused = await call('load_project', { path: '/Projects/Midnight Loop.wmqol' });
  assert.equal(refused.isError, true); assert.match(refused.content[0].text, /confirm:true/);
  const refusedSave = await call('save_project', {});
  assert.equal(refusedSave.isError, true);
  const refusedUpload = await call('upload_sample', { path: '/Samples/Drums/kick-dusty.wav', contentBase64: 'AA==' });
  assert.equal(refusedUpload.isError, true);
  const allowed = data(await call('load_project', { path: '/Projects/Midnight Loop.wmqol', confirm: true }));
  assert.equal(allowed.project.name, 'Midnight Loop');
  console.log('ok destructive tools refused without confirm, allowed with it');

  const loop = await call('set_direction', { direction: 'loopback' });
  assert.equal(loop.isError, true); assert.match(loop.content[0].text, /feedback/);
  console.log('ok routing loopback guard');

  const job = data(await call('start_job', { type: 'stem_separation' }));
  assert.equal(data(await call('cancel_job', { id: job.id })).status, 'cancelled');
  console.log('ok jobs');

  // assign_sample_to_pad is destructive on the unit, so the MCP
  // gate must refuse it without confirm too.
  const refusedAssign = await call('assign_sample_to_pad', { pad: 1, path: '/Samples/Drums/kick-dusty.wav' });
  assert.equal(refusedAssign.isError, true); assert.match(refusedAssign.content[0].text, /confirm:true/);
  console.log('ok assign_sample_to_pad confirm gate');

  // --- Phase 2: tracks ---
  assert.equal(data(await call('rename_track', { track: 1, name: 'Drums' })).track.name, 'Drums');
  assert.equal(data(await call('set_track_pan', { track: 1, pan: -0.5 })).track.pan, -0.5);
  assert.equal((await call('set_track_pan', { track: 1, pan: 2 })).isError, true);
  assert.equal((await call('duplicate_track', { track: 1, targetTrack: 3 })).isError, true, 'duplicate needs confirm');
  const dup = data(await call('duplicate_track', { track: 1, targetTrack: 3, confirm: true }));
  assert.equal(dup.track.name, 'Drums copy'); assert.equal(dup.notes.length, 2);
  assert.equal((await call('clear_track', { track: 3 })).isError, true, 'clear_track needs confirm');
  const cleared = data(await call('clear_track', { track: 3, confirm: true }));
  assert.equal(cleared.notesRemoved, 2); assert.equal(cleared.track.name, 'Track 3');
  console.log('ok phase2 tracks');

  // --- Phase 2: notes ---
  assert.equal(data(await call('get_notes', { track: 1 })).notes.length, 2);
  const note = data(await call('add_note', { track: 1, midi: 42, startBeat: 0.5, lengthBeats: 0.25, velocity: 0.8 })).note;
  assert.equal(note.midi, 42);
  assert.equal((await call('add_note', { track: 1, midi: 200, startBeat: 0, lengthBeats: 1 })).isError, true);
  assert.equal((await call('add_note', { track: 1, midi: 42, startBeat: 0, lengthBeats: 0 })).isError, true);
  assert.equal((await call('delete_note', { noteId: note.id })).isError, true, 'delete_note needs confirm');
  assert.equal(data(await call('delete_note', { noteId: note.id, confirm: true })).deleted.id, note.id);
  assert.equal((await call('clear_notes', { track: 2 })).isError, true, 'clear_notes needs confirm');
  assert.equal(data(await call('clear_notes', { track: 2, confirm: true })).notesRemoved, 1);
  console.log('ok phase2 notes');

  // --- Phase 2: chop ---
  assert.deepEqual(data(await call('get_chops', { pad: 14 })).chops, []);
  assert.equal((await call('chop_sample', { pad: 14, slices: 4 })).isError, true, 'chop_sample needs confirm');
  const chops = data(await call('chop_sample', { pad: 14, slices: 4, durationSeconds: 2, confirm: true })).chops;
  assert.equal(chops.length, 4); assert.equal(chops[1].startSeconds, 0.5);
  const moved = data(await call('set_chop_point', { pad: 14, index: 2, startSeconds: 0.6 })).chop;
  assert.equal(moved.startSeconds, 0.6); assert.equal(moved.endSeconds, 1);
  assert.equal((await call('set_chop_point', { pad: 14, index: 9, startSeconds: 0 })).isError, true);
  console.log('ok phase2 chop');

  // --- Phase 2: tuner + key ---
  assert.equal(data(await call('get_tuner')).tuner.referenceHz, 440);
  assert.equal(data(await call('set_tuner_reference', { referenceHz: 442 })).tuner.referenceHz, 442);
  assert.equal((await call('set_tuner_reference', { referenceHz: 100 })).isError, true);
  assert.equal(data(await call('get_key')).key.root, 'C');
  const key = data(await call('set_key', { root: 'Eb', scale: 'dorian', lock: true })).key;
  assert.deepEqual(key, { root: 'Eb', scale: 'dorian', lock: true });
  assert.equal((await call('set_key', { root: 'H', scale: 'major' })).isError, true);
  assert.equal((await call('set_key', { root: 'C', scale: 'whole_tone' })).isError, true);
  console.log('ok phase2 tuner/key');

  // --- Phase 2: sample trim ---
  assert.equal(data(await call('get_sample_trim', { pad: 1 })).trim.applied, false);
  assert.equal((await call('apply_sample_trim', { pad: 1, confirm: true })).isError, true, 'apply before set must fail');
  const trim = data(await call('set_sample_trim', { pad: 1, startSeconds: 0.1, endSeconds: 1.2, fadeInMs: 5, fadeOutMs: 20 })).trim;
  assert.equal(trim.endSeconds, 1.2); assert.equal(trim.applied, false);
  assert.equal((await call('set_sample_trim', { pad: 1, startSeconds: 2, endSeconds: 1 })).isError, true);
  assert.equal((await call('apply_sample_trim', { pad: 1 })).isError, true, 'apply_sample_trim needs confirm');
  assert.equal(data(await call('apply_sample_trim', { pad: 1, confirm: true })).trim.applied, true);
  console.log('ok phase2 sample trim');
} finally {
  child.stdin.end(); child.kill();
}

// HTTP transport, no auth
const port = 47999;
const http = spawn(process.execPath, ['mcp-server/index.mjs', '--http'], {
  env: { ...process.env, MOCK: '1', MCP_HTTP_PORT: String(port) }, stdio: ['ignore', 'ignore', 'inherit'],
});
try {
  let health;
  for (let i = 0; i < 50 && !health; i++) {
    try { const r = await fetch(`http://127.0.0.1:${port}/health`); if (r.ok) health = await r.json(); } catch { await new Promise((r) => setTimeout(r, 100)); }
  }
  assert.equal(health.tools, EXPECTED.length);
  const ok = await fetch(`http://127.0.0.1:${port}/mcp`, {
    method: 'POST', headers: { 'Content-Type': 'application/json' },
    body: JSON.stringify({ jsonrpc: '2.0', id: 1, method: 'tools/list', params: {} }),
  });
  assert.equal((await ok.json()).result.tools.length, EXPECTED.length);
  console.log('ok HTTP transport, no auth');
} finally { http.kill(); }

console.log('MCP TEST PASS');
