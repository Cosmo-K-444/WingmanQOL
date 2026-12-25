import { Component, type ErrorInfo, type ReactNode, useEffect, useRef, useState } from 'react';
import { COMPANION_VERSION, blackboxPush, useStore } from './store';
import { PAGES, type PageId } from './types';
import { metronomeClick, startDefaultBrowserAudio } from './audio';
import Knob from './components/Knob';
import { InspectorPanel, MixerPanel } from './components/Panels';
import {
  ChopPanel, SamplePanel, StepEditPanel,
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
import { KitButton, KitDialog } from './components/kit';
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
  const dotState = s.mode !== 'connected'
    ? 'disconnected'
    : s.state.songSaveFailed
      ? 'failed'
      : s.state.songAutosaveDirty
        ? 'dirty'
        : 'saved';
  const dotTitle = dotState === 'disconnected'
    ? 'Autosave: disconnected'
    : dotState === 'failed'
      ? 'Autosave: failed (check Settings Log)'
      : dotState === 'dirty'
        ? 'Autosave: pending/unsaved edits'
        : 'Autosave: sidecar saved';
  return <header className="transport">
    <div className="brand">
      <img src={logoMark} alt="" className="brand-logo-lg" />
      <div className="brand-stack">
        <strong className="brand-wordmark" aria-label="WingmanQOL">
          <span className="wm-font-inline">WINGMAN</span>{' '}
          <span className="wm-font-solid">QOL</span>
        </strong>
        <span className="companion-line">
          Companion <span className="companion-version">{COMPANION_VERSION}</span>
          <span
            className={`autosave-dot ${dotState}`}
            role="img"
            aria-label={dotTitle}
            title={dotTitle}
          />
        </span>
      </div>
    </div>
    {staleCompanion && (
      <span className="badge warn-badge version-warning" role="alert">
        Stale companion tab: this page is {COMPANION_VERSION}, unit is {unitVersion}.
        Hard-reload (Ctrl+F5) before testing.
      </span>)}
    <div className="transport-right">
      <Knob label="BPM" size="small" value={t.bpm} min={30} max={300} step={1}
        defaultValue={92} format={(v) => String(Math.round(v))}
        ariaLabel="BPM" onChange={(v) => s.setBpm(Math.round(v))} />
      <button className={m.on ? 'toggle on' : 'toggle'} aria-pressed={m.on}
        onClick={metroTap}>
        Metronome {m.on ? 'on' : 'off'}
      </button>
    </div>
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
      className={`sidebar-page sidebar-follow-btn${autoFollow ? ' active' : ''}`}
      aria-pressed={autoFollow}
      onClick={() => setAutoFollow(!autoFollow)}
      title="Automatically follow unit mode/screen changes in the companion">
      <span>Follow unit</span>
      <small>{autoFollow ? 'on' : 'off'}</small>
    </button>
    <div className="sidebar-nav-list">
    {PAGES.filter((p) => p.id !== 'tracks').map((p) => (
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
    </div>
  </nav>;
}

function PageBody({ page }: { page: PageId }) {
  switch (page) {
    case 'song':
      return <SongPanel />;
    case 'tracks':
      return <SongPanel />;
    case 'sample':
      return <SamplePanel />;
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
    };
    window.addEventListener('error', onError);
    return () => {
      window.removeEventListener('keydown', down); window.removeEventListener('keyup', up);
      window.removeEventListener('error', onError);
    };
  }, []);
  const sequenceFlash = useStore((s) => s.sequenceFlash);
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
  const [recoveryDismissedSession, setRecoveryDismissedSession] = useState(false);
  const recoveryFiles = useStore((s) => s.state.recoveryFiles ?? []);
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
  const latestRecovery = !recoveryDismissedSession && recoveryFiles.length > 0 ? recoveryFiles[0] : null;
  return <div className="app">
    <Transport />
    <KitDialog
      open={Boolean(latestRecovery)}
      title="Recovery copy available"
      onClose={() => setRecoveryDismissedSession(true)}
    >
      {latestRecovery && (
        <p className="muted">
          Found dated recovery copy <code>{latestRecovery.name}</code> ({latestRecovery.size} bytes).
          Restore loads Wingman sidecar/model state only (stock <code>.xpj</code> is never overwritten).
          Dismiss hides this prompt and leaves the file intact in <code>WingmanQOL/recovery/</code>.
        </p>
      )}
      <div className="row" style={{ justifyContent: 'flex-end', gap: 8, marginTop: 12 }}>
        <KitButton variant="normal" onClick={() => {
          if (latestRecovery) {
            void useStore.getState().command({ type: 'dismiss_recovery', name: latestRecovery.name }, (s) => s);
          }
          setRecoveryDismissedSession(true);
        }}>Dismiss</KitButton>
        <KitButton variant="primary" onClick={() => {
          if (latestRecovery) {
            void useStore.getState().command({ type: 'restore_recovery', name: latestRecovery.name, confirm: true }, (s) => s);
          }
          setRecoveryDismissedSession(true);
        }}>Restore</KitButton>
      </div>
    </KitDialog>
    {sequenceFlash && <div className="sequence-flash" role="status">{sequenceFlash}</div>}
    <div className={inspectorVisible ? 'shell' : 'shell inspector-hidden'}>
      <Sidebar />
      <main className={`page-area${page === 'file' ? ' page-area-file' : ''}`}>
        <PageBody page={page} />
      </main>
      {inspectorVisible ? (
        <div className="inspector-shell">
          <div className="inspector-gutter">
            <button
              type="button"
              className="inspector-edge-tab"
              aria-label="Hide inspector"
              aria-expanded={true}
              onClick={() => setInspector(false)}
            >
              ›
            </button>
          </div>
          <InspectorPanel onHide={() => setInspector(false)} />
        </div>
      ) : (
        <div className="inspector-shell-closed">
          <button
            type="button"
            className="inspector-edge-tab"
            aria-label="Show inspector"
            aria-expanded={false}
            onClick={() => setInspector(true)}
          >
            ‹
          </button>
        </div>
      )}
    </div>
  </div>;
}
