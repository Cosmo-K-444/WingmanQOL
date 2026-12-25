// MCP smoke test: protocol + guards against a local stub unit.
// Run: npm run test:mcp   (from companion/)
// Mock mode was removed with 0.3.34; the test starts a tiny stub
// HTTPS "unit" so the full stdio/HTTP flow is exercised without
// hardware. 0.3.35: the unit service binds HTTPS only, so the stub
// speaks HTTPS with a TEST-ONLY self-signed certificate (never the
// unit certificate; generated locally for this test, marked below).
import { spawn, spawnSync } from 'node:child_process';
import { createInterface } from 'node:readline';
import { createServer } from 'node:https';
import assert from 'node:assert';

// ---- TEST ONLY: self-signed cert + key for the stub unit -----------
// Generated 18 Dec 2026 for this test (CN/SAN 127.0.0.1, 10-year
// validity). TEST-ONLY handling: the spawned MCP server sets
// NODE_TLS_REJECT_UNAUTHORIZED=0 below so it accepts this cert.
// This key pair is never used by the unit, never shipped to the
// unit, and must never be copied into mod/ or the card package.
const TEST_ONLY_CERT = `-----BEGIN CERTIFICATE-----
MIIDGjCCAgKgAwIBAgIUHhHMes6fTBSdei4m3BQinyXdihYwDQYJKoZIhvcNAQEL
BQAwFDESMBAGA1UEAwwJMTI3LjAuMC4xMB4XDTI2MTIxNzE4MDYwNloXDTM2MTIx
NDE4MDYwNlowFDESMBAGA1UEAwwJMTI3LjAuMC4xMIIBIjANBgkqhkiG9w0BAQEF
AAOCAQ8AMIIBCgKCAQEA8ABkKcYqzgbXVxP7DmTN2rXRjjK55PvqjBVLccSxhzEu
5eYZ0FHu+SxCLlIFTIiRN4AzGWYrdqy0J6TjfWgygv1CEygwsXlkSeYL4xptqk+0
bqgLn7KNtG6cln3ITKqeWlmCn1JdD/wpvEmjtZKj01/UjJP4CouCqVLUPzcA8Gc4
rVaRFjhvWHbf8suVkov1u2SV1F3HOYF5gBFTwmN52M3HqQ6K/SHzSZYfCxZSMzfn
OXzLnRY+Ibeh8M9zMYmoON7ZDIXhhNCgYtOPMZDaVXxADhbII2SuUb/5imLTye5x
I80SDAEurGdh1iiKir3NO4kBw3hwyXRV12roY1fnSwIDAQABo2QwYjAdBgNVHQ4E
FgQUT4j/pXQLg2Uai7nTRnHEx31AlOQwHwYDVR0jBBgwFoAUT4j/pXQLg2Uai7nT
RnHEx31AlOQwDwYDVR0TAQH/BAUwAwEB/zAPBgNVHREECDAGhwR/AAABMA0GCSqG
SIb3DQEBCwUAA4IBAQDFaM6rIYUyEfNflRWLgV9Cn/XsRjYsKs+vFi8C2oF1mKCU
IwME509fJd9Lqvo/BK16AkhpUArLFHdLDv0bMp7dsUmZiTcR5s9K21mHmWpD8OMJ
LCMBf9ZbRMtZdu2cQ6+/BTXnZs3c9lEiI5LUaSLHQp56F5rpcWZyVua0gzjzuKx4
fLxZxy0fk0QeCHAMAEcm+g1HsXfc64DYvNMMLmgIp7uVBP3xAAHCm50DfA2pC2LV
FV/HNkC8xP1n2UjrCafZmRlLuybxm3F6nAJgennddBg2KUELEYUzYO56/PH2ETeS
/dgIx6ksTM0gWMuM7bTC6OPURuIB42uwkVPOBtjl
-----END CERTIFICATE-----`;
const TEST_ONLY_KEY = `-----BEGIN PRIVATE KEY-----
MIIEvQIBADANBgkqhkiG9w0BAQEFAASCBKcwggSjAgEAAoIBAQDwAGQpxirOBtdX
E/sOZM3atdGOMrnk++qMFUtxxLGHMS7l5hnQUe75LEIuUgVMiJE3gDMZZit2rLQn
pON9aDKC/UITKDCxeWRJ5gvjGm2qT7RuqAufso20bpyWfchMqp5aWYKfUl0P/Cm8
SaO1kqPTX9SMk/gKi4KpUtQ/NwDwZzitVpEWOG9Ydt/yy5WSi/W7ZJXUXcc5gXmA
EVPCY3nYzcepDor9IfNJlh8LFlIzN+c5fMudFj4ht6Hwz3Mxiag43tkMheGE0KBi
048xkNpVfEAOFsgjZK5Rv/mKYtPJ7nEjzRIMAS6sZ2HWKIqKvc07iQHDeHDJdFXX
auhjV+dLAgMBAAECggEAGNn5hTKDaS0KgaD3MfuHLgVTYIA+gTMCtk8C2RIkeIVu
apjZMG841G1cTFPq6jdeo3AaGnWwEiGk+qaXddC4dkQyN4NFs4Ld5cxf4RFyAfIv
PUwXqV7W+d7Vm7xaOsdqDpyj1XU1ChGIOCUp7K8gA/mxgShV8AWX2d+n9wRuNkuj
8TSBbP//RhrR9EHwyrUDFm/1bjanatXukks1y7HCbjVaw4aAwIxVPnJSUJSCZ9ZV
6gyqek/3O0BKXLLLvHsZMXdBXTlGjHiB+YZ/EcIYrtnZbNouw6V++Yc3xhFyrhIi
HVLoWhjjXRQ7EeZWJWVfY1Va8gtEHNw5ayc30aj8rQKBgQD6aCGP/qV0xQoujbUP
n7Q7BvHgLJm+7orepzTH+hN8xVMtfxV0SA7KLxYCM6RjhR3prKLS9eum4eXyGFnW
OljfSsLE7MKzcvgwS1RbZTIovV/eHEMioq79FfdELqInv4FuaXcQHuEZZyxBervB
vkP3HT42/ZIhh6MMmQnZTKBr3QKBgQD1XMLg6D1uBPnYzplhAu09WCR5tKoCt2S6
/eod7zKD6ixVKLlukGqrM83qGB3XGioyJdZZSiRAZqLUZN/AY++HWeUSNqlqugDi
2Kmmjp22q4ZbcTdIgenScS/3SFQ+lZvJlyuWNkmxpKMed0zRaOwPRLYBU1F1SMIx
Pk4I3NShRwKBgAd5PCc0DnQhvWAOUq0YsyRf3LA4JI6SSArFKsodKJ+8s/LTrCxA
SlC2fw2pxOpDetUSlfl95X6hl19WYrgGHcjsTkvaVSVN9SJb3TStHIYiwM28QjSy
bk6XbT3XtndBO/ezph4RDd7YOXXq19e8egLSGJ1DjCz8A13I44ZcxxzxAoGBAL7C
/Pyxczk7gyjOD6+9/8cG5Wz+SoPMI/PCACh/1S18fjVDcVAF1fj/UOPlFiYrwIy2
oD1RiHfNlGE/gDrrN8pq2M9dUkCZFqFHxDargPEJ0G79yfaEks87kwhV4rG5zaJg
9tFVqdwEXZINPNs/EPEaActsBNQD2n9Aqpj3YBV3AoGAGlEvWKqMv7WL4i9+y0ig
jTj3biOA1BbEqGj4bs/qrX9XkCH+VfSxVtCV7UERtBAjcl+itvbTxW/iNVRgMRYt
yTogwBrRGoY+U+Xi4oO7dDezrGTb80FQf3WocfDZ1JqsDnrkp6NAQ290+otRvMOH
/jFy7bbZLJ4b3SQAHeyTUIU=
-----END PRIVATE KEY-----`;

