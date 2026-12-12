import { useState } from 'react';
import { useStore } from '../store';
import type { FileNode } from '../types';
import { uploadFile } from '../api';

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
    <div className="pads">{pads.map((p) => (
      <button key={p.id} className={`pad${p.id === activePad ? ' active' : ''}${p.id === selectedPad ? ' selected' : ''}`}
        onPointerDown={() => triggerPad(p.id)} aria-label={`Trigger pad ${p.id} ${p.name}`}>
        <strong>{p.id}</strong><span>{p.name}</span>
        {p.sample.name && <small className="pad-sample" title={p.sample.path}>{p.sample.name}</small>}
      </button>))}</div>
  </section>;
}

export function InspectorPanel() {
  const state = useStore((s) => s.state); const selectedTrack = useStore((s) => s.selectedTrack);
  const selectedPad = useStore((s) => s.selectedPad); const setTrack = useStore((s) => s.setTrack);
  const setPadVolume = useStore((s) => s.setPadVolume); const selectTrack = useStore((s) => s.selectTrack);
  const track = state.tracks.find((t) => t.id === selectedTrack) ?? state.tracks[0];
  const pad = state.pads.find((p) => p.id === selectedPad) ?? state.pads[0];
  return <section className="panel" aria-label="Inspector and mixer">
    <div className="panel-head"><h2>Inspector / Mixer</h2></div>
    {track && <div className="inspector">
      <label>Track <select value={track.id} onChange={(e) => selectTrack(Number(e.target.value))}>
        {state.tracks.map((t) => <option key={t.id} value={t.id}>{t.id}. {t.name}</option>)}</select></label>
      <label>Volume {Math.round(track.volume * 100)}%
        <input type="range" min={0} max={1} step={0.01} value={track.volume} onChange={(e) => setTrack(track.id, { volume: Number(e.target.value) })} /></label>
      <label>Pan {track.pan === 0 ? 'C' : track.pan < 0 ? `L${Math.round(-track.pan * 100)}` : `R${Math.round(track.pan * 100)}`}
        <input type="range" min={-1} max={1} step={0.01} value={track.pan} onChange={(e) => setTrack(track.id, { pan: Number(e.target.value) })} /></label>
      <div className="row">
        <button className={track.mute ? 'toggle on' : 'toggle'} onClick={() => setTrack(track.id, { mute: !track.mute })}>Mute</button>
        <button className={track.solo ? 'toggle on solo' : 'toggle'} onClick={() => setTrack(track.id, { solo: !track.solo })}>Solo</button>
      </div>
    </div>}
    <h3>All tracks</h3>
    <div className="mixer">{state.tracks.map((t) => (
      <div key={t.id} className={`strip${t.id === selectedTrack ? ' selected' : ''}`}>
        <button className="strip-name" onClick={() => selectTrack(t.id)}>{t.id} {t.name}</button>
        <input aria-label={`${t.name} volume`} type="range" min={0} max={1} step={0.01} value={t.volume} onChange={(e) => setTrack(t.id, { volume: Number(e.target.value) })} />
        <div className="row small">
          <button className={t.mute ? 'toggle on' : 'toggle'} onClick={() => setTrack(t.id, { mute: !t.mute })}>M</button>
          <button className={t.solo ? 'toggle on solo' : 'toggle'} onClick={() => setTrack(t.id, { solo: !t.solo })}>S</button>
        </div>
      </div>))}</div>
    {pad && <div className="inspector">
      <h3>Pad {pad.id} · {pad.name}</h3>
      {pad.sample.name && <p className="muted">{pad.sample.name} · trim {Math.round(pad.sample.trimStart * 100)}–{Math.round(pad.sample.trimEnd * 100)}%{pad.sample.loop ? ' · loop' : ''}{pad.sample.reverse ? ' · reverse' : ''} — edit in the Sample panel.</p>}
      <label>Pad volume {Math.round(pad.volume * 100)}%
        <input type="range" min={0} max={1} step={0.01} value={pad.volume} onChange={(e) => setPadVolume(pad.id, Number(e.target.value))} /></label>
    </div>}
  </section>;
}
