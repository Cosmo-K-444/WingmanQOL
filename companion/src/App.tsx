import { Component, type ErrorInfo, type ReactNode, useEffect, useRef, useState } from 'react';
import { COMPANION_VERSION, blackboxPush, useStore } from './store';
import { PAGES, type PageId } from './types';
import { metronomeClick, startDefaultBrowserAudio } from './audio';
import Timeline from './components/Timeline';
import Knob from './components/Knob';
import { InspectorPanel, MixerPanel, PadsPanel } from './components/Panels';
import {
  AppliedBanner, ChopPanel, SamplePanel, StepEditPanel,
  TrackViewPanel,
} from './components/Phase2Panels';
import {
  AutomationPanel, QuantizePanel,
  Phase3StatusPanel, SettingsPanel, TrackViewPhase3Panel,
} from './components/Phase3Panels';
import {
  FilePanel, PadFxPanel, SampleRecordPanel, SampleSelectPanel,
  SeqRecordPanel, SongPanel,
} from './components/Pages';
import { MirrorPanel, RoutingPanel } from './components/RoutingMirror';
import { useDoubleTap } from './components/doubleTap';
import logoMark from './assets/wingmanqol-logo-mark.png';

/** Slim transport bar: play/stop, BPM knob, sequence, metronome
 * toggle, connection + page-sync status. Everything else lives on
 * its sidebar page. */
function Transport() {
  const s = useStore();
  const t = s.state.transport, m = s.state.metronome;
  const metroTap = useDoubleTap(() => s.setMetronome({ on: !m.on }));
  const unitVersion = s.state.unit.modVersion;
  const staleCompanion = s.mode === 'connected' && unitVersion !== 'unknown'
    && unitVersion !== COMPANION_VERSION;
  return <header className="transport">
    <div className="brand">
      <img src={logoMark} alt="" className="brand-logo-sm" />
      <div>
        <strong>Wingman<span className="brand-qol">QOL</span></strong>
        <span className="companion-line">Companion <span className="companion-version">{COMPANION_VERSION}</span></span>
      </div>
    </div>
    {staleCompanion && (
      <span className="badge warn-badge version-warning" role="alert">
        Stale companion tab: this page is {COMPANION_VERSION}, unit is {unitVersion}.
        Hard-reload (Ctrl+F5) before testing.
      </span>)}
    <div className="row">
      <button className={s.shiftHeld ? 'toggle on' : 'toggle'} aria-pressed={s.shiftHeld} onClick={() => s.setShift(!s.shiftHeld)} title="SHIFT latch (or hold keyboard Shift)">SHIFT</button>
    </div>
    <Knob label="BPM" size="small" value={t.bpm} min={30} max={300} step={1}
      defaultValue={92} format={(v) => String(Math.round(v))}
      ariaLabel="BPM" onChange={(v) => s.setBpm(Math.round(v))} />
    <label className="inline">Sequence
      <select value={t.sequence} onChange={(e) => s.selectSequence(Number(e.target.value))}>
        {s.state.sequences.map((q) => (
          <option key={q.id} value={q.id}>{q.id}. {q.name} ({q.bars} bars)</option>))}
      </select></label>
    <button className={m.on ? 'toggle on' : 'toggle'} aria-pressed={m.on}
      onClick={metroTap}>
      Metronome {m.on ? 'on' : 'off'}
    </button>
    <span className={s.mode === 'connected' ? 'badge ok' : 'badge warn-badge'}
      title={s.lastSeenAt ? `Last unit response ${new Date(s.lastSeenAt).toLocaleTimeString()}` : 'No unit response yet'}>
      {s.mode === 'connected' ? 'Unit connected' : 'Disconnected'}</span>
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
    <div className="sidebar-pill">
      <img src={logoMark} alt="" />
      <span>Wingman<span className="brand-qol">QOL</span></span>
    </div>
    <button type="button"
      className={`sidebar-page${autoFollow ? ' active' : ''}`}
      aria-pressed={autoFollow}
      onClick={() => setAutoFollow(!autoFollow)}
      title="Automatically follow unit mode/screen changes in the companion">
      <span>Follow unit</span>
      <small>{autoFollow ? 'on' : 'off'}</small>
    </button>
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
  </nav>;
}

