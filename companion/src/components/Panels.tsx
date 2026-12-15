import { useState } from 'react';
import { useStore } from '../store';
import type { FileNode } from '../types';
import { uploadFile } from '../api';
import Knob from './Knob';
import { CompactMirror } from './RoutingMirror';
import { PAGES, padsInDisplayOrder } from '../types';

function Tree({ nodes, depth }: { nodes: FileNode[]; depth: number }) {
  const [open, setOpen] = useState<Record<string, boolean>>({ '/Projects': true, '/Samples': true });
  const note = useStore((s) => s.note);
  return <ul className="tree">{nodes.map((n) => (
    <li key={n.path}>
      <button className="tree-row" style={{ paddingLeft: `${8 + depth * 16}px` }}
        onClick={() => n.kind === 'folder' ? setOpen((o) => ({ ...o, [n.path]: !o[n.path] })) : note(`Selected ${n.path}${n.size ? ` (${Math.round(n.size / 1024)} KB)` : ''}`)}>
        <span aria-hidden>{n.kind === 'folder' ? (open[n.path] ? '▾' : '▸') : '♪'}</span> {n.name}
      </button>
      {n.kind === 'folder' && open[n.path] && n.children && <Tree nodes={n.children} depth={depth + 1} />}
    </li>))}</ul>;
}

export function BrowserPanel() {
  const files = useStore((s) => s.files); const mode = useStore((s) => s.mode);
  const unitUrl = useStore((s) => s.unitUrl);
  const addMockFile = useStore((s) => s.addMockFile); const note = useStore((s) => s.note);
  const log = useStore((s) => s.log);
  const [chosen, setChosen] = useState('');
  return <section className="panel browser-panel" aria-label="Browser">
    <div className="panel-head"><h2>Browser</h2><span className="muted">{mode === 'mock' ? 'mock files' : 'unit files'}</span></div>
    <Tree nodes={files} depth={0} />
    <div className="upload">
      <label htmlFor="sample-upload">Upload sample</label>
      <input id="sample-upload" className="file-input" type="file" accept="audio/*,.wav,.mp3,.aif,.aiff,.flac" onChange={(e) => {
        const f = e.target.files?.[0]; if (!f) return;
        setChosen(f.name);
        if (mode === 'mock') { addMockFile(f.name); note(`Mock upload added ${f.name} to /Samples`); }
        else uploadFile(unitUrl, '/Samples', f).then(() => note(`Uploaded ${f.name}`)).catch((err: Error) => note(err.message));
        e.target.value = '';
      }} />
      {chosen && <span className="chosen-file" title={chosen}>{chosen}</span>}
    </div>
    <div className="log" aria-live="polite">{log.map((l, i) => <p key={i}>{l}</p>)}</div>
  </section>;
}

export function PadsPanel() {
  const pads = useStore((s) => s.state.pads); const activePad = useStore((s) => s.activePad);
  const selectedPad = useStore((s) => s.selectedPad); const triggerPad = useStore((s) => s.triggerPad);
  return <section className="panel" aria-label="Pads">
    <div className="panel-head"><h2>Pads</h2><span className="muted">click to trigger{useStore.getState().mode === 'mock' ? ' (browser preview sound)' : ''}</span></div>
    <div className="pads">{padsInDisplayOrder(pads).map((p) => (
      <button key={p.id} className={`pad${p.id === activePad ? ' active' : ''}${p.id === selectedPad ? ' selected' : ''}`}
        onPointerDown={() => triggerPad(p.id)} aria-label={`Trigger pad ${p.id} ${p.name}`}>
        <strong>{p.id}</strong><span>{p.name}</span>
        {p.sample.name && <small className="pad-sample" title={p.sample.path}>{p.sample.name}</small>}
      </button>))}</div>
  </section>;
}

const panLabel = (pan: number) =>
  pan === 0 ? 'C' : pan < 0 ? `L${Math.round(-pan * 100)}` : `R${Math.round(pan * 100)}`;

