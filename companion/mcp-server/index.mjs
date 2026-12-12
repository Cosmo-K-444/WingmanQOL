#!/usr/bin/env node
// WingmanQOL MCP server (companion-only v1).
// Minimal MCP JSON-RPC implementation: initialize, ping, tools/list, tools/call
// over stdio (newline-delimited) and HTTP POST /mcp. No external dependencies,
// so it runs anywhere Node 18+ runs, including offline.
// Modes: MOCK=1 (or no UNIT_URL) serves in-memory mock state.
//        UNIT_URL=http://wingman.local + WINGMAN_TOKEN=<unit token> proxies the unit API.
// HTTP auth: set MCP_TOKEN and send "Authorization: Bearer <token>".
import { createServer } from 'node:http';
import { createInterface } from 'node:readline';
import { createMock, clone } from './mock-state.mjs';

const UNIT_URL = (process.env.UNIT_URL || '').replace(/\/+$/, '');
const UNIT_TOKEN = process.env.WINGMAN_TOKEN || '';
const MCP_TOKEN = process.env.MCP_TOKEN || '';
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
  ['assign_sample_to_pad', 'Assign a sample file to a pad (1-16).', obj({ pad: int, path: str }, ['pad', 'path'])],
  ['get_routing', 'Current Audinaut routing direction, buffer, preset, helper presence.', obj()],
  ['set_routing_preset', 'Apply a routing preset by name. Loopback presets are refused.', obj({ preset: str }, ['preset'])],
  ['set_direction', 'Set routing direction: mpc_to_pc or pc_to_mpc. Both-ways/loopback is refused (feedback).', obj({ direction: str }, ['direction'])],
  ['set_buffer', 'Set routing buffer size in samples (64/128/256/512/1024).', obj({ buffer: int }, ['buffer'])],
  ['start_job', 'Start a background job (e.g. stem_separation, warp).', obj({ type: str, params: { type: 'object' } }, ['type'])],
  ['job_status', 'Status and progress of a job.', obj({ id: str }, ['id'])],
  ['cancel_job', 'Cancel a running job.', obj({ id: str }, ['id'])],
].map(([name, description, inputSchema]) => ({ name, description, inputSchema }));

class ToolError extends Error {}
const fail = (msg) => { throw new ToolError(msg); };
const clamp01 = (v, label) => { if (typeof v !== 'number' || Number.isNaN(v)) fail(`${label} must be a number`); return Math.max(0, Math.min(1, v)); };
const needPad = (id) => { const p = mock.state.pads.find((x) => x.id === id); if (!p) fail(`pad must be 1-16, got ${id}`); return p; };
const needTrack = (id) => { const t = mock.state.tracks.find((x) => x.id === id); if (!t) fail(`unknown track ${id}`); return t; };
const needConfirm = (args, what) => { if (args.confirm !== true) fail(`Refused: ${what} is destructive and needs confirm:true in the tool call.`); };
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
  const r = await fetch(`${UNIT_URL}${path}`, { ...opts, headers: { Authorization: `Bearer ${UNIT_TOKEN}`, 'Content-Type': 'application/json', ...(opts.headers || {}) } });
  if (!r.ok) fail(`Unit request ${path} failed (${r.status})`);
  return r;
}
async function unitCommand(cmd) {
  const r = await unit('/api/command', { method: 'POST', body: JSON.stringify(cmd) });
  const body = await r.json().catch(() => ({}));
  if (body && body.state) return body.state;
  const s = await unit('/api/state'); return s.json();
}

async function callTool(name, args = {}) {
  rateLimit(name);
  // Guards run before any unit traffic, in both modes.
  if (name === 'load_project') needConfirm(args, 'load_project (replaces the current project)');
  if (name === 'save_project') needConfirm(args, 'save_project (overwrites the saved project)');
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
    default: fail(`unknown tool ${name}`);
  }
}

async function callUnitTool(name, args) {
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
      const r = await fetch(`${UNIT_URL}/api/upload?path=${encodeURIComponent(args.path)}`, { method: 'POST', headers: { Authorization: `Bearer ${UNIT_TOKEN}` }, body: fd });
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
    if (MCP_TOKEN && req.headers.authorization !== `Bearer ${MCP_TOKEN}`) return send(401, { error: 'unauthorized' });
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