function PageBody({ page }: { page: PageId }) {
  switch (page) {
    case 'song':
      return <SongPanel />;
    case 'tracks':
      return <>
        <Timeline />
        <TrackViewPanel />
        <TrackViewPhase3Panel />
        <PadsPanel />
      </>;
    case 'sample':
      return <><SamplePanel /><PadsPanel /></>;
    case 'step-edit':
      return <>
        <StepEditPanel />
        <TrackViewPhase3Panel />
        <QuantizePanel />
        <AutomationPanel />
      </>;
    case 'mixer':
      return <MixerPanel />;
    case 'pad-fx':
      return <PadFxPanel />;
    case 'chop':
      return <ChopPanel />;
    case 'sample-select':
      return <SampleSelectPanel />;
    case 'sample-record':
      return <SampleRecordPanel />;
    case 'seq-record':
      return <SeqRecordPanel />;
    case 'file':
      return <FilePanel />;
    case 'routing':
      return <RoutingPanel />;
    case 'mirror':
      return <MirrorPanel />;
    case 'phase3':
      return <Phase3StatusPanel />;
    case 'settings':
      return <SettingsPanel />;
  }
}

function usePlayhead() {
  const playing = useStore((s) => s.state.transport.playing);
  const bpm = useStore((s) => s.state.transport.bpm);
  const bars = useStore((s) => s.state.transport.bars);
  const metronome = useStore((s) => s.state.metronome);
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
      // F19 browser click preview: kick on odd beats (1, 3), snare
      // on even (2, 4).
      if (metronome.on && metronome.global
        && metronome.sources.sequence && beat !== lastBeat.current) {
        lastBeat.current = beat;
        metronomeClick(beat % 4, metronome.volume);
      }
      raf = requestAnimationFrame(tick);
    };
    raf = requestAnimationFrame(tick);
    return () => cancelAnimationFrame(raf);
  }, [playing, bpm, bars, metronome]);
}

export default function App() {
  return (
    <CompanionErrorBoundary>
      <AppInner />
    </CompanionErrorBoundary>
  );
}

class CompanionErrorBoundary extends Component<{ children: ReactNode }, { crashed: string | null }> {
  state: { crashed: string | null } = { crashed: null };
  static getDerivedStateFromError(error: Error) {
    return { crashed: error.message || 'Companion UI error' };
  }
  componentDidCatch(error: Error, info: ErrorInfo) {
    const detail = `${error.message}${info.componentStack ? ` (${info.componentStack.split('\n')[1]?.trim() ?? ''})` : ''}`;
    blackboxPush({ at: Date.now(), command: 'ui-crash', ok: false, error: detail });
    try { window.localStorage.setItem('wingman-last-crash', detail); } catch { /* ignore */ }
  }
  render() {
    if (this.state.crashed) {
      return (
        <div className="app disconnected-app" role="alert">
          <div className="disconnected-screen">
            <strong>Companion Error Caught</strong>
            <p className="muted">{this.state.crashed}</p>
            <button type="button" className="connect-button" onClick={() => window.location.reload()}>
              Reload
            </button>
          </div>
        </div>
      );
    }
    return this.props.children;
  }
}