const EXPECTED = ['get_state','get_project','get_tracks','get_pads','get_sequences','get_parameters','screenshot','play','stop','stop_all','trigger_pad','set_bpm','select_sequence','select_track','select_pad','set_parameter','set_track_volume','set_pad_volume','set_mute','set_solo','set_knob_fx','set_metronome','list_files','upload_sample','download_file','load_project','save_project','assign_sample_to_pad','get_routing','set_routing_preset','set_direction','set_buffer','start_job','job_status','cancel_job',
  // Phase 2
  'rename_track','set_track_pan','duplicate_track','clear_track','get_notes','add_note','delete_note','clear_notes','get_chops','chop_sample','set_chop_point','get_tuner','set_tuner_reference','get_key','set_key','get_sample_trim','set_sample_trim','apply_sample_trim',
  // Phase 3 + page sync
  'phase3_status', 'remote_tap', 'remote_control', 'pad_bank_hold', 'get_pad_bank', 'preview_automation_erase',
  'get_page','set_companion_page','set_mpc_page','get_track_view','set_track_selection','set_selection_loop','apply_selection_fades','set_rec_quantize','quantize_notes','humanize_notes','spread_notes','create_sequence','rename_sequence','duplicate_sequence','delete_sequence','set_song_chain','add_song_step','remove_song_step','move_song_step','update_song_step','clear_song','play_song','get_mutes','set_mutes','clear_mutes','get_metronome_schedule','get_automation','add_automation_point','erase_automation','clear_automation','undo_phase3','set_committed_popup','get_committed_popup','clear_selection_loop','get_midi_status','set_midi_settings','set_note_probability','update_song_step',
  // 0.3.36
  'explode_track','set_track_meta','set_sequence_extra','capture_sequence_state','recall_sequence_state','set_chop_128','chop_extract','chop_assign_all','chop_remap','start_sample_job','start_stem_job','cancel_sample_job','set_sample_select','match_key_apply','load_kit','load_keygroup','load_sxq','load_pad_bank','set_mixer_extra','set_part_volume','set_mute_group_active','set_pad_eq','set_pad_fx','print_pad_fx','print_knob_fx','remove_pad_fx','set_sample_record','set_keys_scale','play_scale_note','stop_scale_note','set_midi_learn_slot','clear_midi_learn_slot','set_midi_out_channel','set_fader_function','sample_record_action','set_seq_record','toggle_overdub_new_track','finish_overdub_pass','tracks_full_choice','trash_file','list_trash','restore_trash','rename_file','move_file','copy_file','mkdir_file','list_snapshots','restore_snapshot','scan_expansions','inspect_kit','unpack_xpn','debug_blackbox'];

