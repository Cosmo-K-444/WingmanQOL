// MCP smoke test against mock state over stdio + HTTP.
// Run: npm run test:mcp   (from companion/)
import { spawn } from 'node:child_process';
import { createInterface } from 'node:readline';
import assert from 'node:assert';

const EXPECTED = ['get_state','get_project','get_tracks','get_pads','get_sequences','get_parameters','screenshot','play','stop','trigger_pad','set_bpm','select_sequence','select_track','select_pad','set_parameter','set_track_volume','set_pad_volume','set_mute','set_solo','set_knob_fx','set_metronome','list_files','upload_sample','download_file','load_project','save_project','assign_sample_to_pad','get_routing','set_routing_preset','set_direction','set_buffer','start_job','job_status','cancel_job'];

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
  assert.deepEqual(list.result.tools.map((t) => t.name), EXPECTED, 'tool list must match v1 exactly');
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
} finally {
  child.stdin.end(); child.kill();
}

// HTTP transport + token auth
const port = 47999;
const http = spawn(process.execPath, ['mcp-server/index.mjs', '--http'], {
  env: { ...process.env, MOCK: '1', MCP_HTTP_PORT: String(port), MCP_TOKEN: 'test-token' }, stdio: ['ignore', 'ignore', 'inherit'],
});
try {
  let health;
  for (let i = 0; i < 50 && !health; i++) {
    try { const r = await fetch(`http://127.0.0.1:${port}/health`); if (r.ok) health = await r.json(); } catch { await new Promise((r) => setTimeout(r, 100)); }
  }
  assert.equal(health.tools, EXPECTED.length);
  const noAuth = await fetch(`http://127.0.0.1:${port}/mcp`, { method: 'POST', body: '{}' });
  assert.equal(noAuth.status, 401);
  const ok = await fetch(`http://127.0.0.1:${port}/mcp`, {
    method: 'POST', headers: { Authorization: 'Bearer test-token', 'Content-Type': 'application/json' },
    body: JSON.stringify({ jsonrpc: '2.0', id: 1, method: 'tools/list', params: {} }),
  });
  assert.equal((await ok.json()).result.tools.length, EXPECTED.length);
  console.log('ok HTTP transport + token auth');
} finally { http.kill(); }

console.log('MCP TEST PASS');
