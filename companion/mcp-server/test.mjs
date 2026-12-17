// MCP smoke test: protocol + guards against a local stub unit.
// Run: npm run test:mcp   (from companion/)
// Mock mode was removed with 0.3.34; the test starts a tiny stub
// HTTP "unit" so the full stdio/HTTP flow is exercised without
// hardware.
import { spawn } from 'node:child_process';
import { createInterface } from 'node:readline';
import { createServer } from 'node:http';
import assert from 'node:assert';

const EXPECTED = ['get_state','get_project','get_tracks','get_pads','get_sequences','get_parameters','screenshot','play','stop','stop_all','trigger_pad','set_bpm','select_sequence','select_track','select_pad','set_parameter','set_track_volume','set_pad_volume','set_mute','set_solo','set_knob_fx','set_metronome','list_files','upload_sample','download_file','load_project','save_project','assign_sample_to_pad','get_routing','set_routing_preset','set_direction','set_buffer','start_job','job_status','cancel_job',
  // Phase 2
  'rename_track','set_track_pan','duplicate_track','clear_track','get_notes','add_note','delete_note','clear_notes','get_chops','chop_sample','set_chop_point','get_tuner','set_tuner_reference','get_key','set_key','get_sample_trim','set_sample_trim','apply_sample_trim',
  // Phase 3 + page sync
  'phase3_status', 'remote_tap', 'remote_control', 'pad_bank_hold', 'get_pad_bank', 'preview_automation_erase',
  'get_page','set_companion_page','set_mpc_page','get_track_view','set_track_selection','set_selection_loop','apply_selection_fades','set_rec_quantize','quantize_notes','humanize_notes','spread_notes','create_sequence','rename_sequence','duplicate_sequence','delete_sequence','set_song_chain','add_song_step','remove_song_step','move_song_step','update_song_step','clear_song','play_song','get_mutes','set_mutes','clear_mutes','get_metronome_schedule','get_automation','add_automation_point','erase_automation','clear_automation','undo_phase3','set_committed_popup','get_committed_popup','clear_selection_loop','get_midi_status','set_midi_settings','set_note_probability','update_song_step'];

// ---- stub unit ----------------------------------------------------
const STUB_STATE = {
  transport: { bpm: 92, playing: false, sequence: 1, bars: 4 },
  pads: Array.from({ length: 16 }, (_, i) => ({ id: i + 1, name: `Pad ${i + 1}`, volume: 1, sample: { name: '' } })),
  tracks: Array.from({ length: 16 }, (_, i) => ({ id: i + 1, name: `Track ${i + 1}`, volume: 1, pan: 0, mute: false, solo: false })),
  sequences: [{ id: 1, name: 'Sequence 1', bars: 4 }],
  routing: { direction: 'mpc_to_pc', buffer: 256, preset: 'default' },
  midi: { backend: { available: true, detail: 'stub' }, ready: true },
};
const stub = createServer((req, res) => {
  const send = (code, body) => {
    res.writeHead(code, { 'Content-Type': 'application/json' });
    res.end(JSON.stringify(body));
  };
  if (req.method === 'POST' && req.url === '/api/command') {
    let raw = '';
    req.on('data', (c) => { raw += c; });
    req.on('end', () => {
      let cmd = {};
      try { cmd = JSON.parse(raw || '{}'); } catch { /* stub is lenient */ }
      send(200, { ok: true, command: cmd.command ?? cmd.type ?? '', applied: true,
        modelUpdated: false, reason: 'stub unit', state: STUB_STATE });
    });
    return;
  }
  if (req.method === 'GET' && (req.url === '/api/state' || req.url.startsWith('/api/state?'))) {
    send(200, STUB_STATE); return;
  }
  send(404, { error: 'stub: no such route' });
});
await new Promise((r) => stub.listen(0, '127.0.0.1', r));
const stubPort = stub.address().port;
const stubUrl = `http://127.0.0.1:${stubPort}`;

// ---- stdio transport ----------------------------------------------
const child = spawn(process.execPath, ['mcp-server/index.mjs'],
  { env: { ...process.env, UNIT_URL: stubUrl }, stdio: ['pipe', 'pipe', 'inherit'] });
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
  console.log('ok get_state (stub unit envelope)');

  const trig = data(await call('trigger_pad', { pad: 1, velocity: 0.9 }));
  assert.equal(trig.command, 'trigger_pad'); assert.equal(trig.applied, true);
  console.log('ok trigger_pad envelope round-trip');

  // Guards run before any unit traffic.
  const refused = await call('load_project', { path: '/Projects/Midnight Loop.wmqol' });
  assert.equal(refused.isError, true); assert.match(refused.content[0].text, /confirm:true/);
  // 0.3.34 item 31: save_project needs no confirm; it passes the guard.
  const saved = await call('save_project', {});
  assert.equal(saved.isError, false);
  console.log('ok destructive tools refused without confirm; save_project ungated');

  const loop = await call('set_direction', { direction: 'loopback' });
  assert.equal(loop.isError, true); assert.match(loop.content[0].text, /feedback/);
  console.log('ok routing loopback guard');
} finally {
  child.stdin.end(); child.kill();
}

// ---- HTTP transport ------------------------------------------------
const port = 47999;
const http = spawn(process.execPath, ['mcp-server/index.mjs', '--http'], {
  env: { ...process.env, UNIT_URL: stubUrl, MCP_HTTP_PORT: String(port) },
  stdio: ['ignore', 'ignore', 'inherit'],
});
try {
  let health;
  for (let i = 0; i < 50 && !health; i++) {
    try { const r = await fetch(`http://127.0.0.1:${port}/health`); if (r.ok) health = await r.json(); } catch { await new Promise((r) => setTimeout(r, 100)); }
  }
  assert.equal(health.tools, EXPECTED.length);
  assert.equal(health.mode, 'unit');
  const ok = await fetch(`http://127.0.0.1:${port}/mcp`, {
    method: 'POST', headers: { 'Content-Type': 'application/json' },
    body: JSON.stringify({ jsonrpc: '2.0', id: 1, method: 'tools/list', params: {} }),
  });
  assert.equal((await ok.json()).result.tools.length, EXPECTED.length);
  console.log('ok HTTP transport, no auth');
} finally { http.kill(); }

stub.close();
console.log('MCP TEST PASS');
