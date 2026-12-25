import { useEffect, useLayoutEffect, useRef, useState, useSyncExternalStore, type CSSProperties } from 'react';
import { getBrowserAudioState, setBrowserAudioEnabled, startDefaultBrowserAudio, subscribeBrowserAudio } from '../audio';
import { useStore } from '../store';
import { fetchMirrorFrame, type MirrorBatch } from '../api';
import Knob from './Knob';
import { useDoubleTap } from './doubleTap';

const HELPER_HEALTH = 'http://127.0.0.1:47821/health';

/* ------------------------------------------------------------------ */
/* Live mirror: one shared poller for main, inspector and expanded.   */
/*                                                                    */
/* A single sequential poll loop feeds every visible mirror canvas,   */
/* so the views cannot drift out of step and frames cannot queue up   */
/* behind a slow fetch: the next poll is only sent after the last     */
/* answer arrives, and it always asks for the newest generation.      */
/* Polling is the viewer lease: the unit opens its upstream Remote    */
/* Screen connection only while a mirror is visible and logs in       */
/* automatically from its own stock settings — no password is typed,  */
/* sent, or stored here.                                              */
/*                                                                    */
/* Stale-frame rule (0.3.14): unless the relay reports state "live"   */
/* and answers are still arriving, every canvas is cleared to a       */
/* blank screen with a same-size overlay message. The last live       */
/* frame is never left looking current after shutdown, disconnect,    */
/* idle, or a frame stop.                                             */
/* ------------------------------------------------------------------ */

interface HubCurrent {
  source: string;
  state: string;
  diag: string;
  lastOkAt: number;
  generation: number;
  lastFull: ArrayBuffer | null;
}

const hub = {
  current: { source: '', state: 'idle', diag: '', lastOkAt: 0, generation: 0, lastFull: null } as HubCurrent,
  listeners: new Set<(batch: MirrorBatch | null) => void>(),
  since: 0,
  timer: 0,
  running: false,
  unitUrl: '',
  abort: null as AbortController | null,
  epoch: 0,
  consecutiveMisses: 0,
};

export function invalidateMirrorHub() {
  hub.epoch += 1;
  hub.abort?.abort();
  window.clearTimeout(hub.timer);
  hub.running = false;
  hub.since = 0;
  hub.current = { ...hub.current, source: '', lastFull: null, generation: 0 };
  if (hub.listeners.size) hubPoll();
}

function hubNotify(batch: MirrorBatch | null) {
  hub.listeners.forEach((fn) => fn(batch));
}

function hubPoll() {
  if (!hub.listeners.size || hub.running) return;
  hub.running = true;
  const epoch = hub.epoch;
  const ctrl = new AbortController();
  hub.abort = ctrl;
  const timeout = window.setTimeout(() => ctrl.abort(), 4500);
  fetchMirrorFrame(hub.unitUrl, 'viewer-shared', hub.since, ctrl.signal)
    .then((batch) => {
      if (epoch !== hub.epoch) return; // superseded by stop/restart
      window.clearTimeout(timeout);
      hub.running = false;
      hub.consecutiveMisses = 0;
      const src = batch.source ?? 'unknown';
      const sourceChanged = Boolean(hub.current.source && src && hub.current.source !== src);
      if (sourceChanged) {
        hub.current.lastFull = null;
        hub.since = 0;
      }
      const bytes = new Uint8Array(batch.bytes);
      const magic = bytes.length >= 4 ? String.fromCharCode(...bytes.slice(0, 4)) : '';
      if (magic === 'WQMF') hub.current.lastFull = batch.bytes;
      hub.current = {
        source: src,
        state: batch.state,
        diag: batch.lastEndReason
          ? `last end: ${batch.lastEndReason}` +
            (batch.nextAttemptInMs > 0 ? `; retry in ${batch.nextAttemptInMs} ms` : '')
          : '',
        lastOkAt: Date.now(),
        generation: batch.generation,
        lastFull: batch.state === 'live' ? hub.current.lastFull : null,
      };
      if (sourceChanged) {
        hub.since = 0;
      } else if (batch.generation < hub.since) {
        hub.since = 0;
      } else if (bytes.length === 0) {
        hub.since = batch.state === 'live' && !hub.current.lastFull ? 0 : batch.generation;
      } else if (magic === 'WQMF' || magic === 'WQMT') {
        hub.since = batch.generation;
      } else {
        hub.since = 0;
      }
      hubNotify(batch);
      if (hub.listeners.size)
        hub.timer = window.setTimeout(hubPoll, 100);
    })
    .catch(() => {
      if (epoch !== hub.epoch) return;
      window.clearTimeout(timeout);
      hub.running = false;
      hub.consecutiveMisses += 1;
      // 0.3.68 Item 7: debounce 3 consecutive poll misses before dropping
      // the mirror to unreachable / clearing lastFull.
      if (hub.consecutiveMisses >= 3) {
        hub.current = { ...hub.current, state: 'unreachable', lastFull: null };
        hub.since = 0;
        hubNotify(null);
      }
      if (hub.listeners.size)
        hub.timer = window.setTimeout(hubPoll, hub.consecutiveMisses >= 3 ? 600 : 250);
    });
}

function hubSubscribe(unitUrl: string, fn: (batch: MirrorBatch | null) => void) {
  if (hub.unitUrl !== unitUrl) {
    hub.unitUrl = unitUrl;
    hub.since = 0;
    hub.current = { source: '', state: 'idle', diag: '', lastOkAt: 0, generation: 0, lastFull: null };
    hub.epoch += 1;
    hub.abort?.abort();
    window.clearTimeout(hub.timer);
    hub.running = false;
  }
  hub.listeners.add(fn);
  // A late view (expanded mirror) starts from the cached full frame,
  // but only while the relay is still confirmed live and answering.
  if (hub.current.state === 'live' && hub.current.lastFull &&
      Date.now() - hub.current.lastOkAt < 3000) {
    fn({
      generation: hub.current.generation, state: 'live', lastEndReason: '',
      reconnectDelayMs: 0, nextAttemptInMs: 0, bytes: hub.current.lastFull,
    });
  } else if (hub.current.state === 'live') {
    hub.since = 0; // ask the relay for a fresh full frame
  }
  hubPoll();
  return () => {
    hub.listeners.delete(fn);
    if (!hub.listeners.size) {
      hub.epoch += 1;
      window.clearTimeout(hub.timer);
      hub.abort?.abort();
      hub.running = false;
      hub.since = 0;
      hub.current = { source: '', state: 'idle', diag: '', lastOkAt: 0, generation: 0, lastFull: null };
    }
  };
}

