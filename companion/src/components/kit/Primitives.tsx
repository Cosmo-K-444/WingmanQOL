import type { ButtonHTMLAttributes, InputHTMLAttributes, ReactNode, SelectHTMLAttributes } from 'react';

export type KitButtonVariant =
  | 'normal'
  | 'primary'
  | 'danger'
  | 'toggle'
  | 'small'
  | 'nudge'
  | 'sidebar-page'
  | 'follow-unit'
  | 'song-play'
  | 'menu-item'
  | 'banner-dismiss'
  | 'connect'
  | 'link-style';

export interface KitButtonProps extends ButtonHTMLAttributes<HTMLButtonElement> {
  variant?: KitButtonVariant;
  active?: boolean;
  selected?: boolean;
}

export function KitButton({
  variant = 'normal',
  active = false,
  selected = false,
  className = '',
  type = 'button',
  ...rest
}: KitButtonProps) {
  const classes = [
    'kit-btn',
    `kit-btn-${variant}`,
    variant === 'primary' ? 'primary' : '',
    variant === 'danger' ? 'danger' : '',
    variant === 'toggle' ? 'toggle' : '',
    variant === 'link-style' ? 'linkish' : '',
    variant === 'banner-dismiss' ? 'banner-dismiss' : '',
    variant === 'connect' ? 'connect-button' : '',
    variant === 'sidebar-page' || variant === 'follow-unit' ? 'sidebar-page' : '',
    active ? 'on active' : '',
    selected ? 'selected' : '',
    className,
  ]
    .filter(Boolean)
    .join(' ');
  return <button type={type} className={classes} {...rest} />;
}

export function KitBadge({
  tone = 'neutral',
  children,
  title,
  className = '',
}: {
  tone?: 'neutral' | 'ok' | 'warn' | 'error';
  children: ReactNode;
  title?: string;
  className?: string;
}) {
  const cls = tone === 'ok' ? 'badge ok' : tone === 'warn' || tone === 'error' ? 'badge warn-badge' : 'badge';
  return (
    <span className={`${cls} ${className}`.trim()} title={title}>
      {children}
    </span>
  );
}

export function KitBanner({
  tone = 'warn',
  children,
  onDismiss,
  className = '',
}: {
  tone?: 'ok' | 'warn' | 'error';
  children: ReactNode;
  onDismiss?: () => void;
  className?: string;
}) {
  if (tone === 'ok') return null;
  return (
    <div className={`applied-banner ${tone} ${className}`.trim()} role="status" aria-live="polite">
      <span>{children}</span>
      {onDismiss && (
        <KitButton variant="banner-dismiss" onClick={onDismiss} aria-label="Dismiss">
          ×
        </KitButton>
      )}
    </div>
  );
}

export function KitCard({
  children,
  ariaLabel,
  className = '',
}: {
  children: ReactNode;
  ariaLabel?: string;
  className?: string;
}) {
  return (
    <section className={`panel kit-card ${className}`.trim()} aria-label={ariaLabel}>
      {children}
    </section>
  );
}

export function KitTypography({
  variant = 'body',
  children,
  title,
  className = '',
}: {
  variant?: 'display' | 'heading' | 'subheading' | 'body' | 'muted' | 'micro';
  children: ReactNode;
  title?: string;
  className?: string;
}) {
  if (variant === 'display') return <h1 className={`kit-type-display ${className}`.trim()} title={title}>{children}</h1>;
  if (variant === 'heading') return <h2 className={className} title={title}>{children}</h2>;
  if (variant === 'subheading') return <h3 className={className} title={title}>{children}</h3>;
  if (variant === 'micro') return <span className={`kit-type-micro ${className}`.trim()} title={title}>{children}</span>;
  if (variant === 'muted') return <span className={`muted ${className}`.trim()} title={title}>{children}</span>;
  return <span className={className} title={title}>{children}</span>;
}

export function KitTextInput(props: InputHTMLAttributes<HTMLInputElement>) {
  return <input type="text" {...props} />;
}

export function KitNumberInput(props: InputHTMLAttributes<HTMLInputElement>) {
  return <input type="number" {...props} />;
}

export function KitSelect(props: SelectHTMLAttributes<HTMLSelectElement>) {
  return <select {...props} />;
}

export function KitColorPicker(props: InputHTMLAttributes<HTMLInputElement>) {
  return <input type="color" {...props} />;
}

export function KitDetails({
  summary,
  children,
  open,
  className = '',
}: {
  summary: ReactNode;
  children: ReactNode;
  open?: boolean;
  className?: string;
}) {
  return (
    <details className={`kit-details ${className}`.trim()} open={open}>
      <summary>{summary}</summary>
      {children}
    </details>
  );
}

export function KitCallout({ children, className = '' }: { children: ReactNode; className?: string }) {
  return <div className={`callout ${className}`.trim()}>{children}</div>;
}

export function KitTooltip({ text, children }: { text: string; children: ReactNode }) {
  return <span title={text}>{children}</span>;
}

/** Drag handle: drag dots only, no label, NOT a button element. */
export function KitDragHandle({
  className = '',
  onPointerDown,
  ariaLabel = 'Drag handle',
}: {
  className?: string;
  onPointerDown?: React.PointerEventHandler<HTMLDivElement>;
  ariaLabel?: string;
}) {
  return (
    <div
      className={`kit-drag-handle ${className}`.trim()}
      aria-label={ariaLabel}
      onPointerDown={onPointerDown}
    >
      <span aria-hidden>⋮⋮</span>
    </div>
  );
}

export interface ContextMenuItem {
  label: string;
  danger?: boolean;
  disabled?: boolean;
  onSelect: () => void;
}

export function KitContextMenu({
  x,
  y,
  items,
  footer,
  onClose,
}: {
  x: number;
  y: number;
  items: ContextMenuItem[];
  footer?: ReactNode;
  onClose: () => void;
}) {
  return (
    <div
      className="kit-context-menu"
      style={{ left: `${x}px`, top: `${y}px` }}
      role="menu"
      onClick={(e) => e.stopPropagation()}
    >
      {items.map((item) => (
        <KitButton
          key={item.label}
          variant="menu-item"
          role="menuitem"
          disabled={item.disabled}
          className={item.danger ? 'danger' : ''}
          onClick={() => {
            item.onSelect();
            onClose();
          }}
        >
          {item.label}
        </KitButton>
      ))}
      {footer && <div className="kit-context-menu-footer">{footer}</div>}
    </div>
  );
}

export function KitDialog({
  open,
  title,
  children,
  onClose,
}: {
  open: boolean;
  title: string;
  children: ReactNode;
  onClose: () => void;
}) {
  if (!open) return null;
  return (
    <div className="kit-dialog-backdrop" role="presentation" onClick={onClose}>
      <div className="kit-dialog" role="dialog" aria-modal="true" aria-label={title} onClick={(e) => e.stopPropagation()}>
        <h3>{title}</h3>
        {children}
      </div>
    </div>
  );
}
