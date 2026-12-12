import { useState } from 'react';
import { useStore } from '../store';
import { MCP_TOOLS } from '../types';
import { fetchScreenshot } from '../api';

const HELPER_HEALTH = 'http://127.0.0.1:47821/health';
const MCP_ENDPOINT = 'http://127.0.0.1:47822/mcp';

function Mirror() {
  const state = useStore((s) => s.state); const mode = useStore((s) => s.mode);
  const unitUrl = useStore((s) => s.unitUrl); const token = useStore((s) => s.token);
  const command = useStore((s) => s.command); const note = useStore((s) => s.note);
  const [shot, setShot] = useState<string | null>(null);
  const tap = (key: string) => { command({ type: 'remote_tap', key }, (s) => s); note(`Remote tap: ${key}`); };
  return <div className="tab-body mirror">
    <div className="mirror-screen">
      {shot ? <img src={shot} alt="Unit screen mirror" /> : (
        <div className="mock-screen" role="img" aria-label="Mock unit screen">
          <strong>WingmanQOL</strong>
          <span>{state.transport.playing ? '▶ Playing' : '■ Stopped'} · {state.transport.bpm} BPM</span>
          <span>Sequence {state.transport.sequence} · {state.unit.firmware}</span>
          <span className="muted">{mode === 'mock' ? 'Mock screen — connect to a unit for live frames' : 'Press Refresh frame for a live screenshot'}</span>
        </div>)}
    </div>
    <div className="remote">
      <button onClick={() => {
        if (mode === 'mock') { note('Mock mode: no live frame to fetch.'); return; }
        fetchScreenshot(unitUrl, token).then(setShot).catch((e: Error) => note(e.message));
      }}>Refresh frame</button>
      <div className="dpad">
        <span /><button onClick={() => tap('up')}>↑</button><span />
        <button onClick={() => tap('left')}>←</button><button onClick={() => tap('enter')}>Enter</button><button onClick={() => tap('right')}>→</button>
        <span /><button onClick={() => tap('down')}>↓</button><span />
      </div>
      <div className="row wrap">
        {['back','play','stop','knob_left','knob_right','shift'].map((k) => <button key={k} onClick={() => tap(k)}>{k.replace('_', ' ')}</button>)}
      </div>
    </div>
  </div>;
}