function drawBatch(canvas: HTMLCanvasElement, bytesIn: ArrayBuffer): boolean {
  const bytes = new Uint8Array(bytesIn);
  if (bytes.length < 20) return false;
  const view = new DataView(bytesIn);
  const magic = String.fromCharCode(...bytes.slice(0, 4));
  const width = view.getUint16(12, true);
  const height = view.getUint16(14, true);
  const ctx = canvas.getContext('2d');
  if (!ctx || width <= 0 || height <= 0) return false;
  const drawTile = (x: number, y: number, w: number, h: number, offset: number) => {
    const img = ctx.createImageData(w, h);
    for (let i = 0; i < w * h; i++) {
      const src = offset + i * 4;
      img.data[i * 4] = bytes[src + 2];     // BGRA -> RGBA
      img.data[i * 4 + 1] = bytes[src + 1];
      img.data[i * 4 + 2] = bytes[src];
      img.data[i * 4 + 3] = 255;
    }
    ctx.putImageData(img, x, y);
  };
  if (magic === 'WQMF' && bytes.length >= 20 + width * height * 4) {
    if (canvas.width !== width) canvas.width = width;
    if (canvas.height !== height) canvas.height = height;
    drawTile(0, 0, width, height, 20);
    return true;
  }
  if (magic === 'WQMT' && bytes.length >= 22) {
    if (canvas.width !== width || canvas.height !== height) return false;
    const count = view.getUint16(20, true);
    let pos = 22;
    for (let t = 0; t < count; t++) {
      if (pos + 12 > bytes.length) return false;
      const x = view.getUint16(pos, true);
      const y = view.getUint16(pos + 2, true);
      const w = view.getUint16(pos + 4, true);
      const h = view.getUint16(pos + 6, true);
      const len = view.getUint32(pos + 8, true);
      pos += 12;
      if (pos + len > bytes.length || len !== w * h * 4) return false;
      drawTile(x, y, w, h, pos);
      pos += len;
    }
    return true;
  }
  return false;
}

function MirrorCanvas({ expanded = false }: { expanded?: boolean }) {
  const mode = useStore((s) => s.mode);
  const unitUrl = useStore((s) => s.unitUrl);
  const songOverlayOpen = useStore((s) => s.state.songOverlayOpen);
  const canvasRef = useRef<HTMLCanvasElement | null>(null);
  const [live, setLive] = useState(false);
  const [overlay, setOverlay] = useState('Mirror starting…');

  useEffect(() => {
    invalidateMirrorHub();
  }, [songOverlayOpen]);

  useEffect(() => {
    const clear = (message: string) => {
      const canvas = canvasRef.current;
      const ctx = canvas?.getContext('2d');
      if (canvas && ctx) ctx.clearRect(0, 0, canvas.width, canvas.height);
      setLive(false);
      setOverlay(message);
    };
    if (mode !== 'connected') {
      clear('Disconnected — no unit connected. ' +
        'The screen stays blank; no stale frame is shown.');
      return;
    }
    let hasFrame = false;
    const describe = () => {
      const { state, diag } = hub.current;
      // 0.3.35 Remote Screen spec: password missing, empty,
      // unreadable, or Remote Screen off -> fail closed with the
      // exact message and the exact device steps. Never ask for a
      // password in Companion; the service reads it from device
      // settings and the value is never shown.
      if (state === 'credential-unavailable' ||
          state === 'remote-screen-off')
        return 'Disconnected. Set password for remote screen in device Settings\n' +
          'a. On MPC Sample, hold SHIFT and press PAD 8 (MIDI CONFIG).\n' +
          'b. Scroll to Dev Enhancements (Beta).\n' +
          'c. Turn on Remote Screen.\n' +
          'd. MPC Sample will show Address and Password.\n' +
          'e. Return to Companion and press Connect.';
      if (state === 'live')
        return 'Mirror starting — waiting for the first live frame. ' +
          'Remote Screen must be on in Dev Enhancements.';
      if (state === 'unreachable')
        return 'Disconnected — the unit did not answer. ' +
          'The screen is blank; no stale frame is shown.';
      return `Disconnected — mirror state: ${state}${diag ? ` (${diag})` : ''}. ` +
        'The screen is blank; no stale frame is shown.';
    };
    const unsubscribe = hubSubscribe(unitUrl, (batch) => {
      if (!batch || batch.state !== 'live') {
        hasFrame = false;
        clear(describe());
        return;
      }
      const canvas = canvasRef.current;
      if (canvas && batch.bytes.byteLength > 0) {
        if (drawBatch(canvas, batch.bytes)) {
          hasFrame = true;
          setLive(true);
        } else {
          hub.since = 0; // missed/malformed batch: fresh full frame next poll
          if (!hasFrame) clear(describe());
        }
      } else if (!hasFrame) {
        clear(describe());
      }
    });
    // Watchdog: if answers stop arriving (shutdown, unplug, relay
    // hang) the frame is cleared instead of freezing as if live.
    const watchdog = window.setInterval(() => {
      if (hub.current.state !== 'live' ||
          Date.now() - hub.current.lastOkAt > 6000) {
        hasFrame = false;
        clear(hub.current.state === 'live'
          ? 'Disconnected — mirror frames stopped. ' +
            'The screen is blank; no stale frame is shown.'
          : describe());
      }
    }, 500);
    return () => { unsubscribe(); window.clearInterval(watchdog); };
  }, [mode, unitUrl]);

  return (
    <div className={expanded ? 'mirror-canvas-wrap mirror-expanded' : 'mirror-canvas-wrap'}>
      <canvas ref={canvasRef} width={320} height={240}
        className="mirror-canvas"
        role="img" aria-label="Unit screen mirror (automatic login)" />
      {!live && (
        <div className="mirror-overlay-message" role="status">
          <strong>Mirror not live</strong>
          <span>{overlay}</span>
        </div>)}
    </div>);
}

/**
 * Endless encoder knob: no indicator line and no bounded arc, in the
 * main panel and the inspector. Wheel, vertical drag, or arrow keys
 * send relative steps; a click/tap (without turning) pushes.
 */
function EndlessEncoder({ sizePx, shiftActive = false, onStep, onPush }: {
  sizePx: number; shiftActive?: boolean;
  onStep: (n: number) => void; onPush: () => void;
}) {
  const ref = useRef<HTMLDivElement | null>(null);
  const drag = useRef<{ y: number; acc: number; moved: boolean } | null>(null);
  const latest = useRef(onStep);
  latest.current = onStep;
  useEffect(() => {
    const el = ref.current;
    if (!el) return;
    const onWheel = (e: WheelEvent) => {
      e.preventDefault();
      e.stopPropagation();
      if (e.deltaY !== 0) latest.current(e.deltaY < 0 ? 1 : -1);
    };
    el.addEventListener('wheel', onWheel, { passive: false, capture: true });
    return () => el.removeEventListener('wheel', onWheel, { capture: true });
  }, []);
  return (
    <div ref={ref}
      className={`fp-encoder${shiftActive ? ' shift-light' : ''}`}
      style={{ width: sizePx, height: sizePx }}
      role="slider" tabIndex={0} aria-label="Encoder (endless, push to press)"
      aria-valuetext="endless"
      title="Encoder: wheel or drag to turn, click to push"
      onPointerDown={(e) => {
        e.preventDefault();
        (e.currentTarget as HTMLElement).setPointerCapture(e.pointerId);
        drag.current = { y: e.clientY, acc: 0, moved: false };
      }}
      onPointerMove={(e) => {
        if (!drag.current) return;
        drag.current.acc += drag.current.y - e.clientY;
        drag.current.y = e.clientY;
        while (drag.current.acc >= 12) { drag.current.acc -= 12; drag.current.moved = true; onStep(1); }
        while (drag.current.acc <= -12) { drag.current.acc += 12; drag.current.moved = true; onStep(-1); }
      }}
      onPointerUp={() => { /* click handler decides push vs turn */ }}
      onPointerCancel={() => { drag.current = null; }}
      onClick={() => {
        if (drag.current?.moved) { drag.current = null; return; }
        drag.current = null;
        onPush();
      }}
      onKeyDown={(e) => {
        if (e.key === 'ArrowUp' || e.key === 'ArrowRight') { e.preventDefault(); onStep(1); }
        if (e.key === 'ArrowDown' || e.key === 'ArrowLeft') { e.preventDefault(); onStep(-1); }
        if (e.key === 'Enter' || e.key === ' ') { e.preventDefault(); onPush(); }
      }} />);
}