/** Right inspector: contextual to the current page and selection. */
export function InspectorPanel({ onHide }: { onHide?: () => void }) {
  const state = useStore((s) => s.state);
  const selectedTrack = useStore((s) => s.selectedTrack);
  const selectedPad = useStore((s) => s.selectedPad);
  const setTrack = useStore((s) => s.setTrack);
  const setPadVolume = useStore((s) => s.setPadVolume);
  const selectTrack = useStore((s) => s.selectTrack);
  const selectPad = useStore((s) => s.selectPad);
  const page = state.companionPage;
  const pageLabel = PAGES.find((p) => p.id === page)?.label ?? page;
  const track = state.tracks.find((t) => t.id === selectedTrack) ?? state.tracks[0];
  const pad = state.pads.find((p) => p.id === selectedPad) ?? state.pads[0];
  const trackPages = ['tracks', 'step-edit', 'mixer'].includes(page);
  const padPages = ['sample', 'chop', 'tuner-key'].includes(page);
  return <aside className="panel inspector-panel" aria-label="Inspector">
    <div className="panel-head"><h2>Inspector</h2><span className="row">
      <span className="muted">{pageLabel}</span>
      {onHide && <button type="button" onClick={onHide}
        aria-label="Hide inspector">Hide inspector</button>}</span></div>
    <p className="muted page-sync-note">
      Companion page <strong>{pageLabel}</strong> · unit page{' '}
      <strong>{PAGES.find((p) => p.id === state.mpcPage)?.label ?? state.mpcPage}</strong>
      {' '}· sync applied: {String(state.pageSyncApplied)} (model only until
      the unit page hooks are pinned).
    </p>
    {/* Mirror: its own section, always visible in the inspector,
        separate from the contextual inspector content below. */}
    <section className="inspector-mirror" aria-label="Mirror">
      <div className="inspector-mirror-head"><h3>Mirror</h3>
        <span className="muted">unit screen + remote</span></div>
      <CompactMirror />
    </section>
    {trackPages && track && <div className="inspector">
      <label>Track <select value={track.id} onChange={(e) => selectTrack(Number(e.target.value))}>
        {state.tracks.map((t) => <option key={t.id} value={t.id}>{t.id}. {t.name}</option>)}</select></label>
      <div className="knob-row">
        <Knob label="Volume" value={track.volume} min={0} max={1} step={0.01}
          defaultValue={0.8} format={(v) => `${Math.round(v * 100)}%`}
          ariaLabel={`${track.name} volume`}
          onChange={(v) => setTrack(track.id, { volume: v })} />
        <Knob label="Pan" value={track.pan} min={-1} max={1} step={0.01}
          bipolar defaultValue={0} format={panLabel}
          ariaLabel={`${track.name} pan`}
          onChange={(v) => setTrack(track.id, { pan: v })} />
      </div>
      <div className="row">
        <button className={track.mute ? 'toggle on' : 'toggle'} onClick={() => setTrack(track.id, { mute: !track.mute })}>Mute</button>
        <button className={track.solo ? 'toggle on solo' : 'toggle'} onClick={() => setTrack(track.id, { solo: !track.solo })}>Solo</button>
      </div>
      <p className="muted">{track.notes.length} notes · {track.automation.length} automation points
        {track.sample ? ` · ${track.sample}` : ''}</p>
    </div>}
    {padPages && pad && <div className="inspector">
      <label>Pad <select value={pad.id} onChange={(e) => selectPad(Number(e.target.value))}>
        {state.pads.map((p) => <option key={p.id} value={p.id}>{p.id}. {p.name}</option>)}</select></label>
      <div className="knob-row">
        <Knob label="Pad volume" value={pad.volume} min={0} max={1} step={0.01}
          defaultValue={0.8} format={(v) => `${Math.round(v * 100)}%`}
          ariaLabel={`Pad ${pad.id} volume`}
          onChange={(v) => setPadVolume(pad.id, v)} />
      </div>
      {pad.sample.name
        ? <p className="muted">{pad.sample.name} · trim {Math.round(pad.sample.trimStart * 100)}–{Math.round(pad.sample.trimEnd * 100)}%{pad.sample.loop ? ' · loop' : ''}{pad.sample.reverse ? ' · reverse' : ''}</p>
        : <p className="muted">No sample on this pad in the model.</p>}
    </div>}
    {page === 'metronome' && <div className="inspector">
      <p>Click {state.metronome.on ? 'on' : 'off'} · {Math.round(state.metronome.volume * 100)}%
        · count-in {state.metronome.countInBars} bar{state.metronome.countInBars === 1 ? '' : 's'}</p>
      <p className="muted">Kick on odd beats, snare on even. Monitor-only:
        the click stays out of recordings.</p>
    </div>}
    {page === 'settings' && <div className="inspector">
      <p className="muted">Connection and MCP setup live on the Settings
        page. Unit firmware {state.unit.firmware}, mod {state.unit.modVersion}.</p>
    </div>}
    {['browser', 'routing', 'mirror'].includes(page) && track && pad && (
      <div className="inspector">
        <p className="muted">Selected track {track.id} {track.name} ·
          pad {pad.id} {pad.name} · sequence {state.transport.sequence}
          {' '}({state.transport.bars} bars) · {state.transport.bpm} BPM</p>
      </div>)}
  </aside>;
}

/** Mixer page: one strip per track, small knobs for volume and pan. */
export function MixerPanel() {
  const state = useStore((s) => s.state);
  const selectedTrack = useStore((s) => s.selectedTrack);
  const setTrack = useStore((s) => s.setTrack);
  const selectTrack = useStore((s) => s.selectTrack);
  return <section className="panel" aria-label="Mixer">
    <div className="panel-head"><h2>Mixer</h2>
      <span className="muted">{state.tracks.length} tracks · small knobs: wheel, Shift-fine, drag, double-click reset</span></div>
    <div className="mixer-strips">{state.tracks.map((t) => (
      <div key={t.id} className={`mixer-strip${t.id === selectedTrack ? ' selected' : ''}`}>
        <button className="strip-name" onClick={() => selectTrack(t.id)}
          title={`Select track ${t.id}`}>
          {t.color && <span className="track-dot" style={{ background: t.color }} aria-hidden />}
          {t.id} {t.name}
        </button>
        <Knob label="Vol" size="small" value={t.volume} min={0} max={1} step={0.01}
          defaultValue={0.8} format={(v) => `${Math.round(v * 100)}%`}
          ariaLabel={`${t.name} volume`}
          onChange={(v) => setTrack(t.id, { volume: v })} />
        <Knob label="Pan" size="small" value={t.pan} min={-1} max={1} step={0.01}
          bipolar defaultValue={0} format={panLabel}
          ariaLabel={`${t.name} pan`}
          onChange={(v) => setTrack(t.id, { pan: v })} />
        <div className="row small">
          <button className={t.mute ? 'toggle on' : 'toggle'} aria-pressed={t.mute}
            onClick={() => setTrack(t.id, { mute: !t.mute })}>M</button>
          <button className={t.solo ? 'toggle on solo' : 'toggle'} aria-pressed={t.solo}
            onClick={() => setTrack(t.id, { solo: !t.solo })}>S</button>
        </div>
      </div>))}</div>
  </section>;
}
