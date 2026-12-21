import { useState } from 'react';
import { DEFAULT_TRACK_COLOR, PALETTE_70 } from '../palette';

export function PalettePicker({
  label,
  value,
  onSelect,
  defaultOpen = false,
}: {
  label: string;
  value: string;
  onSelect: (hex: string) => void;
  defaultOpen?: boolean;
}) {
  const [open, setOpen] = useState(defaultOpen);
  const activeHex = (value || DEFAULT_TRACK_COLOR).toUpperCase();

  return (
    <div className="wq-palette-picker">
      <button
        type="button"
        className="wq-palette-toggle"
        aria-expanded={open}
        onClick={() => setOpen((o) => !o)}
      >
        <span className="wq-palette-arrow" aria-hidden="true">{open ? '▾' : '▸'}</span>
        <span>{label}</span>
        <span
          className="wq-palette-preview"
          style={{ background: activeHex }}
          aria-hidden="true"
        />
      </button>
      {open && (
        <div className="wq-palette-grid" role="listbox" aria-label={label}>
          {PALETTE_70.map((hex) => {
            const selected = hex.toUpperCase() === activeHex;
            return (
              <button
                key={hex}
                type="button"
                role="option"
                aria-selected={selected}
                aria-label={hex}
                className={`wq-palette-swatch${selected ? ' selected' : ''}`}
                style={{ background: hex }}
                onClick={() => onSelect(hex)}
              />
            );
          })}
        </div>
      )}
    </div>
  );
}
