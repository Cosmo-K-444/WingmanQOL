import { useEffect, useRef, useState } from 'react';
import { useStore } from './store';
import { sequences } from './mock';
import { metronomeClick } from './audio';
import Timeline from './components/Timeline';
import BottomTabs from './components/BottomTabs';
import { BrowserPanel, InspectorPanel, PadsPanel } from './components/Panels';

function Transport() {
  const s = useStore();
  const t = s.state.transport, m = s.state.metronome;
  return <header className="transport">
    <div className="brand"><strong>WingmanQOL</strong><span>Companion</span></div>
    <div className="row">
      <button className="play" onClick={s.play} aria-label="Play">▶</button>
      <button onClick={s.stop} aria-label="Stop">■</button>
    </div>
    <label className="inline">BPM
      <input type="number" min={30} max={300} value={t.bpm} onChange={(e) => s.setBpm(Number(e.target.value))} />
      <input type="range" min={60} max={180} value={Math.min(180, Math.max(60, t.bpm))} onChange={(e) => s.setBpm(Number(e.target.value))} aria-label="BPM slider" />
    </label>
    <label className="inline">Sequence
      <select value={t.sequence} onChange={(e) => s.selectSequence(Number(e.target.value))}>
        {sequences.map((q) => <option key={q.id} value={q.id}>{q.name} ({q.bars} bars)</option>)}
      </select></label>
    <div className="row wrap metronome">
      <button className={m.on ? 'toggle on' : 'toggle'} onClick={() => s.setMetronome({ on: !m.on })}>Metronome {m.on ? 'on' : 'off'}</button>
      <label className="inline">Click vol <input type="range" min={0} max={1} step={0.01} value={m.volume} onChange={(e) => s.setMetronome({ volume: Number(e.target.value) })} /></label>
      <label className="inline">Count-in
        <select value={m.countInBars} onChange={(e) => s.setMetronome({ countInBars: Number(e.target.value) })}>
          <option value={0}>Off</option><option value={1}>1 bar</option><option value={2}>2 bars</option>
        </select></label>
    </div>
    <div className="row wrap status">
      <span className={s.mode === 'connected' ? 'badge ok' : 'badge'}>{s.mode === 'connected' ? 'Unit connected' : 'Mock mode'}</span>
      <span className="badge">MCP: 34 tools</span>
      <span className="muted" aria-live="polite">{s.status}</span>
    </div>
    <form className="connect row wrap" onSubmit={(e) => { e.preventDefault(); void s.connect(); }}>
      <label className="inline">Unit <input value={s.unitUrl} onChange={(e) => s.setUnitUrl(e.target.value)} placeholder="http://wingman.local" /></label>
      <label className="inline">Token <input type="password" value={s.token} onChange={(e) => s.setToken(e.target.value)} autoComplete="off" placeholder="unit token" /></label>
      <button type="submit">Connect</button>
      <button type="button" onClick={s.useMock}>Use mock</button>
    </form>
    <nav className="row panel-toggles" aria-label="Panel toggles">
      <button className={s.showBrowser ? 'toggle on' : 'toggle'} onClick={() => s.togglePanel('showBrowser')}>Browser</button>
      <button className={s.showInspector ? 'toggle on' : 'toggle'} onClick={() => s.togglePanel('showInspector')}>Mixer</button>
      <button className={s.showBottom ? 'toggle on' : 'toggle'} onClick={() => s.togglePanel('showBottom')}>Bottom</button>
    </nav>
  </header>;
}

function usePlayhead() {
  const playing = useStore((s) => s.state.transport.playing);
  const bpm = useStore((s) => s.state.transport.bpm);
  const sequence = useStore((s) => s.state.transport.sequence);
  const metronome = useStore((s) => s.state.metronome);
  const mode = useStore((s) => s.mode);
  const lastBeat = useRef(-1);
  useEffect(() => {
    if (!playing) { lastBeat.current = -1; return; }
    const bars = sequences.find((q) => q.id === sequence)?.bars ?? 4;
    const total = bars * 4;
    let raf = 0; let prev = performance.now();
    const tick = (now: number) => {
      const dt = (now - prev) / 1000; prev = now;
      const cur = useStore.getState().playheadBeat;
      const next = (cur + dt * bpm / 60) % total;
      useStore.getState().setPlayhead(next);
      const beat = Math.floor(next);
      if (mode === 'mock' && metronome.on && beat !== lastBeat.current) { lastBeat.current = beat; metronomeClick(beat % 4, metronome.volume); }
      raf = requestAnimationFrame(tick);
    };
    raf = requestAnimationFrame(tick);
    return () => cancelAnimationFrame(raf);
  }, [playing, bpm, sequence, metronome, mode]);
}

export default function App() {
  usePlayhead();
  const showBrowser = useStore((s) => s.showBrowser);
  const showInspector = useStore((s) => s.showInspector);
  const showBottom = useStore((s) => s.showBottom);
  const [leftW, setLeftW] = useState(260);
  const [rightW, setRightW] = useState(320);
  const drag = (setter: (n: number) => void, invert = false) => (e: React.PointerEvent) => {
    e.preventDefault(); const startX = e.clientX; const start = invert ? rightW : leftW;
    const move = (ev: PointerEvent) => setter(Math.max(180, Math.min(520, start + (invert ? startX - ev.clientX : ev.clientX - startX))));
    const up = () => { window.removeEventListener('pointermove', move); window.removeEventListener('pointerup', up); };
    window.addEventListener('pointermove', move); window.addEventListener('pointerup', up);
  };
  const cols = [showBrowser ? `${leftW}px 6px` : '', 'minmax(0,1fr)', showInspector ? `6px ${rightW}px` : ''].filter(Boolean).join(' ');
  return <div className="app">
    <Transport />
    <main className="workspace" style={{ gridTemplateColumns: cols }}>
      {showBrowser && <><BrowserPanel /><div className="divider" role="separator" aria-label="Resize browser panel" onPointerDown={drag(setLeftW)} /></>}
      <div className="centre"><Timeline /><PadsPanel /></div>
      {showInspector && <><div className="divider" role="separator" aria-label="Resize mixer panel" onPointerDown={drag(setRightW, true)} /><InspectorPanel /></>}
    </main>
    {showBottom && <BottomTabs />}
    <footer className="muted">WingmanQOL Phase 1 companion · mock mode is the default · network-over-USB at wingman.local when a unit is connected · token auth on every unit request</footer>
  </div>;
}
