// MCP smoke test against mock state over stdio + HTTP.
// Run: npm run test:mcp   (from companion/)
import { spawn } from 'node:child_process';
import { createInterface } from 'node:readline';
import assert from 'node:assert';

const EXPECTED = ['get_state','get_project','get_tracks','get_pads','get_sequences','get_parameters','screenshot','play','stop','stop_all','trigger_pad','set_bpm','select_sequence','select_track','select_pad','set_parameter','set_track_volume','set_pad_volume','set_mute','set_solo','set_knob_fx','set_metronome','list_files','upload_sample','download_file','load_project','save_project','assign_sample_to_pad','get_routing','set_routing_preset','set_direction','set_buffer','start_job','job_status','cancel_job',
  // Phase 2
  'rename_track','set_track_pan','duplicate_track','clear_track','get_notes','add_note','delete_note','clear_notes','get_chops','chop_sample','set_chop_point','get_tuner','set_tuner_reference','get_key','set_key','get_sample_trim','set_sample_trim','apply_sample_trim',
  // Phase 3 + page sync
  'phase3_status', 'phase3_capture', 'phase3_confirm', 'phase3_confirm_all', 'capture_pad_bank', 'capture_buttons_plan', 'remote_tap', 'remote_control', 'pad_bank_hold', 'get_pad_bank', 'preview_automation_erase',
  'get_page','set_companion_page','set_mpc_page','get_track_view','set_track_selection','set_selection_loop','apply_selection_fades','set_rec_quantize','quantize_notes','humanize_notes','spread_notes','create_sequence','rename_sequence','duplicate_sequence','delete_sequence','set_song_chain','add_song_step','remove_song_step','move_song_step','update_song_step','clear_song','play_song','get_mutes','set_mutes','clear_mutes','get_metronome_schedule','get_automation','add_automation_point','erase_automation','clear_automation','undo_phase3','set_committed_popup','get_committed_popup','clear_selection_loop','get_midi_status','set_midi_settings','set_note_probability','update_song_step'];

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
  assert.deepEqual(list.result.tools.map((t) => t.name), EXPECTED, 'tool list must match v1 + Phase 2 + Phase 3 exactly');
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

  // --- Phase 3: page sync ---
  assert.equal(data(await call('get_page')).companionPage, 'tracks');
  const pageSet = data(await call('set_companion_page', { page: 'mixer' }));
  assert.equal(pageSet.companionPage, 'mixer'); assert.equal(pageSet.applied, false);
  assert.equal((await call('set_companion_page', { page: 'nope' })).isError, true);
  const mpcPage = data(await call('set_mpc_page', { page: 'chop' }));
  assert.equal(mpcPage.mpcPage, 'chop'); assert.equal(mpcPage.companionPage, 'chop');
  console.log('ok phase3 page sync');

  // --- Phase 3: F04 selection/loop/fades ---
  const view = data(await call('set_track_selection', { track: 1, startTick: 0, endTick: 384 })).trackView;
  assert.equal(view.endTick, 384);
  assert.equal(data(await call('set_selection_loop', { enabled: true, useSelection: true })).trackView.loop.enabled, true);
  assert.equal((await call('apply_selection_fades', { fadeInTicks: 24 })).isError, true, 'fades need confirm');
  const fades = data(await call('apply_selection_fades', { track: 1, fadeInTicks: 24, fadeOutTicks: 12, confirm: true }));
  assert.ok(fades.notesChanged >= 1); assert.equal(fades.fadeInTicks, 24);
  console.log('ok phase3 F04 track view');

  // --- Phase 3: F05 quantize/humanize/spread ---
  const q = data(await call('set_rec_quantize', { enabled: true, gridTicks: 24, strength: 1, seed: 7 })).quantize;
  assert.equal(q.recQuantizeEnabled, true); assert.equal(q.humanizeSeed, 7);
  assert.equal((await call('quantize_notes', { track: 1 })).isError, true, 'quantize needs confirm');
  const quant = data(await call('quantize_notes', { track: 1, confirm: true }));
  assert.ok(quant.notesConsidered >= 1);
  for (const m of quant.moves) assert.equal(m.toTick % 24, 0, 'quantized to 16th grid');
  const hum1 = data(await call('humanize_notes', { track: 1, seed: 42, humanizeTicks: 6, confirm: true }));
  // Deterministic: re-running from the same positions is checked in
  // the C++ tests; here the seed must be reported and offsets bounded.
  assert.equal(hum1.seed, 42);
  for (const m of hum1.moves) assert.ok(Math.abs(m.toTick - m.fromTick) <= 6);
  const spread = data(await call('spread_notes', { track: 1, startTick: 0, endTick: 384, confirm: true }));
  assert.ok(spread.notesConsidered >= 1);
  if (spread.moves.length > 1) assert.equal(spread.moves[0].toTick, 0);
  console.log('ok phase3 F05 quantize/humanize/spread');

  // --- Phase 3: F17 sequences/song + F18 mutes ---
  const created = data(await call('create_sequence', { name: 'Bridge', bars: 2 }));
  assert.ok(created.sequenceId >= 5);
  assert.equal(data(await call('rename_sequence', { sequence: created.sequenceId, name: 'Bridge 2' })).sequences
    .find((x) => x.id === created.sequenceId).name, 'Bridge 2');
  const dupSeq = data(await call('duplicate_sequence', { sequence: created.sequenceId }));
  assert.ok(dupSeq.sequenceId > created.sequenceId);
  const songStep = data(await call('add_song_step', { sequence: created.sequenceId, repeats: 2 }));
  assert.ok(songStep.songStepId >= 1);
  assert.equal(data(await call('move_song_step', { songStepId: songStep.songStepId, toIndex: 0 })).song.steps[0].id, songStep.songStepId);
  const songPlay = data(await call('play_song'));
  assert.equal(songPlay.song.playing, true);
  assert.ok(Array.isArray(songPlay.metronomeSchedule), 'song play carries click schedule');
  assert.equal(data(await call('remove_song_step', { songStepId: songStep.songStepId })).song.steps
    .some((x) => x.id === songStep.songStepId), false);
  assert.equal((await call('delete_sequence', { sequence: dupSeq.sequenceId })).isError, true, 'delete needs confirm');
  data(await call('delete_sequence', { sequence: dupSeq.sequenceId, confirm: true }));
  const mutes = data(await call('set_mutes', { mutes: { 1: true, 2: true } }));
  assert.equal(mutes.mutes['1'], true);
  assert.equal(data(await call('get_mutes')).mutes['2'], true);
  assert.equal(data(await call('clear_mutes')).mutes['1'], false);
  assert.equal((await call('clear_song')).isError, true, 'clear_song needs confirm');
  console.log('ok phase3 F17/F18 sequences/song/mutes');

  // --- Phase 3: F19 metronome schedule ---
  const sched = data(await call('get_metronome_schedule', { bars: 1, countInBars: 2, bpm: 120 }));
  assert.equal(sched.schedule.length, 12);
  assert.equal(sched.schedule[0].countIn, true);
  assert.equal(sched.schedule[0].sound, 'kick');
  assert.equal(sched.schedule[1].sound, 'snare');
  assert.equal(sched.schedule[8].countIn, false);
  assert.equal(sched.excludeFromRecordings, true);
  assert.match(sched.recordingNote, /out of/);
  console.log('ok phase3 F19 metronome schedule');

  // --- Phase 3: F23 automation erase ---
  const point = data(await call('add_automation_point', { track: 1, param: 'volume', tick: 96, value: 0.5 }));
  assert.ok(point.automationId >= 1);
  data(await call('add_automation_point', { track: 1, param: 'volume', tick: 480, value: 0.7 }));
  assert.equal(data(await call('get_automation', { track: 1, param: 'volume' })).points.length, 2);
  assert.equal((await call('erase_automation', { track: 1, param: 'volume', startTick: 0, endTick: 384 })).isError, true, 'erase needs confirm');
  const erased = data(await call('erase_automation', { track: 1, param: 'volume', startTick: 0, endTick: 384, confirm: true }));
  assert.equal(erased.pointsErased, 1); assert.equal(erased.pointsRemaining, 1);
  const autoFields = data(await call('get_automation', { track: 1 }));
  assert.equal(autoFields.thinningSupported, false);
  assert.equal(autoFields.countInGate, 'unknown');
  console.log('ok phase3 F23 automation');

  // --- 0.3.32 rebuild: note probability, song step update, shift strip ---
  assert.equal((await call('set_note_probability', { track: 1, probability: 0.5 })).isError, true, 'probability needs confirm');
  const prob = data(await call('set_note_probability', { track: 1, probability: 0, confirm: true }));
  assert.equal(prob.muted, true); assert.ok(prob.notesChanged >= 1);
  const probBad = await call('set_note_probability', { track: 1, probability: 1.5, confirm: true });
  assert.equal(probBad.isError, true);
  const songUpd = data(await call('add_song_step', { sequence: 1, repeats: 1, hold: true, tempoBpm: 120, mode: 'once' }));
  const upd = data(await call('update_song_step', { songStepId: songUpd.songStepId, repeats: 3, tempoBpm: 0, mode: 'loop' }));
  const updStep = upd.song.steps.find((x) => x.id === songUpd.songStepId);
  assert.equal(updStep.repeats, 3); assert.equal(updStep.tempoBpm, 0);
  assert.equal(updStep.mode, 'loop'); assert.equal(upd.song.selected, songUpd.songStepId);
  assert.equal((await call('update_song_step', { songStepId: 99999 })).isError, true);
  const soloMutes = data(await call('set_mutes', { solo: { 3: true } }));
  assert.equal(soloMutes.solo['3'], true);
  assert.equal(soloMutes.queueTiming, 'at-sequence-switch');
  // Shift one-tap strip: measured safe keys pass, refused keys fail.
  assert.equal(data(await call('remote_tap', { key: 'shift+minus' })).note, 55);
  assert.equal(data(await call('remote_tap', { key: 'shift+tap_tempo' })).note, 53);
  assert.equal((await call('remote_tap', { key: 'shift+erase' })).isError, true, 'shift+erase refused');
  assert.equal((await call('remote_tap', { key: 'shift+note_repeat' })).isError, true, 'shift+note_repeat refused');
  assert.equal((await call('remote_tap', { key: 'shift+sample_record' })).isError, true, 'shift+sample_record refused');
  console.log('ok 0.3.32 probability/song-step-update/shift-strip');

  // --- Phase 3: 11-button + CC 19 capture plan ---
  const btnPlan = data(await call('capture_buttons_plan'));
  assert.equal(btnPlan.unmeasuredNotes.length, 0);
  assert.equal(btnPlan.complete, true);
  assert.equal(btnPlan.measuredButtons.length, 11);
  assert.equal(btnPlan.mainVolumeCc, 19);
  assert.ok(btnPlan.remainingCaptureRoutes.length >= 4);
  assert.equal(btnPlan.protocol.length, 4);
  assert.equal(btnPlan.cc19Observed, true);
  for (const [key,note] of [['minus',55],['plus',54],['chop',75],['loop',74],['sixteen_levels',40],['sample_select',36],['note_repeat',11],['tap_tempo',53],['erase',9],['sample_record',73],['seq_record',80]]) assert.equal(data(await call('remote_tap',{key})).note, note);
  assert.equal(data(await call('remote_control',{key:'main_volume',value:0.5})).cc, 19);
  console.log('ok phase3 capture_buttons_plan');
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
