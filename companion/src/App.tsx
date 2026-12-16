import { useEffect, useRef, useState } from 'react';
import { COMPANION_VERSION, useStore } from './store';
import { PAGES, type PageId } from './types';
import { metronomeClick, startDefaultBrowserAudio } from './audio';
import Timeline from './components/Timeline';
import Knob from './components/Knob';
import { BrowserPanel, InspectorPanel, MixerPanel, PadsPanel } from './components/Panels';
import {
  AppliedBanner, ChopPanel, SamplePanel, StepEditPanel,
  TrackViewPanel, TunerPanel,
} from './components/Phase2Panels';
import {
  AutomationPanel, MetronomePanel, QuantizePanel, SequencesSongPanel,
  Phase3StatusPanel, SettingsPanel, TrackViewPhase3Panel,
} from './components/Phase3Panels';
import { MirrorPanel, RoutingPanel } from './components/RoutingMirror';
import { useDoubleTap } from './components/doubleTap';
import logoMark from './assets/wingmanqol-logo-mark.png';

/** Slim transport bar: play/stop, BPM knob, sequence, metronome
 * toggle, connection + page-sync status. Everything else lives on
 * its sidebar page. */
function Transport() {
  const s = useStore();
  const t = s.state.transport, m = s.state.metronome;
  const playTap = useDoubleTap(s.play);
  const stopTap = useDoubleTap(s.stop, s.stopAll);
  const metroTap = useDoubleTap(() => s.setMetronome({ on: !m.on }));
  const unitVersion = s.state.unit.modVersion.replace(/\s*\(mock\)$/, '');
  const staleCompanion = s.mode === 'connected' && unitVersion !== 'unknown'
    && unitVersion !== COMPANION_VERSION;
  return <header className="transport">
    <div className="brand"><strong>Wingman<span className="brand-qol">QOL</span></strong>
      <span className="companion-line">Companion <span className="companion-version">{COMPANION_VERSION}</span></span></div>
    {staleCompanion && (
      <span className="badge warn-badge version-warning" role="alert">
        Stale companion tab: this page is {COMPANION_VERSION}, unit is {unitVersion}.
        Hard-reload (Ctrl+F5) before testing.
      </span>)}
    <div className="row">
      <button className="play" onClick={playTap} aria-label="Play">▶</button>
      <button onClick={stopTap} aria-label="Stop (double-press: stop all)" title="Stop — double-press stops all playback">■</button>
      <button className={s.shiftHeld ? 'toggle on' : 'toggle'} aria-pressed={s.shiftHeld} onClick={() => s.setShift(!s.shiftHeld)} title="SHIFT latch (or hold keyboard Shift)">SHIFT</button>
    </div>
    <Knob label="BPM" size="small" value={t.bpm} min={30} max={300} step={1}
      defaultValue={92} format={(v) => String(Math.round(v))}
      ariaLabel="BPM" onChange={(v) => s.setBpm(Math.round(v))} />
    <label className="inline">Sequence
      <select value={t.sequence} onChange={(e) => s.selectSequence(Number(e.target.value))}>
        {s.state.sequences.map((q) => (
          <option key={q.id} value={q.id}>{q.name} ({q.bars} bars)</option>))}
      </select></label>
    <button className={m.on ? 'toggle on' : 'toggle'} aria-pressed={m.on}
      onClick={metroTap}>
      Metronome {m.on ? 'on' : 'off'}
    </button>
    <span className={s.mode === 'connected' ? 'badge ok' : 'badge warn-badge'}
      title={s.lastSeenAt ? `Last unit response ${new Date(s.lastSeenAt).toLocaleTimeString()}` : 'No unit response yet'}>
      {s.mode === 'connected' ? 'Unit connected' : 'Mock mode — not connected'}</span>
    <span className="badge" title={s.state.pageSyncReason}>
      Page sync applied: {String(s.state.pageSyncApplied)}
    </span>
    {s.state.mpcMode !== 'unknown' && (
      <span className="badge" title={`Mode ID ${s.state.mpcModeId} · overlay ${s.state.mpcOverlay} · popup ${s.state.detectedPopup} (${s.state.detectedPopupId})`}>
        Unit: {s.state.mpcMode}{s.state.mpcOverlay !== 'none' && s.state.mpcOverlay !== 'unknown' ? ` + ${s.state.mpcOverlay}` : ''}{s.state.detectedPopup !== 'none' && s.state.detectedPopup !== 'unknown' ? ` [${s.state.detectedPopup}]` : ''}
      </span>)}
    <span className="muted transport-status" aria-live="polite">{s.status}</span>
  </header>;
}