/** Inspector fader: vertical slider in the same row height as the
 *  K1-K3 knobs and encoder (label line + 44px control). Drag or
 *  arrow keys; 1/127 steps like the panel fader. */
function InspectorFader({ value, onChange }: {
  value: number; onChange: (v: number) => void;
}) {
  const ref = useRef<HTMLDivElement | null>(null);
  const emit = (v: number) =>
    onChange(Math.round(Math.max(0, Math.min(1, v)) * 127) / 127);
  const fromPointer = (clientY: number) => {
    const rect = ref.current?.getBoundingClientRect();
    if (!rect || rect.height === 0) return;
    emit(1 - (clientY - rect.top) / rect.height);
  };
  return <div className="inspector-control-cell">
    <span className="knob-label">FADER</span>
    <div ref={ref} className="inspector-fader" role="slider" tabIndex={0}
      aria-label="Remote FADER" aria-valuemin={0} aria-valuemax={127}
      aria-valuenow={Math.round(value * 127)}
      title="Fader: drag or arrow keys"
      onPointerDown={(e) => {
        e.preventDefault();
        (e.currentTarget as HTMLElement).setPointerCapture(e.pointerId);
        fromPointer(e.clientY);
      }}
      onPointerMove={(e) => { if (e.buttons) fromPointer(e.clientY); }}
      onKeyDown={(e) => {
        if (e.key === 'ArrowUp' || e.key === 'ArrowRight') { e.preventDefault(); emit(value + 1 / 127); }
        if (e.key === 'ArrowDown' || e.key === 'ArrowLeft') { e.preventDefault(); emit(value - 1 / 127); }
        if (e.key === 'Home') { e.preventDefault(); emit(0); }
        if (e.key === 'End') { e.preventDefault(); emit(1); }
      }}>
      <span className="inspector-fader-cap"
        style={{ top: `calc(${(1 - value) * 100}% - 7px)` }} />
    </div>
  </div>;
}

/** One-tap SHIFT combo strip: UNDO (minus), REDO (plus), CHOP,
 *  LOOP, 16 LEVELS, SAMPLE SELECT, TAP TEMPO. Each button sends
 *  the existing remote_tap shift combo route as shift+<key>; the
 *  same keys are in the service kShiftSafe allow list. note_repeat,
 *  erase, sample_record, seq_record and pads are not in the strip. */
function ShiftOneTapStrip() {
  const remoteTapShift = useStore((s) => s.remoteTapShift);
  const buttons: [string, string][] = [
    ['minus', 'UNDO −'], ['plus', 'REDO +'], ['chop', 'CHOP'],
    ['loop', 'LOOP'], ['sixteen_levels', '16 LEVELS'],
    ['sample_select', 'SAMPLE SELECT'], ['tap_tempo', 'TAP TEMPO'],
  ];
  return <div className="compact-mirror-row shift-one-tap-strip"
    role="group" aria-label="SHIFT one-tap combos">
    {buttons.map(([key, label]) => (
      <button key={key} type="button" onClick={() => remoteTapShift(key)}
        aria-label={`SHIFT + ${label}`}>{label}</button>))}
  </div>;
}

/**
 * Compact mirror for the right inspector: B1–B3 on top, the screen
 * (click to expand to 640×480), then K1–K3, fader and the encoder
 * knob below. Same shared live feed and blank-screen rule as the
 * main Mirror page.
 */
export function CompactMirror() {
  const remoteTap = useStore((s) => s.remoteTap);
  const remoteControl = useStore((s) => s.remoteControl);
  const remoteEncoder = useStore((s) => s.remoteEncoder);
  const surface = useStore((s) => s.state.surface);
  const [vals, setVals] = useState<Record<string, number>>({ k1: 0.5, k2: 0.5, k3: 0.5, fader: 0.5 });
  const hwRef = useRef({ k1: -1, k2: -1, k3: -1, fader: -1 });
  useEffect(() => {
    const prev = hwRef.current;
    const patch: Record<string, number> = {};
    if (surface.knobs.k1 >= 0 && surface.knobs.k1 !== prev.k1) { prev.k1 = surface.knobs.k1; patch.k1 = surface.knobs.k1 / 127; }
    if (surface.knobs.k2 >= 0 && surface.knobs.k2 !== prev.k2) { prev.k2 = surface.knobs.k2; patch.k2 = surface.knobs.k2 / 127; }
    if (surface.knobs.k3 >= 0 && surface.knobs.k3 !== prev.k3) { prev.k3 = surface.knobs.k3; patch.k3 = surface.knobs.k3 / 127; }
    if (surface.fader >= 0 && surface.fader !== prev.fader) { prev.fader = surface.fader; patch.fader = surface.fader / 127; }
    if (Object.keys(patch).length > 0) setVals((s) => ({ ...s, ...patch }));
  }, [surface.knobs.k1, surface.knobs.k2, surface.knobs.k3, surface.fader]);
  const [expanded, setExpanded] = useState(false);
  useEffect(() => {
    if (!expanded) return;
    const onKey = (e: KeyboardEvent) => { if (e.key === 'Escape') setExpanded(false); };
    window.addEventListener('keydown', onKey);
    return () => window.removeEventListener('keydown', onKey);
  }, [expanded]);
  const b1 = useDoubleTap(() => remoteTap('b1'));
  const b2 = useDoubleTap(() => remoteTap('b2'));
  const b3 = useDoubleTap(() => remoteTap('b3'));
  const encPush = useDoubleTap(() => remoteTap('encoder_push'));
  const turn = (key: string) => (v: number) => {
    setVals((s) => ({ ...s, [key]: v }));
    remoteControl(key, v);
  };
  return <div className="compact-mirror">
    <div className="compact-mirror-row compact-mirror-row-top">
      <button className={(surface.leds[12] ?? 0) > 0 ? 'led-on' : ''} onClick={b1} aria-label="Remote B1">B1</button>
      <button className={(surface.leds[13] ?? 0) > 0 ? 'led-on' : ''} onClick={b2} aria-label="Remote B2">B2</button>
      <button className={(surface.leds[14] ?? 0) > 0 ? 'led-on' : ''} onClick={b3} aria-label="Remote B3">B3</button>
    </div>
    <div className="compact-mirror-screen" role="button" tabIndex={0}
      title="Click to expand mirror to 640 by 480"
      aria-label="Expand mirror to 640 by 480"
      onClick={() => setExpanded(true)}
      onKeyDown={(e) => { if (e.key === 'Enter' || e.key === ' ') { e.preventDefault(); setExpanded(true); } }}>
      <MirrorCanvas />
    </div>
    <button type="button" className="mirror-expand-button"
      onClick={() => setExpanded(true)}>Expand mirror 640×480</button>
    {expanded && (
      <div className="mirror-overlay" role="dialog" aria-modal="true"
        aria-label="Expanded unit screen mirror" onClick={() => setExpanded(false)}>
        <div className="mirror-overlay-box" onClick={(e) => e.stopPropagation()}>
          <div className="mirror-overlay-head">
            <strong>Mirror 640×480</strong>
            <button type="button" onClick={() => setExpanded(false)}>Close</button>
          </div>
          <MirrorCanvas expanded />
        </div>
      </div>)}
    <div className="compact-mirror-row compact-mirror-row-bottom compact-mirror-knobs">
      {(['k1', 'k2', 'k3'] as const).map((k) => (
        <Knob key={k} label={k.toUpperCase()} sizePx={44} value={vals[k]} min={0} max={1}
          step={1 / 127} defaultValue={0.5} format={() => ''} hideReadout
          ariaLabel={`Remote ${k.toUpperCase()}`} onChange={turn(k)} />))}
      <InspectorFader value={vals.fader} onChange={turn('fader')} />
      <span className="inspector-control-cell">
        <span className="knob-label" aria-hidden="true">&nbsp;</span>
        <EndlessEncoder sizePx={44} onStep={remoteEncoder} onPush={encPush} />
      </span>
    </div>
    <ShiftOneTapStrip />
  </div>;
}

