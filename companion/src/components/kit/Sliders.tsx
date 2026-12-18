import { useRef, type KeyboardEvent, type PointerEvent } from 'react';

const clamp = (v: number, lo: number, hi: number) => Math.max(lo, Math.min(hi, v));

export interface SliderProps {
  value: number;
  min?: number;
  max?: number;
  step?: number;
  label?: string;
  ariaLabel?: string;
  disabled?: boolean;
  showReadout?: boolean;
  format?: (v: number) => string;
  className?: string;
  onChange: (value: number) => void;
  onCommit?: (value: number) => void;
}

function snapValue(raw: number, min: number, max: number, step: number): number {
  const stepped = step > 0 ? Math.round((raw - min) / step) * step + min : raw;
  return clamp(Math.round(stepped * 1e6) / 1e6, min, max);
}

/**
 * HorizontalSlider: drag left and right, touch drag, keyboard arrows when focused.
 * Separate Component Kit control from VerticalSlider.
 */
export function HorizontalSlider({
  value,
  min = 0,
  max = 100,
  step = 1,
  label,
  ariaLabel,
  disabled = false,
  showReadout = true,
  format,
  className = '',
  onChange,
  onCommit,
}: SliderProps) {
  const trackRef = useRef<HTMLDivElement | null>(null);
  const dragging = useRef(false);
  const lastVal = useRef(value);
  const range = Math.max(1e-9, max - min);
  const pct = clamp(((value - min) / range) * 100, 0, 100);

  const updateFromClientX = (clientX: number, commit: boolean) => {
    const el = trackRef.current;
    if (!el || disabled) return;
    const rect = el.getBoundingClientRect();
    const frac = rect.width > 0 ? clamp((clientX - rect.left) / rect.width, 0, 1) : 0;
    const next = snapValue(min + frac * range, min, max, step);
    lastVal.current = next;
    if (next !== value) onChange(next);
    if (commit && onCommit) onCommit(next);
  };

  const onPointerDown = (e: PointerEvent<HTMLDivElement>) => {
    if (disabled) return;
    e.preventDefault();
    dragging.current = true;
    e.currentTarget.setPointerCapture(e.pointerId);
    updateFromClientX(e.clientX, false);
  };

  const onPointerMove = (e: PointerEvent<HTMLDivElement>) => {
    if (!dragging.current || disabled) return;
    updateFromClientX(e.clientX, false);
  };

  const onPointerUp = (e: PointerEvent<HTMLDivElement>) => {
    if (!dragging.current) return;
    dragging.current = false;
    if (e.currentTarget.hasPointerCapture(e.pointerId)) {
      e.currentTarget.releasePointerCapture(e.pointerId);
    }
    updateFromClientX(e.clientX, true);
  };

  const onKeyDown = (e: KeyboardEvent<HTMLDivElement>) => {
    if (disabled) return;
    const coarse = Math.max(step, range / 10);
    let next = value;
    if (e.key === 'ArrowRight' || e.key === 'ArrowUp') next = value + step;
    else if (e.key === 'ArrowLeft' || e.key === 'ArrowDown') next = value - step;
    else if (e.key === 'PageUp') next = value + coarse;
    else if (e.key === 'PageDown') next = value - coarse;
    else if (e.key === 'Home') next = min;
    else if (e.key === 'End') next = max;
    else return;
    e.preventDefault();
    const snapped = snapValue(next, min, max, step);
    onChange(snapped);
    onCommit?.(snapped);
  };

  const readout = format ? format(value) : `${Math.round(value)}`;

  return (
    <div className={`kit-hslider-wrap ${className}`.trim()}>
      {label && <span className="kit-slider-label">{label}</span>}
      <div
        ref={trackRef}
        role="slider"
        tabIndex={disabled ? -1 : 0}
        aria-orientation="horizontal"
        aria-label={ariaLabel ?? label ?? 'Horizontal slider'}
        aria-valuemin={min}
        aria-valuemax={max}
        aria-valuenow={value}
        aria-disabled={disabled || undefined}
        className={`kit-hslider${disabled ? ' disabled' : ''}`}
        onPointerDown={onPointerDown}
        onPointerMove={onPointerMove}
        onPointerUp={onPointerUp}
        onPointerCancel={onPointerUp}
        onKeyDown={onKeyDown}
      >
        <div className="kit-hslider-track">
          <div className="kit-hslider-fill" style={{ width: `${pct}%` }} />
          <div className="kit-hslider-thumb" style={{ left: `${pct}%` }} />
        </div>
      </div>
      {showReadout && <span className="kit-slider-readout">{readout}</span>}
    </div>
  );
}

