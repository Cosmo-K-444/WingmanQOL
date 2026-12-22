import { useEffect, useRef } from 'react';

/**
 * WingmanQOL knob — design A (arc + pointer), own component.
 *
 * Sizes: 45px standard, 35px small (mixer strips).
 * Behaviour:
 * - mouse wheel: one step per notch; Shift = fine (step / 10)
 * - vertical drag: full range over ~160px; Shift = fine (x0.1)
 * - double-click: reset to defaultValue (or centre/min)
 * - keyboard when focused: arrows step, Shift+arrows fine,
 *   PageUp/PageDown coarse, Home/End min/max
 * - bipolar (pan/tune): arc grows from centre, centre tick shown
 * Value readout is rendered under the knob; label above.
 */
export interface KnobProps {
  label: string;
  value: number;
  min: number;
  max: number;
  step?: number;
  defaultValue?: number;
  size?: 'standard' | 'small';
  /** Explicit rendered diameter in px (front-panel / inspector).
   *  The pointer and arc are drawn in an SVG viewBox, so they scale
   *  with this size instead of using fixed-pixel offsets. */
  sizePx?: number;
  hideLabel?: boolean;
  hideReadout?: boolean;
  tone?: 'dark' | 'panel';
  bipolar?: boolean;
  format?: (v: number) => string;
  onChange: (v: number) => void;
  onCommit?: (v: number) => void;
  disabled?: boolean;
  ariaLabel?: string;
}

const clamp = (v: number, lo: number, hi: number) =>
  Math.max(lo, Math.min(hi, v));

// Bounded-knob geometry: minimum at 7:00, centre at 12:00,
// maximum at 5:00. Angles are clockwise from 12:00, so this is
// a 300-degree sweep from -150 degrees through 0 to +150.
const START = -150;
const SWEEP = 300;
function polar(cx: number, cy: number, r: number, deg: number) {
  const rad = ((deg - 90) * Math.PI) / 180;
  return [cx + r * Math.cos(rad), cy + r * Math.sin(rad)] as const;
}
function arcPath(cx: number, cy: number, r: number, fromDeg: number, toDeg: number) {
  if (Math.abs(toDeg - fromDeg) < 0.01) return '';
  const [x1, y1] = polar(cx, cy, r, fromDeg);
  const [x2, y2] = polar(cx, cy, r, toDeg);
  const large = Math.abs(toDeg - fromDeg) > 180 ? 1 : 0;
  const sweepFlag = toDeg > fromDeg ? 1 : 0;
  return `M ${x1.toFixed(2)} ${y1.toFixed(2)} A ${r} ${r} 0 ${large} ${sweepFlag} ${x2.toFixed(2)} ${y2.toFixed(2)}`;
}

