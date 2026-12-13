import { useRef } from 'react';

/**
 * Double-tap detection for companion buttons, mirroring device
 * double-press behaviour. Single action fires immediately (no added
 * latency); a second press within 350 ms fires the double action
 * instead of repeating the single. Buttons with no device double
 * action pass no onDouble: the second press is a safe no-op.
 */
export function useDoubleTap(onSingle: () => void, onDouble?: () => void) {
  const last = useRef(0);
  return () => {
    const now = Date.now();
    if (now - last.current < 350) {
      last.current = 0;
      onDouble?.();
      return;
    }
    last.current = now;
    onSingle();
  };
}
