import { useEffect, useState } from 'react';
import { useStore } from '../store';
import Knob from './Knob';
import { CompactMirror } from './RoutingMirror';
import { PalettePicker } from './PalettePicker';
import { DEFAULT_TRACK_COLOR } from '../palette';
import { PAGES, padsInDisplayOrder } from '../types';

export function PadsPanel() {
  const pads = useStore((s) => s.state.pads); const activePad = useStore((s) => s.activePad);
  const selectedPad = useStore((s) => s.selectedPad); const triggerPad = useStore((s) => s.triggerPad);
  return <section className="panel" aria-label="Pads">
    <div className="panel-head"><h2>Pads</h2><span className="muted">click to trigger</span></div>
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
export function InspectorPanel({ onHide: _onHide }: { onHide?: () => void }) {
  const state = useStore((s) => s.state);
  const selectedTrack = useStore((s) => s.selectedTrack);
  const selectedPad = useStore((s) => s.selectedPad);
  const setTrack = useStore((s) => s.setTrack);
  const setPadVolume = useStore((s) => s.setPadVolume);
  const selectTrack = useStore((s) => s.selectTrack);
  const selectPad = useStore((s) => s.selectPad);
  const updateSongStep = useStore((s) => s.updateSongStep);
  const renameSequence = useStore((s) => s.renameSequence);
  const page = state.companionPage;
  const pageLabel = PAGES.find((p) => p.id === page)?.label ?? page;
  const track = state.tracks.find((t) => t.id === selectedTrack) ?? state.tracks[0];
  const pad = state.pads.find((p) => p.id === selectedPad) ?? state.pads[0];
  const trackPages = ['tracks', 'step-edit', 'mixer'].includes(page);
  const padPages = ['sample', 'chop', 'tuner-key'].includes(page);

  const song = state.song;
  const sel = page === 'song' ? (song.find((x) => x.id === state.songSelected) ?? song[0]) : undefined;
  const selIdx = sel ? song.findIndex((x) => x.id === sel.id) : -1;
  const selSeq = sel ? state.sequences.find((q) => q.id === sel.sequence) : undefined;
  const selSeqBars = selSeq ? selSeq.bars : 0;
  const selStepBars = sel ? selSeqBars * sel.repeats : 0;

  const [seqNameDraft, setSeqNameDraft] = useState(selSeq?.name ?? '');
  useEffect(() => {
    setSeqNameDraft(selSeq?.name ?? '');
  }, [selSeq?.id, selSeq?.name]);

  const [tempoEditing, setTempoEditing] = useState(false);
  const [tempoDraft, setTempoDraft] = useState('');
  const [tempoErr, setTempoErr] = useState<string | null>(null);
  useEffect(() => {
    setTempoEditing(false);
    setTempoDraft('');
    setTempoErr(null);
  }, [sel?.id]);

  const commitTempoDraft = (raw: string) => {
    if (!sel) return;
    const trimmed = raw.trim().replace(/\s*BPM\s*$/i, '');
    if (trimmed === '' || trimmed === '0' || /^transport/i.test(trimmed)) {
      setTempoErr(null);
      updateSongStep(sel.id, { tempoBpm: 0 });
      setTempoEditing(false);
      return;
    }
    const parsed = Number(trimmed);
    if (!Number.isFinite(parsed) || !Number.isInteger(parsed) || parsed < 20 || parsed > 300) {
      setTempoErr('20–300');
      setTempoEditing(false);
      return;
    }
    setTempoErr(null);
    updateSongStep(sel.id, { tempoBpm: parsed });
    setTempoEditing(false);
  };

  return <aside className="panel inspector-panel" aria-label="Inspector">
    <div className="panel-head"><h2>Inspector</h2><span className="row">
      <span className="muted">{pageLabel}</span></span></div>
    {state.songSaveFailed && <p role="alert">Song save failed</p>}

    {page === 'song' && (
      <div className="inspector">
        <div className="inspector-selected-card" aria-label="Selected step">
          <h3>Selected step</h3>
          {sel ? (
            <>
              <div className="inspector-kv">
                <span>Step</span>
                <strong>{selIdx + 1} of {song.length}</strong>
              </div>
              <label className="inspector-kv inspector-edit-row">
                <span>Sequence</span>
                <select
                  value={selSeq ? sel.sequence : ''}
                  onChange={(e) => {
                    const nextId = Number(e.target.value);
                    if (Number.isInteger(nextId) && nextId >= 1) {
                      updateSongStep(sel.id, { sequence: nextId });
                    }
                  }}
                >
                  {!selSeq && <option value="" disabled>Missing {sel.sequence}</option>}
                  {state.sequences.map((q) => (
                    <option key={q.id} value={q.id}>{q.id}. {q.name}</option>
                  ))}
                </select>
              </label>
              <label className="inspector-kv inspector-edit-row">
                <span>Name</span>
                <input
                  type="text"
                  value={seqNameDraft}
                  disabled={!selSeq}
                  onChange={(e) => setSeqNameDraft(e.target.value)}
                  onBlur={() => {
                    if (selSeq && seqNameDraft.trim() && seqNameDraft.trim() !== selSeq.name) {
                      renameSequence(selSeq.id, seqNameDraft.trim());
                    }
                  }}
                  onKeyDown={(e) => {
                    if (e.key === 'Enter') e.currentTarget.blur();
                    if (e.key === 'Escape') {
                      setSeqNameDraft(selSeq?.name ?? '');
                      e.currentTarget.blur();
                    }
                  }}
                />
              </label>
              <label className="inspector-kv inspector-edit-row">
                <span>Repeats</span>
                <input
                  type="number"
                  min={1}
                  max={64}
                  value={sel.repeats}
                  onChange={(e) => updateSongStep(sel.id, {
                    repeats: Math.max(1, Math.min(64, Number(e.target.value) || 1)),
                  })}
                />
              </label>
              <label className="inspector-kv inspector-edit-row">
                <span>Tempo</span>
                <input
                  type="text"
                  inputMode="numeric"
                  aria-label="Tempo"
                  value={tempoEditing
                    ? tempoDraft
                    : sel.tempoBpm > 0
                      ? `${sel.tempoBpm} BPM`
                      : `Transport (${Math.round(state.transport.bpm)} BPM)`}
                  onFocus={(e) => {
                    setTempoErr(null);
                    setTempoEditing(true);
                    setTempoDraft(sel.tempoBpm > 0 ? String(sel.tempoBpm) : '');
                    const target = e.currentTarget;
                    window.requestAnimationFrame(() => target.select());
                  }}
                  onChange={(e) => {
                    setTempoDraft(e.target.value);
                    if (tempoErr) setTempoErr(null);
                  }}
                  onKeyDown={(e) => {
                    if (e.key === 'Enter') e.currentTarget.blur();
                    if (e.key === 'Escape') {
                      setTempoErr(null);
                      setTempoEditing(false);
                      e.currentTarget.blur();
                    }
                  }}
                  onBlur={(e) => {
                    if (tempoEditing) commitTempoDraft(e.currentTarget.value);
                  }}
                />
              </label>
              {tempoErr && <small style={{ color: 'var(--danger)', fontSize: 11 }}>{tempoErr}</small>}
              <div className="inspector-kv">
                <span>Bars</span>
                <strong>{selStepBars} ({selSeqBars} × {sel.repeats})</strong>
              </div>
              <PalettePicker
                label="Step colour"
                value={sel.color || (track?.color || DEFAULT_TRACK_COLOR)}
                onSelect={(hex) => updateSongStep(sel.id, { color: hex })}
              />
            </>
          ) : (
            <div className="inspector-kv"><span>Step</span><strong>0 of 0</strong></div>
          )}
        </div>
      </div>
    )}

    {/* Mirror: its own section, always visible in the inspector. */}
    <section className="inspector-mirror" aria-label="Mirror">
      <div className="inspector-mirror-head"><h3>Mirror</h3></div>
      <CompactMirror />
    </section>

    {page === 'song' && track && (
      <div className="inspector">
        <div className="inspector-selected-card" aria-label="Track">
          <h3>Track</h3>
          <div className="inspector-kv">
            <span>{track.id}</span>
            <strong>{track.name}</strong>
          </div>
          <PalettePicker
            label="Track colour"
            value={track.color || DEFAULT_TRACK_COLOR}
            onSelect={(hex) => setTrack(track.id, { color: hex })}
          />
        </div>
      </div>
    )}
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
    {page === 'settings' && <div className="inspector">
      <p className="muted">Connection and MCP setup live on the Settings
        page. Unit firmware {state.unit.firmware}, mod {state.unit.modVersion}.</p>
    </div>}
    {['file', 'routing', 'mirror'].includes(page) && track && pad && (
      <div className="inspector">
        <p className="muted">Selected track {track.id} {track.name} ·
          pad {pad.id} {pad.name} · sequence {state.transport.sequence}
          {' '}({state.transport.bars} bars) · {state.transport.bpm} BPM</p>
      </div>)}
  </aside>;
}

/** Mixer page: strips, inserts (4), sends/returns, outputs, mute groups, multi-select, meters & automation modes (no F43). */
export function MixerPanel() {
  const state = useStore((s) => s.state);
  const selectedTrack = useStore((s) => s.selectedTrack);
  const setTrack = useStore((s) => s.setTrack);
  const selectTrack = useStore((s) => s.selectTrack);
  const renameTrack = useStore((s) => s.renameTrack);
  const clearAutomationLane = useStore((s) => s.clearAutomationLane);
  const command = useStore((s) => s.command);
  const mx = (state.wingman0336.mixer as Record<string, unknown> | undefined) ?? {};
  const multiSelect = Array.isArray(mx.multiSelect) ? (mx.multiSelect as number[]) : [];
  const track = state.tracks.find((t) => t.id === selectedTrack) ?? state.tracks[0];
  const [slot1, setSlot1] = useState('EQ');
  const [slot2, setSlot2] = useState('Compressor');
  const [slot3, setSlot3] = useState('None');
  const [slot4, setSlot4] = useState('None');
  const [sendVal, setSendVal] = useState(0);
  const [retVal, setRetVal] = useState(0.5);
  const [outputRoute, setOutputRoute] = useState('Main 1/2');
  const [renameDraft, setRenameDraft] = useState(track?.name ?? '');

  const sendMixer = (id: string, patch: Record<string, unknown>) => {
    void command({ type: 'set_mixer_extra', _sourceId: id, _sourceColor: 'sampqol', ...patch }, (s) => ({
      ...s,
      wingman0336: { ...s.wingman0336, mixer: { ...((s.wingman0336.mixer as Record<string, unknown>) ?? {}), ...patch } },
    }));
  };

  return <section className="panel" aria-label="Mixer">
    <div className="panel-head"><h2>Mixer</h2>
      <span className="muted">{state.tracks.length} tracks · Multi Select ({multiSelect.length}) · Meters: unavailable (unit tap unpinned) · F43 rejected</span></div>
    <div className="row wrap">
      <label className="inline">Auto Mode
        <select value={String(mx.autoMode ?? 'read')} onChange={(e) => sendMixer('mixer-auto-mode', { autoMode: e.target.value })}>
          {['read', 'write', 'touch', 'latch'].map((m) => <option key={m} value={m}>{m}</option>)}
        </select></label>
      <label className="inline">Shape
        <select value={String(mx.autoShape ?? 'linear')} onChange={(e) => sendMixer('mixer-auto-shape', { autoShape: e.target.value })}>
          {['linear', 'step', 'smooth'].map((sh) => <option key={sh} value={sh}>{sh}</option>)}
        </select></label>
      <button type="button" className={`src-sampqol toggle${mx.silentTrackWrite ? ' on' : ''}`}
        onClick={() => sendMixer('mixer-silent-write', { silentTrackWrite: !mx.silentTrackWrite })}>
        Silent track write {mx.silentTrackWrite ? 'on' : 'off'}</button>
      <button type="button" className={`src-sampqol toggle${mx.soloWrite ? ' on' : ''}`}
        onClick={() => sendMixer('mixer-solo-write', { soloWrite: !mx.soloWrite })}>
        Mute/Solo write {mx.soloWrite ? 'on' : 'off'}</button>
      <button type="button" className="src-dfos danger" onClick={() => {
        if (!window.confirm(`Clear automation lane on Track ${selectedTrack}?`)) return;
        clearAutomationLane(selectedTrack, '');
      }}>Clear Lane</button>
    </div>
    {track && (
      <div className="row wrap callout">
        <strong>Track {track.id}: {track.name}</strong>
        <input value={renameDraft} onChange={(e) => setRenameDraft(e.target.value)} placeholder="Track name" style={{ width: '8rem' }} />
        <button type="button" className="src-sampqol" onClick={() => renameTrack(track.id, renameDraft)}>Rename</button>
        <PalettePicker
          label="Track colour"
          value={track.color || DEFAULT_TRACK_COLOR}
          onSelect={(hex) => setTrack(track.id, { color: hex })}
        />
        <label className="inline">Mute Group
          <select value={track.muteGroup} onChange={(e) => void command({ type: 'set_track_meta', track: track.id, muteGroup: Number(e.target.value) }, (s) => s)}>
            {[0, 1, 2, 3, 4].map((g) => <option key={g} value={g}>{g === 0 ? 'None' : `Group ${g}`}</option>)}
          </select></label>
        <label className="inline">Output
          <select value={outputRoute} onChange={(e) => { setOutputRoute(e.target.value); sendMixer('mixer-out', { outputs: { [track.id]: e.target.value } }); }}>
            {['Main 1/2', 'Submix 1', 'Submix 2', 'Out 3/4'].map((o) => <option key={o} value={o}>{o}</option>)}
          </select></label>
        <label className="inline">Inserts (4):
          <select value={slot1} onChange={(e) => setSlot1(e.target.value)}>{['None', 'EQ', 'Compressor', 'Limiter'].map((x) => <option key={x}>{x}</option>)}</select>
          <select value={slot2} onChange={(e) => setSlot2(e.target.value)}>{['None', 'EQ', 'Compressor', 'Limiter'].map((x) => <option key={x}>{x}</option>)}</select>
          <select value={slot3} onChange={(e) => setSlot3(e.target.value)}>{['None', 'Delay', 'Reverb', 'Distortion'].map((x) => <option key={x}>{x}</option>)}</select>
          <select value={slot4} onChange={(e) => setSlot4(e.target.value)}>{['None', 'Delay', 'Reverb', 'Limiter'].map((x) => <option key={x}>{x}</option>)}</select>
        </label>
        <button type="button" className="src-sampqol" onClick={() => sendMixer('mixer-inserts', { inserts: { [track.id]: [slot1, slot2, slot3, slot4] } })}>Save Inserts</button>
        <label className="inline">Send
          <input type="number" min={0} max={1} step={0.05} value={sendVal} onChange={(e) => setSendVal(Number(e.target.value) || 0)} style={{ width: '4.5rem' }} /></label>
        <label className="inline">Return
          <input type="number" min={0} max={1} step={0.05} value={retVal} onChange={(e) => setRetVal(Number(e.target.value) || 0)} style={{ width: '4.5rem' }} /></label>
        <button type="button" className="src-dfos" onClick={() => sendMixer('mixer-kill-eq', { killEq: { [track.id]: true } })}>Kill EQ</button>
      </div>
    )}
    <div className="mixer-strips">{state.tracks.map((t) => {
      const selMulti = multiSelect.includes(t.id);
      return (
      <div key={t.id} className={`mixer-strip${t.id === selectedTrack ? ' selected' : ''}`}>
        <button className="strip-name src-both" onClick={() => selectTrack(t.id)}
          title={`Select track ${t.id}`}>
          {t.color && <span className="track-dot" style={{ background: t.color }} aria-hidden />}
          {t.id} {t.name}
        </button>
        <Knob label="Vol" size="small" value={t.volume} min={0} max={1} step={0.01}
          defaultValue={0.8} format={(v) => `${Math.round(v * 100)}%`}
          ariaLabel={`${t.name} volume`}
          onChange={(v) => {
            const ids = selMulti && multiSelect.length > 1 ? multiSelect : [t.id];
            for (const id of ids) setTrack(id, { volume: v });
          }} />
        <Knob label="Pan" size="small" value={t.pan} min={-1} max={1} step={0.01}
          bipolar defaultValue={0} format={panLabel}
          ariaLabel={`${t.name} pan`}
          onChange={(v) => setTrack(t.id, { pan: v })} />
        <div className="row small">
          <button className={`src-both ${t.mute ? 'toggle on' : 'toggle'}`} aria-pressed={t.mute}
            onClick={() => setTrack(t.id, { mute: !t.mute })}>M</button>
          <button className={`src-both ${t.solo ? 'toggle on solo' : 'toggle'}`} aria-pressed={t.solo}
            onClick={() => setTrack(t.id, { solo: !t.solo })}>S</button>
          <button className={`src-dfos ${selMulti ? 'toggle on' : 'toggle'}`} aria-pressed={selMulti}
            onClick={() => {
              const next = selMulti ? multiSelect.filter((x) => x !== t.id) : [...multiSelect, t.id];
              sendMixer(`mixer-multi-${t.id}`, { multiSelect: next });
            }}>Multi</button>
        </div>
      </div>);
    })}</div>
  </section>;
}