export default function Knob({
  label, value, min, max, step, defaultValue, size = 'standard',
  bipolar = false, format, onChange, onCommit, disabled = false, ariaLabel,
  sizePx, hideLabel = false, hideReadout = false, tone = 'dark',
}: KnobProps) {
  const px = sizePx ?? (size === 'small' ? 35 : 45);
  const range = max - min;
  const fineStep = step ?? range / 100;
  const reset = defaultValue ?? (bipolar ? (min + max) / 2 : min);
  const frac = range > 0 ? clamp((value - min) / range, 0, 1) : 0;
  const angle = START + frac * SWEEP;
  const centreAngle = START + SWEEP / 2;
  const drag = useRef<{ y: number; value: number; last: number } | null>(null);
  const knobRef = useRef<HTMLDivElement | null>(null);

  const emit = (v: number, commit = false) => {
    if (disabled) return;
    const snapped = step
      ? Math.round((v - min) / step) * step + min
      : v;
    const next = clamp(Math.round(snapped * 1e6) / 1e6, min, max);
    if (next !== value) onChange(next);
    if (commit && onCommit) onCommit(next);
    if (drag.current) drag.current.last = next;
  };

  // Latest props for the wheel listener, which is registered once (below)
  // and must never act on a stale value/onChange.
  const latest = useRef({ value, min, max, step, onChange, onCommit, disabled });
  useEffect(() => {
    latest.current = { value, min, max, step, onChange, onCommit, disabled };
  });

  // Wheel: React attaches onWheel as a passive listener, so its
  // preventDefault() is ignored and the page scrolls instead of (or as
  // well as) the knob turning. Register a non-passive listener directly,
  // in the capture phase so it runs before any scrollable ancestor, and
  // stop the event there. The SVG also has pointer-events:none (styles.css)
  // so wheel events always target this div, never an SVG child.
  useEffect(() => {
    const el = knobRef.current;
    if (!el) return;
    const onWheel = (e: WheelEvent) => {
      e.preventDefault();
      e.stopPropagation();
      if (e.deltaY === 0) return;
      const p = latest.current;
      if (p.disabled) return;
      const rangeNow = p.max - p.min;
      const fineStepNow = p.step ?? rangeNow / 100;
      const dir = e.deltaY < 0 ? 1 : -1;
      // One wheel notch = ~1/50 of the range (at least one step);
      // Shift is fine control at a tenth of that.
      const wheelStep = Math.max(fineStepNow, rangeNow / 50);
      const raw = p.value + dir * wheelStep * (e.shiftKey ? 0.1 : 1);
      const snapped = p.step
        ? Math.round((raw - p.min) / p.step) * p.step + p.min
        : raw;
      const next = clamp(Math.round(snapped * 1e6) / 1e6, p.min, p.max);
      if (next !== p.value) {
        p.onChange(next);
        if (p.onCommit) p.onCommit(next);
      }
    };
    el.addEventListener('wheel', onWheel, { passive: false, capture: true });
    return () => el.removeEventListener('wheel', onWheel, { capture: true });
  }, []);

  const c = px / 2;
  const rArc = c - 3;
  const rBody = c - 7;
  const [pxx, pyy] = polar(c, c, rBody - 2, angle);
  const [ix, iy] = polar(c, c, rBody * 0.45, angle);
  const [ctx1, cty1] = polar(c, c, rArc + 1.5, centreAngle);
  const [ctx2, cty2] = polar(c, c, rArc - 3.5, centreAngle);
  const readout = format ? format(value) : String(Math.round(value * 100) / 100);

  return (
    <div className={`knob-wrap knob-${size}`}>
      {!hideLabel && <span className="knob-label">{label}</span>}
      <div
        ref={knobRef}
        className={`knob${disabled ? ' disabled' : ''}`}
        role="slider"
        tabIndex={disabled ? -1 : 0}
        aria-disabled={disabled || undefined}
        aria-label={ariaLabel ?? label}
        aria-valuemin={min}
        aria-valuemax={max}
        aria-valuenow={Math.round(value * 1000) / 1000}
        aria-valuetext={readout}
        title={disabled ? `${label}: ${readout}` : `${label}: ${readout} — wheel or drag, Shift for fine, double-click to reset`}
        style={{ width: px, height: px, maxWidth: '100%', opacity: disabled ? 0.42 : 1, cursor: disabled ? 'not-allowed' : 'ns-resize' }}
        onPointerDown={(e) => {
          if (disabled) return;
          (e.currentTarget as HTMLElement).setPointerCapture(e.pointerId);
          drag.current = { y: e.clientY, value, last: value };
        }}
        onPointerMove={(e) => {
          if (!drag.current || disabled) return;
          const dy = drag.current.y - e.clientY;
          const scale = (range / 160) * (e.shiftKey ? 0.1 : 1);
          emit(drag.current.value + dy * scale, false);
        }}
        onPointerUp={() => {
          if (drag.current && !disabled && onCommit && drag.current.last !== drag.current.value) {
            onCommit(drag.current.last);
          }
          drag.current = null;
        }}
        onPointerCancel={() => { drag.current = null; }}
        onDoubleClick={() => emit(reset, true)}
        onKeyDown={(e) => {
          if (disabled) return;
          const fine = e.shiftKey ? 0.1 : 1;
          switch (e.key) {
            case 'ArrowUp': case 'ArrowRight':
              e.preventDefault(); emit(value + fineStep * fine, true); break;
            case 'ArrowDown': case 'ArrowLeft':
              e.preventDefault(); emit(value - fineStep * fine, true); break;
            case 'PageUp':
              e.preventDefault(); emit(value + fineStep * 10, true); break;
            case 'PageDown':
              e.preventDefault(); emit(value - fineStep * 10, true); break;
            case 'Home': e.preventDefault(); emit(min, true); break;
            case 'End': e.preventDefault(); emit(max, true); break;
            default: break;
          }
        }}
      >
        <svg width="100%" height="100%" viewBox={`0 0 ${px} ${px}`} aria-hidden>
          <path d={arcPath(c, c, rArc, START, START + SWEEP)}
            fill="none" stroke={tone === 'panel' ? '#b3aa99' : '#313949'} strokeWidth={Math.max(2, px * 0.045)} strokeLinecap="round" />
          <path
            d={bipolar
              ? arcPath(c, c, rArc, Math.min(centreAngle, angle), Math.max(centreAngle, angle))
              : arcPath(c, c, rArc, START, angle)}
            fill="none" stroke={tone === 'panel' ? '#c84b24' : '#f5c542'} strokeWidth={Math.max(2, px * 0.045)} strokeLinecap="round" />
          {bipolar && (
            <line x1={ctx1} y1={cty1} x2={ctx2} y2={cty2}
              stroke="#98a3b6" strokeWidth={1.5} />
          )}
          <circle cx={c} cy={c} r={rBody} fill={tone === 'panel' ? '#2b2e34' : '#222836'} stroke={tone === 'panel' ? '#777064' : '#313949'} strokeWidth={Math.max(1, px * 0.02)} />
          <line x1={ix} y1={iy} x2={pxx} y2={pyy}
            stroke="#e6ebf4" strokeWidth={Math.max(1.5, px * 0.04)} strokeLinecap="round" />
        </svg>
      </div>
      {!hideReadout && <span className="knob-value">{readout}</span>}
    </div>
  );
}