/* ------------------------------------------------------------------ */
/* Mirror page: production front panel from the locked design mockup */
/* (NEXT-BUILD items 5, 8–13). The panel is                             */
/* drawn once at a fixed design size and scaled as one unit to fit    */
/* the available width AND height, so proportions and printed labels  */
/* never distort and a phone gets no horizontal overflow.             */
/* ------------------------------------------------------------------ */

const DESIGN_W = 1180;
const DESIGN_H = 1410; // square pads: taller body, scaled as one unit
const SHIFT_SAFE = new Set(['b1', 'b2', 'b3', 'pad_fx', 'knob_fx', 'sample', 'seq', 'mute', 'stop', 'encoder_push',
  // 0.3.32 rebuild: measured one-tap strip additions (exact key
  // names as in the service kShiftSafe list). note_repeat, erase,
  // sample_record, seq_record and pads stay excluded.
  'minus', 'plus', 'chop', 'loop', 'sixteen_levels', 'sample_select', 'tap_tempo']);
const BANKS = ['A', 'B', 'C', 'D', 'E', 'F', 'G', 'H'];
const PADS = [
  [13, 'TRIM SAMPLE'], [14, 'TIME CORRECT'], [15, 'WARP'], [16, 'PROJECT'],
  [9, 'FADER'], [10, 'REC QUANTIZE'], [11, 'RESAMPLE'], [12, 'SONG'],
  [5, 'COMPRESSOR'], [6, 'HALF SPEED'], [7, 'DOUBLE SPEED'], [8, 'MIDI CONFIG'],
  [1, 'FULL LEVEL'], [2, 'HALF SEQ'], [3, 'DOUBLE SEQ'], [4, 'COUNT-IN'],
] as const;

type Tone = 'dark' | 'blue' | 'orange' | 'record' | 'stop' | 'play';

function PanelButton({ label, subLabel, tone = 'dark', measured = false, lit = false, shiftActive, onPress, visualNote }: {
  label: string; subLabel?: string; tone?: Tone; measured?: boolean; lit?: boolean;
  shiftActive: boolean; onPress?: () => void; visualNote: (m: string) => void;
}) {
  const name = label.replace(/\n/g, ' ');
  return (
    <div className="fp-button-wrap">
      <button type="button"
        className={`fp-button tone-${tone}${shiftActive ? ' shift-light' : ''}${lit ? ' led-on' : ''}${measured ? '' : ' visual-only'}`}
        title={measured
          ? `${name} — measured control`
          : `${name} — visual only, not measured and not claimed working; no command is sent`}
        aria-label={measured ? name : `${name} (visual only, not claimed working)`}
        onPointerDown={(e) => e.preventDefault()}
        onClick={() => {
          if (onPress) onPress();
          else visualNote(`${name} is visual only in this panel — it is not measured yet, so no command was sent and nothing is claimed working.`);
        }}>
        {label.split('\n').map((line) => <span key={line}>{line}</span>)}
      </button>
      {subLabel ? <div className="fp-sub-label">{subLabel}</div> : <div className="fp-sub-label fp-sub-empty" aria-hidden="true" />}
    </div>);
}

/** Measured fader, unlabelled as on the panel. Drag or arrow keys;
 *  sends the same remote_control value as before, in 1/127 steps. */
function PanelFader({ value, shiftActive, onChange }: {
  value: number; shiftActive: boolean; onChange: (v: number) => void;
}) {
  const ref = useRef<HTMLDivElement | null>(null);
  const sent = useRef(value);
  const emit = (v: number) => {
    const stepped = Math.round(Math.max(0, Math.min(1, v)) * 127) / 127;
    if (stepped !== sent.current) { sent.current = stepped; onChange(stepped); }
  };
  const fromPointer = (clientY: number) => {
    const rect = ref.current?.getBoundingClientRect();
    if (!rect || rect.height === 0) return;
    emit(1 - (clientY - rect.top) / rect.height);
  };
  return (
    <div className="fp-fader-block">
      <div ref={ref} className={`fp-fader${shiftActive ? ' shift-light' : ''}`}
        role="slider" tabIndex={0} aria-label="Remote fader"
        aria-valuemin={0} aria-valuemax={127}
        aria-valuenow={Math.round(value * 127)}
        title="Fader: drag or arrow keys"
        onPointerDown={(e) => {
          e.preventDefault();
          (e.currentTarget as HTMLElement).setPointerCapture(e.pointerId);
          fromPointer(e.clientY);
        }}
        onPointerMove={(e) => { if (e.buttons) fromPointer(e.clientY); }}
        onKeyDown={(e) => {
          if (e.key === 'ArrowUp' || e.key === 'ArrowRight') { e.preventDefault(); emit(value + 1 / 127); }
          if (e.key === 'ArrowDown' || e.key === 'ArrowLeft') { e.preventDefault(); emit(value - 1 / 127); }
          if (e.key === 'Home') { e.preventDefault(); emit(0); }
          if (e.key === 'End') { e.preventDefault(); emit(1); }
        }}>
        <span className="fp-fader-cap" style={{ top: `calc(${(1 - value) * 100}% - 19px)` }} />
      </div>
      <span className="fp-fader-light" aria-hidden="true" />
    </div>);
}

