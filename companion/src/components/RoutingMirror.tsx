import { useState } from 'react';
import { useStore } from '../store';
import { fetchScreenshot } from '../api';
import Knob from './Knob';
import { useDoubleTap } from './doubleTap';

const HELPER_HEALTH = 'http://127.0.0.1:47821/health';

/** Screen contents shared by the full Mirror page and the compact
 *  inspector mirror: a fetched frame when there is one, otherwise the
 *  placeholder mock screen. `liveHint` is the placeholder line shown in
 *  live mode (each surface points at its own way to get a frame). */
function ScreenContent({ shot, liveHint }: { shot: string | null; liveHint: string }) {
  const state = useStore((s) => s.state); const mode = useStore((s) => s.mode);
  if (shot) return <img src={shot} alt="Unit screen mirror" />;
  return (
    <div className="mock-screen" role="img" aria-label="Mock unit screen">
      <strong>WingmanQOL</strong>
      <span>{state.transport.playing ? '▶ Playing' : '■ Stopped'} · {state.transport.bpm} BPM</span>
      <span>Sequence {state.transport.sequence} · {state.unit.firmware}</span>
      <span className="muted">{mode === 'mock' ? 'Mock screen — connect to a unit for live frames' : liveHint}</span>
    </div>);
}

/**
 * Compact mirror for the right inspector: fits the inspector width.
 * Layout mirrors the unit face: B1–B3 buttons on the top row, the
 * screen, then K1–K3 and the encoder below. Every button sends a
 * remote_tap command through the store, same as the full Mirror page.
 */
export function CompactMirror() {
  const remoteTap = useStore((s) => s.remoteTap);
  const [vals, setVals] = useState<Record<string, number>>({ k1: 0.5, k2: 0.5, k3: 0.5, encoder: 0 });
  const b1 = useDoubleTap(() => remoteTap('b1'));
  const b2 = useDoubleTap(() => remoteTap('b2'));
  const b3 = useDoubleTap(() => remoteTap('b3'));
  const encPush = useDoubleTap(() => remoteTap('encoder_push'));
  const turn = (key: string) => (v: number) => {
    setVals((s) => ({ ...s, [key]: v }));
    remoteTap(`${key}_turn`);
  };
  return <div className="compact-mirror">
    <div className="compact-mirror-row compact-mirror-row-top">
      <button onClick={b1} aria-label="Remote B1">B1</button>
      <button onClick={b2} aria-label="Remote B2">B2</button>
      <button onClick={b3} aria-label="Remote B3">B3</button>
    </div>
    <div className="compact-mirror-screen">
      <ScreenContent shot={null} liveHint="Open the Mirror page for a live frame" />
    </div>
    <div className="compact-mirror-row compact-mirror-row-bottom compact-mirror-knobs">
      {(['k1', 'k2', 'k3'] as const).map((k) => (
        <Knob key={k} label={k.toUpperCase()} size="small" value={vals[k]} min={0} max={1}
          step={0.01} defaultValue={0.5} format={() => ''}
          ariaLabel={`Remote ${k.toUpperCase()} knob`} onChange={turn(k)} />))}
      <span className="encoder-knob">
        <Knob label="Encoder" size="small" value={vals.encoder} min={0} max={1}
          step={0.01} defaultValue={0} format={() => ''}
          ariaLabel="Remote encoder knob" onChange={turn('encoder')} />
        <button onClick={encPush} aria-label="Push encoder">Push</button>
      </span>
    </div>
  </div>;
}

export function MirrorPanel() {
  const mode = useStore((s) => s.mode);
  const unitUrl = useStore((s) => s.unitUrl);
  const command = useStore((s) => s.command); const note = useStore((s) => s.note);
  const [shot, setShot] = useState<string | null>(null);
  const tap = (key: string) => { command({ type: 'remote_tap', key }, (s) => s); note(`Remote tap: ${key}`); };
  return <section className="panel" aria-label="Mirror">
    <div className="panel-head"><h2>Mirror</h2>
      <span className="muted">screen mirror + remote control (placeholder frame until the screen source is pinned)</span></div>
    <div className="mirror">
    <div className="mirror-screen">
      <ScreenContent shot={shot} liveHint="Press Refresh frame for a live screenshot" />
    </div>
    <div className="remote">
      <button onClick={() => {
        if (mode === 'mock') { note('Mock mode: no live frame to fetch.'); return; }
        fetchScreenshot(unitUrl).then(setShot).catch((e: Error) => note(e.message));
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
    </div>
  </section>;
}

export function RoutingPanel() {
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
  return <section className="panel" aria-label="Routing">
    <div className="panel-head"><h2>Routing</h2>
      <span className="muted">audio routing control surface (native helper on this computer)</span></div>
    <div className="routing-body">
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
    </div>
  </section>;
}