// ---- stub unit ----------------------------------------------------
const STUB_STATE = {
  transport: { bpm: 92, playing: false, sequence: 1, bars: 4 },
  pads: Array.from({ length: 16 }, (_, i) => ({ id: i + 1, name: `Pad ${i + 1}`, volume: 1, sample: { name: '' } })),
  tracks: Array.from({ length: 16 }, (_, i) => ({ id: i + 1, name: `Track ${i + 1}`, volume: 1, pan: 0, mute: false, solo: false })),
  sequences: [{ id: 1, name: 'Sequence 1', bars: 4 }],
  routing: { direction: 'mpc_to_pc', buffer: 256, preset: 'default' },
  midi: { backend: { available: true, detail: 'stub' }, ready: true },
};
const stub = createServer({ cert: TEST_ONLY_CERT, key: TEST_ONLY_KEY }, (req, res) => {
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
  if (req.method === 'GET' && req.url === '/api/debug/blackbox') {
    send(200, { ok: true, buildFingerprint: 'WingmanQOL-0.3.36-fw-1.4.0.8', secretsIncluded: false }); return;
  }
  send(404, { error: 'stub: no such route' });
});
await new Promise((r) => stub.listen(0, '127.0.0.1', r));
const stubPort = stub.address().port;
const stubUrl = `https://127.0.0.1:${stubPort}`;

// ---- https-only guard: http:// UNIT_URL is refused --------------
// 0.3.35: the unit binds HTTPS only; index.mjs must exit 1 on a
// plain http:// UNIT_URL instead of trying a removed port.
{
  const bad = spawnSync(process.execPath, ['mcp-server/index.mjs'],
    { env: { ...process.env, UNIT_URL: 'http://127.0.0.1:1' },
      encoding: 'utf8' });
  assert.equal(bad.status, 1, 'http:// UNIT_URL must be refused');
  assert.match(bad.stderr, /https/, 'refusal must mention https');
  console.log('ok http:// UNIT_URL refused (https only)');
}

// ---- stdio transport ----------------------------------------------
// TEST-ONLY: NODE_TLS_REJECT_UNAUTHORIZED=0 lets the MCP server
// accept the test-only self-signed stub certificate (never set on a
// real unit; the unit cert is also self-signed, so real use needs
// the same env -- see README).
const child = spawn(process.execPath, ['mcp-server/index.mjs'],
  { env: { ...process.env, UNIT_URL: stubUrl,
           NODE_TLS_REJECT_UNAUTHORIZED: '0' },
    stdio: ['pipe', 'pipe', 'inherit'] });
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

  const refusedTrash = await call('trash_file', { path: 'Projects/demo' });
  assert.equal(refusedTrash.isError, true); assert.match(refusedTrash.content[0].text, /confirm:true/);
  const bb = data(await call('debug_blackbox'));
  assert.equal(bb.secretsIncluded, false);
  console.log('ok 0.3.36 MCP guards and debug_blackbox');

  const loop = await call('set_direction', { direction: 'loopback' });
  assert.equal(loop.isError, true); assert.match(loop.content[0].text, /feedback/);
  console.log('ok routing loopback guard');
} finally {
  child.stdin.end(); child.kill();
}

// ---- HTTP transport ------------------------------------------------
const port = 47999;
const http = spawn(process.execPath, ['mcp-server/index.mjs', '--http'], {
  env: { ...process.env, UNIT_URL: stubUrl, MCP_HTTP_PORT: String(port),
         NODE_TLS_REJECT_UNAUTHORIZED: '0' },  // TEST-ONLY, see above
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