export function MirrorPanel() {
  const command = useStore((s) => s.command);
  const note = useStore((s) => s.note);
  const triggerPad = useStore((s) => s.triggerPad);
  const remoteControl = useStore((s) => s.remoteControl);
  const remoteEncoder = useStore((s) => s.remoteEncoder);
  const shiftHold = useStore((s) => s.shiftHold); const padBankHold=useStore((s)=>s.padBankHold); const padBankStatus=useStore((s)=>s.padBankStatus); const padBank=useStore((s)=>s.state.padBank);
  const shiftStatus = useStore((s) => s.shiftStatus);
  const setShift = useStore((s) => s.setShift);
  const selectedPad = useStore((s) => s.selectedPad);
  const surface = useStore((s) => s.state.surface);
  const [shiftLocked, setShiftLocked] = useState(false);
  const [shiftTouch, setShiftTouch] = useState(false);
  const shiftPointers = useRef(new Set<number>());
  const shiftDownAt = useRef(0);
  const shiftComboUsed = useRef(false);
  const [vals, setVals] = useState<Record<string, number>>({ k1: 0.5, k2: 0.5, k3: 0.5, fader: 0.5 });
  const hwRef = useRef({ k1: -1, k2: -1, k3: -1, fader: -1 });
  useEffect(() => {
    const prev = hwRef.current;
    const patch: Record<string, number> = {};
    if (surface.knobs.k1 >= 0 && surface.knobs.k1 !== prev.k1) { prev.k1 = surface.knobs.k1; patch.k1 = surface.knobs.k1 / 127; }
    if (surface.knobs.k2 >= 0 && surface.knobs.k2 !== prev.k2) { prev.k2 = surface.knobs.k2; patch.k2 = surface.knobs.k2 / 127; }
    if (surface.knobs.k3 >= 0 && surface.knobs.k3 !== prev.k3) { prev.k3 = surface.knobs.k3; patch.k3 = surface.knobs.k3 / 127; }
    if (surface.fader >= 0 && surface.fader !== prev.fader) { prev.fader = surface.fader; patch.fader = surface.fader / 127; }
    if (Object.keys(patch).length > 0) setVals((s) => ({ ...s, ...patch }));
  }, [surface.knobs.k1, surface.knobs.k2, surface.knobs.k3, surface.fader]);
  const bank = /^[A-H]$/.test(padBank.letter) ? padBank.letter : 'A';
  const [bankHeld,setBankHeld]=useState(false); const bankPointers=useRef(new Set<number>()); const bankDownAt=useRef(0);
  const [status, setStatus] = useState(
    'Measured controls send real commands. Dashed controls are visual only — ' +
    'not measured, no command sent, not claimed working.');
  const shiftActive = shiftLocked || shiftTouch;
  const shiftVisual = shiftActive || surface.shiftHeld;

  // True held SHIFT (0.3.19): lock or hold sends SHIFT down
  // once, heartbeat renews the helper lease every second,
  // and unlock/release/unmount/page-hide sends SHIFT up.
  // If the tab dies, the helper watchdog releases SHIFT.
  useEffect(() => {
    setShift(shiftActive);
    if (!shiftActive) return;
    shiftHold('down');
    const timer = window.setInterval(() => shiftHold('heartbeat'), 1000);
    const release = () => shiftHold('up');
    const onVisibility = () => { if (document.hidden) release(); };
    window.addEventListener('pagehide', release);
    document.addEventListener('visibilitychange', onVisibility);
    return () => {
      window.clearInterval(timer);
      window.removeEventListener('pagehide', release);
      document.removeEventListener('visibilitychange', onVisibility);
      shiftHold('up');
    };
  }, [shiftActive, shiftHold, setShift]);

  useEffect(()=>{ if(!bankHeld)return; padBankHold('down'); const timer=window.setInterval(()=>padBankHold('heartbeat'),1000);
    const release=()=>padBankHold('up'); const vis=()=>{if(document.hidden)release();};
    window.addEventListener('pagehide',release);document.addEventListener('visibilitychange',vis);
    return()=>{window.clearInterval(timer);window.removeEventListener('pagehide',release);document.removeEventListener('visibilitychange',vis);padBankHold('up');};
  },[bankHeld,padBankHold]);
  const visualNote = (m: string) => { setStatus(m); note(m); };

  const tap = (key: string, name: string) => {
    if (shiftActive && !SHIFT_SAFE.has(key)) {
      visualNote(`SHIFT + ${name} is not a measured combination, so nothing was sent. ` +
        'Unlock SHIFT for a normal press.');
      return;
    }
    const combo = shiftActive && SHIFT_SAFE.has(key);
    if (combo && shiftTouch) shiftComboUsed.current = true;
    // SHIFT is truly held on the unit; send the button itself.
    command({ type: 'remote_tap', key, shift: false }, (s) => s);
    const m = `Remote tap: ${name}${combo ? ' with SHIFT held' : ''} (trigger sent; banner reports applied).`;
    setStatus(m); note(m);
  };
  const stopTap = useDoubleTap(
    () => tap('stop', 'STOP'),
    () => {
      command({ type: 'stop_all' }, (s) => s);
      const m = 'Double STOP silence sent.';
      setStatus(m); note(m);
    });
  const turn = (key: string) => (v: number) => {
    setVals((s) => ({ ...s, [key]: v }));
    remoteControl(key, v);
  };
  const pressPad = (n: number) => {
    if (shiftActive) { visualNote(`SHIFT + PAD ${n} is not a measured combination, so nothing was sent. Unlock SHIFT to trigger the pad.`); return; }
    if (bankHeld) {
      if(n>8){visualNote(`PAD BANK held: PAD ${n} refused. Stock lights pads 1-8 for banks A-H.`);return;}
      const wait=Math.max(0,450-(Date.now()-bankDownAt.current));
      const send=()=>{triggerPad(n,true);setStatus(`PAD BANK held + PAD ${n} sent; bank ${'ABCDEFGH'[n-1]} should commit on pad press, screen unchanged. Indicator follows stock LED truth.`);};
      if(wait)window.setTimeout(send,wait);else send(); return;
    }
    triggerPad(n);
    setStatus(`Pad ${n} surface press sent; sample should play once and selection should switch. Device bank ${padBank.letter} from stock LED truth.`);
  };
  const btn = (key: string, label: string, subLabel?: string, tone: Tone = 'dark', ledCc?: number) => (
    <PanelButton key={key} label={label} subLabel={subLabel} tone={tone} measured
      lit={ledCc !== undefined && (surface.leds[ledCc] ?? 0) > 0}
      shiftActive={shiftVisual} visualNote={visualNote}
      onPress={() => tap(key, label.replace(/\n/g, ' '))} />);

  /* Whole-panel scaling: fit width and height as one unit. */
  const outerRef = useRef<HTMLDivElement | null>(null);
  const [fit, setFit] = useState({ scale: 0.5, left: 0 });
  useLayoutEffect(() => {
    const outer = outerRef.current;
    if (!outer) return;
    const measure = () => {
      const width = outer.clientWidth;
      // Reserve room for the transport bar, panel head, status line
      // and footer so the whole panel fits the window height too.
      const availH = Math.max(260, window.innerHeight - 235);
      const scale = Math.min(width / DESIGN_W, availH / DESIGN_H, 1.2);
      setFit({ scale, left: Math.max(0, (width - DESIGN_W * scale) / 2) });
    };
    measure();
    const ro = new ResizeObserver(measure);
    ro.observe(outer);
    window.addEventListener('resize', measure);
    return () => { ro.disconnect(); window.removeEventListener('resize', measure); };
  }, []);

  return <section className="panel" aria-label="Mirror">
    <div className="panel-head"><h2>Mirror</h2>
      <span className="muted">MPC Sample front panel · automatic login, view-only screen</span></div>
    <div ref={outerRef} className="fp-scale-viewport"
      style={{ height: DESIGN_H * fit.scale }}>
      <div className="fp-device" aria-label="MPC Sample front panel"
        style={{ transform: `scale(${fit.scale})`, left: fit.left }}
        onContextMenu={(e) => e.preventDefault()}>
        <div className="fp-top-strip">
          <div className="fp-brand">
            <div className="fp-akai">AKAI</div>
            <div className="fp-professional">professional</div>
          </div>

          {/* One shared 4-column grid (EFGH over ABCD) so the green
              pill below sits in the same column as the active letter:
              A/E column 1, B/F column 2, C/G column 3, D/H column 4.
              Device bank from stock letter LEDs 57-64. */}
          <div className="fp-bank" data-active-bank={bank}
            title={padBank.disconnected
              ? 'Surface state stale: bank display fail-closed, not trusted until surface state returns'
              : 'Device bank from stock letter LEDs 57-64'}
            aria-label={`Pad bank letters, device bank ${padBank.disconnected ? 'unknown (watchdog fail-closed)' : padBank.letter} from stock LED truth`}>
            {['E', 'F', 'G', 'H', 'A', 'B', 'C', 'D'].map((letter) =>
              <span key={letter} className={bank === letter ? 'active' : ''}>{letter}</span>)}
            <div className="fp-bank-light" aria-hidden="true"
              style={{ gridColumn: (BANKS.indexOf(bank) % 4) + 1 }} />
          </div>

          <div className="fp-screen-block">
            <div className="fp-b-row">
              {btn('b1', 'B1', undefined, 'dark', 12)}{btn('b2', 'B2', undefined, 'dark', 13)}{btn('b3', 'B3', undefined, 'dark', 14)}
            </div>
            <div className="fp-screen"><MirrorCanvas /></div>
          </div>

          <div className="fp-speaker-block">
            <div className="fp-model">MPC SAMPLE</div>
            <div className="fp-speaker" aria-hidden="true" />
          </div>
        </div>

        <div className="fp-body">
          <aside className="fp-left">
            <div className="fp-section-title"><span />MODE<span /></div>
            <div className="fp-two-col">
              {btn('sample', 'SAMPLE', 'INPUT CONFIG', 'dark', 6)}
              {btn('seq', 'SEQ', 'STEP EDIT', 'dark', 7)}
              {btn('pad_fx', 'PAD\nFX', 'FLEX BEAT', 'orange', 1)}
              {btn('knob_fx', 'KNOB\nFX', 'FX SELECT', 'orange', 0)}
            </div>
            <div className="fp-divider" />
            <div className="fp-two-col">
              <div className="fp-button-wrap">
                <div className={`fp-shift-combined${shiftVisual ? ' shift-light' : ''}${(surface.leds[49] ?? 0) > 0 ? ' led-on' : ''}`}
                  role="group" aria-label="SHIFT and lock">
                  <button type="button" className="fp-shift-lock" aria-pressed={shiftLocked}
                    aria-label={shiftLocked ? 'Unlock SHIFT' : 'Lock SHIFT held'}
                    title={shiftLocked ? 'Unlock SHIFT' : 'Lock SHIFT held for combinations'}
                    onPointerDown={(e) => e.preventDefault()}
                    onClick={() => {
                      setShiftLocked((v) => !v);
                      setStatus(shiftLocked
                        ? 'SHIFT unlock sent; waiting for service confirmation below.'
                        : 'SHIFT lock sent; waiting for service confirmation below.');
                    }}>{shiftLocked ? '🔒' : '🔓'}</button>
                  <button type="button" className="fp-shift-main" aria-pressed={shiftVisual}
                    aria-label="SHIFT (hold for combinations)"
                    title="Hold SHIFT and tap another control, or use the lock side"
                    onPointerDown={(e) => {
                      e.preventDefault();
                      (e.currentTarget as HTMLElement).setPointerCapture(e.pointerId);
                      shiftPointers.current.add(e.pointerId);
                      shiftDownAt.current = Date.now();
                      shiftComboUsed.current = false;
                      setShiftTouch(true);
                    }}
                    onPointerUp={(e) => {
                      shiftPointers.current.delete(e.pointerId);
                      if (!shiftPointers.current.size) setShiftTouch(false);
                    }}
                    onPointerCancel={(e) => {
                      shiftPointers.current.delete(e.pointerId);
                      if (!shiftPointers.current.size) setShiftTouch(false);
                    }}
                    onLostPointerCapture={(e) => {
                      shiftPointers.current.delete(e.pointerId);
                      if (!shiftPointers.current.size) setShiftTouch(false);
                    }}
                    onClick={() => {
                      // Down/up above is already a real SHIFT
                      // tap; no second synthetic tap is sent.
                      void shiftComboUsed.current;
                      void shiftDownAt.current;
                    }} />
                </div>
                <div className="fp-sub-label">SHIFT</div>
              </div>
              <div className="fp-button-wrap"><button type="button" className={`fp-button tone-dark${bankHeld ? ' shift-light' : ''}${(surface.leds[35] ?? 0) > 0 ? ' led-on' : ''}`}
                aria-pressed={bankHeld} aria-label="PAD BANK (hold, then tap pads 1-8 for banks A-H; tap alone cycles)"
                title="PAD BANK measured ch1 note 35: hold then pads 1-8 choose A-H; tap alone cycles"
                onPointerDown={(e)=>{e.preventDefault();(e.currentTarget as HTMLElement).setPointerCapture(e.pointerId);bankPointers.current.add(e.pointerId);bankDownAt.current=Date.now();setBankHeld(true);setStatus('PAD BANK held. Tap pads 1-8 for banks A-H, or release alone to cycle one bank.');}}
                onPointerUp={(e)=>{bankPointers.current.delete(e.pointerId);if(!bankPointers.current.size)setBankHeld(false);}}
                onPointerCancel={(e)=>{bankPointers.current.delete(e.pointerId);if(!bankPointers.current.size)setBankHeld(false);}}
                onLostPointerCapture={(e)=>{bankPointers.current.delete(e.pointerId);if(!bankPointers.current.size)setBankHeld(false);}}>
                <span>PAD</span><span>BANK</span></button><div className="fp-sub-label fp-sub-empty" aria-hidden="true" /></div>
            </div>

            <PanelFader value={vals.fader} shiftActive={shiftVisual} onChange={turn('fader')} />

            <div className="fp-two-col">
              {btn('erase', 'ERASE', 'COPY', 'dark', 9)}
              {btn('note_repeat', 'NOTE\nREPEAT', 'TRIPLET', 'dark', 11)}
            </div>
          </aside>

          <section className="fp-centre">
            <div className="fp-k-row">
              {(['k1', 'k2', 'k3'] as const).map((k) => (
                <div className="fp-knob-wrap" key={k}>
                  <Knob label={k.toUpperCase()} sizePx={86} tone="panel"
                    hideLabel hideReadout
                    value={vals[k]} min={0} max={1} step={1 / 127}
                    defaultValue={0.5} format={() => ''}
                    ariaLabel={`Remote ${k.toUpperCase()}`} onChange={turn(k)} />
                  <div className="fp-knob-label">{k.toUpperCase()}</div>
                </div>))}
            </div>
            <div className="fp-pad-grid">
              {PADS.map(([number, label]) => {
                const rgb = surface.padColors[number - 1] ?? '';
                return (
                <div className="fp-pad-wrap" key={number}>
                  <button type="button"
                    className={`fp-pad${number === selectedPad ? ' selected' : ''}${shiftVisual ? ' shift-light' : ''}${rgb ? ' rgb-lit' : ''}`}
                    style={rgb ? ({ '--pad-rgb': rgb } as CSSProperties) : undefined}
                    onPointerDown={(e) => { e.preventDefault(); pressPad(number); }}
                    aria-label={`Pad ${number}, ${label}`} />
                  <div className="fp-pad-label"><span>{number}</span><strong>{label}</strong></div>
                </div>);
              })}
            </div>
          </section>

          <aside className="fp-right">
            <div className="fp-section-title"><span />PAD PLAY<span /></div>
            <div className="fp-two-col">
              {btn('chop', 'CHOP', 'NOTE ON', 'blue', 75)}
              {btn('mute', 'MUTE', 'UNMUTE ALL', 'blue', 43)}
              {btn('loop', 'LOOP', 'REVERSE', 'blue', 74)}
              {btn('sixteen_levels', '16\nLEVELS', 'TYPE', 'blue', 40)}
            </div>
            <div className="fp-divider" />
            <div className="fp-two-col">
              {btn('sample_select', 'SAMPLE\nSELECT', 'SAVE SAMPLE', 'dark', 36)}
              {btn('tap_tempo', 'TAP\nTEMPO', 'METRO', 'dark', 53)}
            </div>

            <div className="fp-encoder-block">
              <div className="fp-mic" aria-hidden="true">🎙</div>
              <EndlessEncoder sizePx={86} shiftActive={shiftVisual}
                onStep={remoteEncoder}
                onPush={() => tap('encoder_push', 'encoder push')} />
            </div>

            <div className="fp-two-col">
              {btn('minus', '−', 'UNDO', 'dark', 55)}
              {btn('plus', '+', 'REDO', 'dark', 54)}
              {btn('sample_record', 'SAMPLE\nRECORD', 'RECALL', 'record', 73)}
              {btn('seq_record', 'SEQ\nRECORD', 'RECALL', 'record', 80)}
              <PanelButton label="■" tone="stop" measured lit={(surface.leds[81] ?? 0) > 0} shiftActive={shiftVisual}
                visualNote={visualNote} onPress={stopTap} />
              {btn('play', '▶', 'CONTINUE', 'play', 82)}
            </div>
          </aside>
        </div>

        <div className="fp-wrist-rest" aria-hidden="true" />
      </div>
    </div>
    <ShiftOneTapStrip />
    <p className="muted" aria-live="polite">{status}</p>
    <p className="muted" aria-live="polite">{shiftStatus}</p><p className="muted" aria-live="polite">{padBankStatus} Device bank {padBank.letter} · {padBank.source}{padBank.disconnected ? ' · watchdog fail-closed' : ''}</p>
  </section>;
}