/**
 * VerticalSlider: drag up and down, touch drag, keyboard arrows when focused.
 * Separate Component Kit control from HorizontalSlider.
 */
export function VerticalSlider({
  value,
  min = 0,
  max = 100,
  step = 1,
  label,
  ariaLabel,
  disabled = false,
  showReadout = true,
  format,
  className = '',
  heightPx = 120,
  onChange,
  onCommit,
}: SliderProps & { heightPx?: number }) {
  const trackRef = useRef<HTMLDivElement | null>(null);
  const dragging = useRef(false);
  const range = Math.max(1e-9, max - min);
  const pct = clamp(((value - min) / range) * 100, 0, 100);

  const updateFromClientY = (clientY: number, commit: boolean) => {
    const el = trackRef.current;
    if (!el || disabled) return;
    const rect = el.getBoundingClientRect();
    const frac = rect.height > 0 ? clamp(1 - (clientY - rect.top) / rect.height, 0, 1) : 0;
    const next = snapValue(min + frac * range, min, max, step);
    if (next !== value) onChange(next);
    if (commit && onCommit) onCommit(next);
  };

  const onPointerDown = (e: PointerEvent<HTMLDivElement>) => {
    if (disabled) return;
    e.preventDefault();
    dragging.current = true;
    e.currentTarget.setPointerCapture(e.pointerId);
    updateFromClientY(e.clientY, false);
  };

  const onPointerMove = (e: PointerEvent<HTMLDivElement>) => {
    if (!dragging.current || disabled) return;
    updateFromClientY(e.clientY, false);
  };

  const onPointerUp = (e: PointerEvent<HTMLDivElement>) => {
    if (!dragging.current) return;
    dragging.current = false;
    if (e.currentTarget.hasPointerCapture(e.pointerId)) {
      e.currentTarget.releasePointerCapture(e.pointerId);
    }
    updateFromClientY(e.clientY, true);
  };

  const onKeyDown = (e: KeyboardEvent<HTMLDivElement>) => {
    if (disabled) return;
    const coarse = Math.max(step, range / 10);
    let next = value;
    if (e.key === 'ArrowUp' || e.key === 'ArrowRight') next = value + step;
    else if (e.key === 'ArrowDown' || e.key === 'ArrowLeft') next = value - step;
    else if (e.key === 'PageUp') next = value + coarse;
    else if (e.key === 'PageDown') next = value - coarse;
    else if (e.key === 'Home') next = min;
    else if (e.key === 'End') next = max;
    else return;
    e.preventDefault();
    const snapped = snapValue(next, min, max, step);
    onChange(snapped);
    onCommit?.(snapped);
  };

  const readout = format ? format(value) : `${Math.round(value)}`;

  return (
    <div className={`kit-vslider-wrap ${className}`.trim()}>
      {label && <span className="kit-slider-label">{label}</span>}
      <div
        ref={trackRef}
        role="slider"
        tabIndex={disabled ? -1 : 0}
        aria-orientation="vertical"
        aria-label={ariaLabel ?? label ?? 'Vertical slider'}
        aria-valuemin={min}
        aria-valuemax={max}
        aria-valuenow={value}
        aria-disabled={disabled || undefined}
        className={`kit-vslider${disabled ? ' disabled' : ''}`}
        style={{ height: `${heightPx}px` }}
        onPointerDown={onPointerDown}
        onPointerMove={onPointerMove}
        onPointerUp={onPointerUp}
        onPointerCancel={onPointerUp}
        onKeyDown={onKeyDown}
      >
        <div className="kit-vslider-track">
          <div className="kit-vslider-fill" style={{ height: `${pct}%` }} />
          <div className="kit-vslider-thumb" style={{ bottom: `${pct}%` }} />
        </div>
      </div>
      {showReadout && <span className="kit-slider-readout">{readout}</span>}
    </div>
  );
}