function Sidebar() {
  const page = useStore((s) => s.state.companionPage);
  const mpcPage = useStore((s) => s.state.mpcPage);
  const setPage = useStore((s) => s.setPage);
  const autoFollow = useStore((s) => s.autoFollowMpc);
  const setAutoFollow = useStore((s) => s.setAutoFollowMpc);
  const note = useStore((s) => s.note);
  return <nav className="sidebar" aria-label="Pages">
    <div className="sidebar-brand">
      <img src={logoMark} alt="WingmanQOL two-wings mark, no text" />
      <strong>Wingman<span className="brand-qol">QOL</span></strong>
    </div>
    {PAGES.map((p) => (
      <button key={p.id} type="button"
        className={`sidebar-page${p.id === page ? ' active' : ''}`}
        aria-current={p.id === page ? 'page' : undefined}
        title={p.id === mpcPage && p.id !== page
          ? `${p.label} (unit is on this page)`
          : p.label}
        onClick={() => {
          if (useStore.getState().shiftHeld && p.id === 'step-edit') {
            useStore.getState().remoteTap('seq');
            setPage(p.id);
            note('SHIFT + Sequence sent measured SEQ surface button with SHIFT held for STEP EDIT.');
          } else {
            setPage(p.id);
          }
        }}>
        <span>{p.label}</span>
        {p.id === mpcPage && <small className="mpc-dot" aria-label="unit page">●</small>}
      </button>
    ))}
    <button type="button"
      className={`sidebar-page${autoFollow ? ' active' : ''}`}
      aria-pressed={autoFollow}
      onClick={() => setAutoFollow(!autoFollow)}
      title="Automatically follow unit mode/screen changes in the companion">
      <span>Follow unit</span>
      <small>{autoFollow ? 'on' : 'off'}</small>
    </button>
    <p className="muted sidebar-note">
      ● = unit page. Follow unit switches companion pages when the MPC
      screen changes; Sample and Sequence also trigger the MPC button.
    </p>
  </nav>;
}

function PageBody({ page }: { page: PageId }) {
  switch (page) {
    case 'tracks':
      return <>
        <Timeline />
        <TrackViewPanel />
        <TrackViewPhase3Panel />
        <SequencesSongPanel />
        <PadsPanel />
      </>;
    case 'step-edit':
      return <>
        <StepEditPanel />
        <TrackViewPhase3Panel />
        <QuantizePanel />
        <AutomationPanel />
      </>;
    case 'sample':
      return <><SamplePanel /><PadsPanel /></>;
    case 'chop':
      return <ChopPanel />;
    case 'mixer':
      return <MixerPanel />;
    case 'browser':
      return <BrowserPanel />;
    case 'tuner-key':
      return <TunerPanel />;
    case 'metronome':
      return <MetronomePanel />;
    case 'routing':
      return <RoutingPanel />;
    case 'mirror':
      return <MirrorPanel />;
    case 'phase3':
      return <><Phase3StatusPanel /><TrackViewPhase3Panel /><QuantizePanel /><SequencesSongPanel /><MetronomePanel /><AutomationPanel /></>;
    case 'settings':
      return <SettingsPanel />;
  }
}

function usePlayhead() {
  const playing = useStore((s) => s.state.transport.playing);
  const bpm = useStore((s) => s.state.transport.bpm);
  const bars = useStore((s) => s.state.transport.bars);
  const metronome = useStore((s) => s.state.metronome);
  const mode = useStore((s) => s.mode);
  const lastBeat = useRef(-1);
  useEffect(() => {
    if (!playing) { lastBeat.current = -1; return; }
    const total = bars * 4;
    let raf = 0; let prev = performance.now();
    const tick = (now: number) => {
      const dt = (now - prev) / 1000; prev = now;
      const cur = useStore.getState().playheadBeat;
      const next = (cur + dt * bpm / 60) % total;
      useStore.getState().setPlayhead(next);
      const beat = Math.floor(next);
      // F19 mock click: kick on odd beats (1, 3), snare on even (2, 4).
      if (mode === 'mock' && metronome.on && metronome.global
        && metronome.sources.sequence && beat !== lastBeat.current) {
        lastBeat.current = beat;
        metronomeClick(beat % 4, metronome.volume);
      }
      raf = requestAnimationFrame(tick);
    };
    raf = requestAnimationFrame(tick);
    return () => cancelAnimationFrame(raf);
  }, [playing, bpm, bars, metronome, mode]);
}

export default function App() {
  usePlayhead();
  useEffect(() => { void useStore.getState().connect(); void startDefaultBrowserAudio(); }, []);
  useEffect(() => {
    const down = (e: KeyboardEvent) => { if (e.key === 'Shift') useStore.getState().setShift(true); };
    const up = (e: KeyboardEvent) => { if (e.key === 'Shift') useStore.getState().setShift(false); };
    window.addEventListener('keydown', down); window.addEventListener('keyup', up);
    return () => { window.removeEventListener('keydown', down); window.removeEventListener('keyup', up); };
  }, []);
  const sequenceFlash = useStore((s) => s.sequenceFlash);
  const page = useStore((s) => s.state.companionPage);
  const [inspectorVisible, setInspectorVisible] = useState(() => {
    try { return window.localStorage.getItem('wingman-inspector-visible') !== '0'; }
    catch { return true; }
  });
  const setInspector = (visible: boolean) => {
    setInspectorVisible(visible);
    try { window.localStorage.setItem('wingman-inspector-visible', visible ? '1' : '0'); }
    catch { /* companion-only preference */ }
  };
  return <div className="app">
    <Transport />
    {sequenceFlash && <div className="sequence-flash" role="status">{sequenceFlash}</div>}
    <AppliedBanner />
    {!inspectorVisible && (
      <div className="inspector-show-row">
        <button type="button" onClick={() => setInspector(true)}>Show inspector</button>
      </div>)}
    <div className={inspectorVisible ? 'shell' : 'shell inspector-hidden'}>
      <Sidebar />
      <main className="page-area">
        <PageBody page={page} />
      </main>
      {inspectorVisible && <InspectorPanel onHide={() => setInspector(false)} />}
    </div>
    <footer className="muted">
      WingmanQOL {COMPANION_VERSION} · Phase 3 companion · sidebar pages · connects automatically
      over the USB network link · mock mode if no unit is reachable ·
      stock-facing changes report applied: false until pinned on hardware
    </footer>
  </div>;
}