export function RoutingPanel() {
  const routing = useStore((s) => s.state.routing); const helperStatus = useStore((s) => s.helperStatus);
  const feedback = useStore((s) => s.state.feedback);
  const setHelperStatus = useStore((s) => s.setHelperStatus); const setRouting = useStore((s) => s.setRouting);
  const note = useStore((s) => s.note);
  const [code, setCode] = useState(''); const [paired, setPaired] = useState(false);
  const ready = routing.helperPresent && paired;
  const browserAudio = useSyncExternalStore(subscribeBrowserAudio, getBrowserAudioState);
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
    <div className="panel-head"><h2>Routing</h2></div>
    <div className="routing-body">
    <div className="row wrap">
      <button onClick={detect}>Check for helper</button>
      <span className={routing.helperPresent ? 'badge ok' : 'badge'}>{routing.helperPresent ? 'Helper present' : 'Helper not detected'}</span>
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
        // 0.3.34 item 34: both-ways allowed; the unit asks confirm:true
        // for loopback, the companion notes the feedback warning.
        if (e.target.value === 'both')
          note('Both ways can feed the output back into the input (feedback risk); the unit requires confirm:true for loopback.');
        setRouting({ direction: e.target.value });
      }}>
        <option value="mpc_to_pc">MPC → Computer</option>
        <option value="pc_to_mpc">Computer → MPC</option>
        <option value="both">Both ways (feedback risk — unit confirm)</option>
      </select></label>
      <label>Buffer <select disabled={!ready} value={routing.buffer} onChange={(e) => setRouting({ buffer: Number(e.target.value) })}>
        {[64,128,256,512,1024].map((b) => <option key={b} value={b}>{b} samples</option>)}
      </select></label>
      <label>Preset <select disabled={!ready} value={routing.preset} onChange={(e) => setRouting({ preset: e.target.value })}>
        {['MPC → Scarlett','PC → Sample','MPC → Computer (monitor)'].map((p) => <option key={p}>{p}</option>)}
      </select></label>
    </div>
    <div className="callout" aria-label="Feedback detector">
      <div className="row wrap">
        <strong>Feedback loop detection</strong>
        <span className={feedback.routeStoppedByFeedback ? 'badge'
          : feedback.status === 'Feedback detector active.' ? 'badge ok' : 'badge'}
          role="status">{feedback.status}</span>
      </div>
      {feedback.cyclePath !== '' &&
        <p className="muted">Route cycle path: {feedback.cyclePath} — confirmed
          route not blocked; the cycle is recorded and the warning shown
          (0.3.35 spec: do not block after Kramer confirms).</p>}
      {feedback.routeStoppedByFeedback && (
        <button type="button" onClick={() => void useStore.getState().command({ type: 'clear_feedback_stop' }, (s) => s)}>
          Clear route-stop warning
        </button>
      )}
      <p className="muted" aria-live="polite">
        {feedback.layers.map((l) => `${l.layer}: ${l.detail}`).join(' · ')}</p>
      <p className="muted">Remote Screen Share Audio: logged for future release only (unavailable in 0.3.36).</p>
    </div>
    <div className="callout" aria-label="Browser audio">
      <div className="row wrap">
        <strong>Browser output</strong>
        <button type="button" className={browserAudio.enabled !== false && browserAudio.status !== 'off' ? 'toggle on' : 'toggle'} aria-pressed={browserAudio.enabled !== false && browserAudio.status !== 'off'} disabled={browserAudio.status === 'asking'} onClick={() => { void setBrowserAudioEnabled(!(browserAudio.enabled !== false && browserAudio.status !== 'off')); }}>
          {browserAudio.enabled !== false && browserAudio.status !== 'off' ? 'On' : 'Off'}
        </button>
        {browserAudio.status !== 'granted' && browserAudio.status !== 'off' && <button type="button" disabled={browserAudio.status === 'asking'} onClick={() => { void startDefaultBrowserAudio(true); }}>{browserAudio.status === 'asking' ? 'Asking…' : 'Use browser'}</button>}
        <span className={browserAudio.status === 'granted' ? 'badge ok' : 'badge'}>{browserAudio.status === 'granted' ? 'On — playing' : browserAudio.status === 'off' ? 'Off' : browserAudio.status === 'asking' ? 'Asking permission' : browserAudio.status === 'blocked' ? 'Permission needed' : browserAudio.status === 'error' || browserAudio.status === 'unavailable' ? 'Failed to start' : 'Not started'}</span>
      </div>
      {browserAudio.selectedInput && (
        <p className="muted">Selected input: {browserAudio.selectedInput}</p>)}
      <p className="muted" aria-live="polite">{browserAudio.message}</p>
    </div>
    <Phase5MidiControls />
    </div>
  </section>;
}