function Audinaut() {
  const routing = useStore((s) => s.state.routing); const helperStatus = useStore((s) => s.helperStatus);
  const setHelperStatus = useStore((s) => s.setHelperStatus); const setRouting = useStore((s) => s.setRouting);
  const note = useStore((s) => s.note); const mode = useStore((s) => s.mode);
  const [code, setCode] = useState(''); const [paired, setPaired] = useState(false);
  const ready = routing.helperPresent && paired;
  const detect = async () => {
    setHelperStatus('Checking for the native helper on this computer…');
    try {
      const ctrl = new AbortController(); const t = window.setTimeout(() => ctrl.abort(), 1500);
      const r = await fetch(HELPER_HEALTH, { signal: ctrl.signal }); window.clearTimeout(t);
      if (!r.ok) throw new Error(String(r.status));
      setHelperStatus('Helper found on this computer. Enter the pairing code it shows.', true);
    } catch {
      setHelperStatus('Helper not found. Install it, then check again. Routing controls stay disabled until it answers and pairing succeeds.', false);
    }
  };
  return <div className="tab-body">
    <p className="muted">Audio routing runs in a small native helper on this computer. This panel is only its control surface — it never installs anything by itself.</p>
    <div className="row wrap">
      <button onClick={detect}>Check for helper</button>
      <span className={routing.helperPresent ? 'badge ok' : 'badge'}>{routing.helperPresent ? 'Helper present' : 'Helper not detected'}</span>
      {mode === 'mock' && <button onClick={() => { setHelperStatus('Simulated helper (mock mode only).', true); }}>Simulate helper (mock)</button>}
    </div>
    <p aria-live="polite">{helperStatus}</p>
    {!routing.helperPresent && <div className="callout">
      <strong>Helper missing?</strong>
      <ol>
        <li>Download the helper installer for your system (placeholder link until the first signed build).</li>
        <li>Run it yourself and approve the system prompt (UAC on Windows, Gatekeeper on Mac).</li>
        <li>Come back here, press “Check for helper”, then enter the pairing code.</li>
      </ol>
      <button disabled title="Placeholder until the first signed helper build">Download helper installer (placeholder)</button>
    </div>}
    <div className="row wrap">
      <label>Pairing code <input inputMode="numeric" maxLength={6} placeholder="6 digits" value={code}
        onChange={(e) => setCode(e.target.value.replace(/\D/g, ''))} /></label>
      <button disabled={!routing.helperPresent || code.length !== 6} onClick={() => { setPaired(true); note('Paired with the routing helper for this session.'); }}>Pair</button>
      {paired && <span className="badge ok">Paired</span>}
    </div>
    <div className="row wrap routing-controls">
      <label>Direction <select disabled={!ready} value={routing.direction} onChange={(e) => {
        if (e.target.value === 'both') { note('Refused: routing both ways at once can feed the output straight back into the input (feedback loop). Pick one direction.'); return; }
        setRouting({ direction: e.target.value });
      }}>
        <option value="mpc_to_pc">MPC → Computer</option>
        <option value="pc_to_mpc">Computer → MPC</option>
        <option value="both">Both ways (refused — feedback risk)</option>
      </select></label>
      <label>Buffer <select disabled={!ready} value={routing.buffer} onChange={(e) => setRouting({ buffer: Number(e.target.value) })}>
        {[64,128,256,512,1024].map((b) => <option key={b} value={b}>{b} samples</option>)}
      </select></label>
      <label>Preset <select disabled={!ready} value={routing.preset} onChange={(e) => setRouting({ preset: e.target.value })}>
        {['MPC → Scarlett','PC → Sample','MPC → Computer (monitor)'].map((p) => <option key={p}>{p}</option>)}
      </select></label>
    </div>
    {!ready && <p className="muted">Direction, buffer and preset unlock after the helper answers and pairing succeeds.</p>}
  </div>;
}

function Mcp() {
  const mode = useStore((s) => s.mode); const note = useStore((s) => s.note);
  return <div className="tab-body">
    <div className="row wrap">
      <span className="badge ok">MCP server: companion-only v1</span>
      <span className="muted">{mode === 'mock' ? 'Mock state is served when the server runs with MOCK=1.' : 'Server talks to the connected unit over the USB link.'}</span>
    </div>
    <div className="row wrap">
      <code>{MCP_ENDPOINT}</code>
      <button onClick={() => { void navigator.clipboard?.writeText(MCP_ENDPOINT); note('MCP endpoint copied.'); }}>Copy endpoint</button>
      <span className="muted">Token auth: set MCP_TOKEN on the server and send it as a Bearer token. Never share the token.</span>
    </div>
    <p className="muted">{MCP_TOOLS.length} tools. Destructive calls (load/save project, overwriting upload) need <code>confirm: true</code>. Routing refuses loopback combinations.</p>
    <ul className="tool-list">{MCP_TOOLS.map((t) => <li key={t}><code>{t}</code></li>)}</ul>
  </div>;
}

export default function BottomTabs() {
  const tab = useStore((s) => s.bottomTab); const setTab = useStore((s) => s.setBottomTab);
  return <section className="panel bottom-panel" aria-label="Bottom panels">
    <div className="tabs" role="tablist">
      {([['mirror','Screen Mirror'],['audinaut','Audinaut Routing'],['mcp','MCP']] as const).map(([id, label]) => (
        <button key={id} role="tab" aria-selected={tab === id} className={tab === id ? 'tab active' : 'tab'} onClick={() => setTab(id)}>{label}</button>))}
    </div>
    {tab === 'mirror' && <Mirror />}{tab === 'audinaut' && <Audinaut />}{tab === 'mcp' && <Mcp />}
  </section>;
}