function AppInner() {
  usePlayhead();
  const [prevCrash, setPrevCrash] = useState<string | null>(() => {
    try { return window.localStorage.getItem('wingman-last-crash'); } catch { return null; }
  });
  useEffect(() => { void useStore.getState().connect(); void startDefaultBrowserAudio(); }, []);
  useEffect(() => {
    const down = (e: KeyboardEvent) => {
      if (e.key === 'Shift') useStore.getState().setShift(true);
      const target = e.target as HTMLElement | null;
      const editing = Boolean(
        target && (target.tagName === 'INPUT' || target.tagName === 'SELECT' || target.tagName === 'TEXTAREA' || target.isContentEditable)
      );
      if (!editing && (e.ctrlKey || e.metaKey) && !e.altKey) {
        const key = e.key.toLowerCase();
        if (key === 'z' && !e.shiftKey) {
          e.preventDefault();
          useStore.getState().undoCompanion();
        } else if ((key === 'z' && e.shiftKey) || (key === 'y' && !e.shiftKey)) {
          e.preventDefault();
          useStore.getState().redoCompanion();
        }
      }
    };
    const up = (e: KeyboardEvent) => { if (e.key === 'Shift') useStore.getState().setShift(false); };
    window.addEventListener('keydown', down); window.addEventListener('keyup', up);
    // Debug Black Box: companion error catcher.
    const onError = (e: ErrorEvent) => {
      blackboxPush({ at: Date.now(), command: 'window-error', ok: false, error: e.message });
      try { window.localStorage.setItem('wingman-last-crash', e.message); } catch { /* ignore */ }
    };
    window.addEventListener('error', onError);
    return () => {
      window.removeEventListener('keydown', down); window.removeEventListener('keyup', up);
      window.removeEventListener('error', onError);
    };
  }, []);
  const sequenceFlash = useStore((s) => s.sequenceFlash);
  const shiftHeld = useStore((s) => s.shiftHeld);
  const wing = useStore((s) => s.state.wingman0336);
  const seqRec = (wing.seqRecord as Record<string, unknown> | undefined) ?? {};
  const overdubNewTrack = seqRec.overdubNewTrack === true;
  const mode = useStore((s) => s.mode);
  const status = useStore((s) => s.status);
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
  // Disconnected: the companion is disabled totally except the
  // Connect button at the top; auto-retry runs every 4 s behind
  // this screen (store.scheduleReconnect).
  if (mode === 'disconnected') {
    return <div className="app disconnected-app">
      <div className="disconnected-screen" role="alert">
        <strong>Disconnected</strong>
        <p className="muted">{status}</p>
        <button type="button" className="connect-button"
          onClick={() => void useStore.getState().connect()}>
          Connect
        </button>
      </div>
    </div>;
  }
  return <div className="app">
    <Transport />
    {prevCrash && (
      <div className="applied-banner warn" role="alert">
        <span><strong>Previous crash recorded:</strong> {prevCrash}</span>
        <button type="button" className="banner-dismiss" onClick={() => {
          try { window.localStorage.removeItem('wingman-last-crash'); } catch { /* ignore */ }
          setPrevCrash(null);
        }}>×</button>
      </div>
    )}
    {shiftHeld && (
      <div className="applied-banner" role="status">
        <span><strong>SHIFT held:</strong> SHIFT+B1 Overdub into new track is <strong>{overdubNewTrack ? 'ON' : 'OFF'}</strong> (Seq Record) · SHIFT+PAD sends raw note · SHIFT+PAD8 opens Remote Screen Settings on device.</span>
      </div>
    )}
    {sequenceFlash && <div className="sequence-flash" role="status">{sequenceFlash}</div>}
    <AppliedBanner />
    <div className={inspectorVisible ? 'shell' : 'shell inspector-hidden'}>
      <Sidebar />
      <main className="page-area">
        <PageBody page={page} />
      </main>
      {inspectorVisible && <InspectorPanel onHide={() => setInspector(false)} />}
      <button
        type="button"
        className="inspector-edge-tab"
        aria-label={inspectorVisible ? 'Hide inspector' : 'Show inspector'}
        aria-expanded={inspectorVisible}
        onClick={() => setInspector(!inspectorVisible)}
      >
        {inspectorVisible ? '›' : '‹'}
      </button>
    </div>
  </div>;
}