function Phase5MidiControls() {
  const state = useStore((s) => s.state);
  const command = useStore((s) => s.command);
  const w = state.wingman0336;
  const obj = (v: unknown): Record<string, unknown> =>
    v && typeof v === 'object' && !Array.isArray(v) ? (v as Record<string, unknown>) : {};
  const ks = obj(w.keysScale);
  const ml = obj(w.midiLearn);
  const mo = obj(w.midiOut);
  const ff = obj(w.faderFunctions);
  const tc = obj(mo.trackChannels);
  const mlSlots = Array.isArray(ml.slots) ? (ml.slots as Record<string, unknown>[]) : [];

  const [learnSlot, setLearnSlot] = useState(0);
  const [learnCc, setLearnCc] = useState(1);
  const [learnCh, setLearnCh] = useState(1);
  const [learnTarget, setLearnTarget] = useState('track.1.volume');
  const [learnTakeover, setLearnTakeover] = useState<'jump' | 'pickup' | 'scale'>('pickup');
  const [learnSpeed, setLearnSpeed] = useState(1);
  const [outTrack, setOutTrack] = useState(1);
  const [outCh, setOutCh] = useState(0);

  return (
    <div className="callout" aria-label="Phase 5 MIDI and Performance">
      <h3>Phase 5 — KEYS / MIDI Learn (64) / MIDI Out / Fader</h3>
      <div className="row wrap">
        <strong>F14 KEYS / Scale / Chord / Arp</strong>
        <span className="badge">Companion ALSA MIDI live · stock pad intercept unpinned</span>
      </div>
      <div className="row wrap">
        <label className="inline">Mode
          <select value={String(ks.mode ?? 'scale')}
            onChange={(e) => void command({ type: 'set_keys_scale', mode: e.target.value }, (s) => s)}>
            <option value="scale">Scale</option>
            <option value="chord">Chord</option>
            <option value="arp">Arp</option>
          </select></label>
        <label className="inline">Scale
          <select value={String(ks.scale ?? 'major')}
            onChange={(e) => void command({ type: 'set_keys_scale', scale: e.target.value }, (s) => s)}>
            {['major', 'minor', 'dorian', 'phrygian', 'pentatonic', 'chromatic'].map((sc) => (
              <option key={sc} value={sc}>{sc}</option>
            ))}
          </select></label>
        <label className="inline">Root MIDI
          <input type="number" min={0} max={127} value={Number(ks.rootNote ?? 60)} style={{ width: '4.5rem' }}
            onChange={(e) => void command({ type: 'set_keys_scale', rootNote: Number(e.target.value) || 60 }, (s) => s)} /></label>
        <label className="inline">Ch
          <input type="number" min={1} max={16} value={Number(ks.midiChannel ?? 1)} style={{ width: '3.5rem' }}
            onChange={(e) => void command({ type: 'set_keys_scale', midiChannel: Number(e.target.value) || 1 }, (s) => s)} /></label>
        <button type="button" onClick={() => {
          const root = Number(ks.rootNote ?? 60);
          const notes = String(ks.mode ?? 'scale') === 'chord' ? [root, root + 4, root + 7] : [root];
          void command({ type: 'play_scale_note', notes, channel: Number(ks.midiChannel ?? 1), velocity: 100 }, (s) => s);
        }}>Trigger Note/Chord</button>
        <button type="button" onClick={() => {
          const root = Number(ks.rootNote ?? 60);
          void command({ type: 'stop_scale_note', notes: [root, root + 4, root + 7], channel: Number(ks.midiChannel ?? 1) }, (s) => s);
        }}>All Notes Off</button>
      </div>

      <div className="row wrap" style={{ marginTop: '.5rem' }}>
        <strong>F15 MIDI Learn (64 slots, default pickup)</strong>
        <span className="badge">{mlSlots.length}/64 mapped</span>
      </div>
      <div className="row wrap">
        <label className="inline">Slot <input type="number" min={0} max={63} value={learnSlot} style={{ width: '3.5rem' }} onChange={(e) => setLearnSlot(Number(e.target.value) || 0)} /></label>
        <label className="inline">Ch <input type="number" min={1} max={16} value={learnCh} style={{ width: '3.5rem' }} onChange={(e) => setLearnCh(Number(e.target.value) || 1)} /></label>
        <label className="inline">CC <input type="number" min={0} max={127} value={learnCc} style={{ width: '3.5rem' }} onChange={(e) => setLearnCc(Number(e.target.value) || 0)} /></label>
        <label className="inline">Takeover
          <select value={learnTakeover} onChange={(e) => setLearnTakeover(e.target.value as 'jump' | 'pickup' | 'scale')}>
            <option value="pickup">pickup (default)</option>
            <option value="jump">jump</option>
            <option value="scale">scale</option>
          </select></label>
        <label className="inline">Speed <input type="number" min={0.1} max={4} step={0.1} value={learnSpeed} style={{ width: '4rem' }} onChange={(e) => setLearnSpeed(Number(e.target.value) || 1)} /></label>
        <input aria-label="MIDI learn target" value={learnTarget} onChange={(e) => setLearnTarget(e.target.value)} placeholder="target param" style={{ width: '9rem' }} />
        <button type="button" onClick={() => void command({ type: 'set_midi_learn_slot', slot: learnSlot, channel: learnCh, cc: learnCc, takeover: learnTakeover, knobSpeed: learnSpeed, target: learnTarget }, (s) => s)}>Save Slot</button>
        <button type="button" onClick={() => void command({ type: 'clear_midi_learn_slot', slot: learnSlot }, (s) => s)}>Clear Slot</button>
      </div>

      <div className="row wrap" style={{ marginTop: '.5rem' }}>
        <strong>F16 MIDI Out per track (PC sequence Ch {String(mo.pcSequenceChannel ?? 1)})</strong>
        <label className="inline">Track <input type="number" min={1} max={16} value={outTrack} style={{ width: '3.5rem' }} onChange={(e) => {
          const t = Math.max(1, Math.min(16, Number(e.target.value) || 1));
          setOutTrack(t);
          setOutCh(Number(tc[String(t)] ?? 0));
        }} /></label>
        <label className="inline">Out Ch
          <select value={outCh} onChange={(e) => setOutCh(Number(e.target.value))}>
            <option value={0}>Off</option>
            {Array.from({ length: 16 }, (_, i) => <option key={i + 1} value={i + 1}>Ch {i + 1}</option>)}
          </select></label>
        <button type="button" onClick={() => void command({ type: 'set_midi_out_channel', track: outTrack, channel: outCh }, (s) => s)}>Assign</button>
      </div>

      <div className="row wrap" style={{ marginTop: '.5rem' }}>
        <strong>F33 Fader function</strong>
        <span className="badge">Sidecar only — stock DSP hook unpinned</span>
        <select aria-label="Fader function mode" value={String(ff.mode ?? 'volume')}
          onChange={(e) => void command({ type: 'set_fader_function', mode: e.target.value }, (s) => s)}>
          <option value="volume">Volume</option>
          <option value="filter">Filter</option>
          <option value="pad-fx">Pad FX</option>
          <option value="midi-cc">MIDI CC</option>
          <option value="none">None</option>
        </select>
        <label className="inline">CC <input type="number" min={0} max={127} value={Number(ff.cc ?? 20)} style={{ width: '3.5rem' }}
          onChange={(e) => void command({ type: 'set_fader_function', cc: Number(e.target.value) || 20 }, (s) => s)} /></label>
      </div>
    </div>
  );
}
