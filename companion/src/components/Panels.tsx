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
  const setPartColor = useStore((s) => s.setPartColor);
  const fileInspector = useStore((s) => s.fileInspector);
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
    {state.songSaveFailed && !state.readOnlyDemoProject && <p role="alert">Song save failed</p>}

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

    {page === 'song' && (() => {
      const partKey = state.selectedPartKey ?? '';
      const partColor = (partKey && state.partColors?.[partKey]) || track?.color || DEFAULT_TRACK_COLOR;
      const partLabel = (() => {
        if (!partKey) return track?.name ?? '';
        const [ptStr, bank, padStr] = partKey.split(':');
        const mt = (state.musicalTracks ?? []).find((m) => String(m.trackIndex) === ptStr);
        const padIdx = (bank ? (bank.charCodeAt(0) - 65) : 0) * 16 + (Number(padStr) - 1);
        const note = mt?.noteForPad?.[padIdx] ?? (36 + padIdx);
        const sname = mt?.sampleNameForNote?.[note] ?? '';
        const bp = `${bank}${String(padStr).padStart(2, '0')}`;
        return (state.rowLabelMode === 'A')
          ? (sname ? `${bp} ${sname}` : bp)
          : (sname ? `${sname} ${bp}` : bp);
      })();
      return (
        <div className="inspector">
          <div className="inspector-selected-card" aria-label="Track">
            <h3>Track</h3>
            <div className="inspector-kv">
              <strong>{partLabel}</strong>
            </div>
            <PalettePicker
              label="Track colour"
              value={partColor}
              onSelect={(hex) => {
                if (partKey) setPartColor(partKey, hex);
                else if (track) setTrack(track.id, { color: hex });
              }}
            />
          </div>
        </div>
      );
    })()}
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
    {page === 'file' && (
      <div className="inspector-file-lists">
        <section className="inspector-file-section" aria-label="Uploads">
          <div className="row wrap">
            <h3>Uploads ({fileInspector.uploads.length})</h3>
            {fileInspector.uploads.some((u) => u.status !== 'queued' && u.status !== 'uploading') && (
              <button type="button" className="src-dfos" onClick={() => fileInspector.onClearFinishedUploads?.()}>
                Clear finished
              </button>
            )}
          </div>
          {fileInspector.uploads.length > 0 && (
            <ul className="file-list">
              {fileInspector.uploads.map((u) => (
                <li key={u.id} className="file-explorer-upload-row">
                  <span>{u.name} <small className="muted">{u.status}{u.error && u.status === 'error' ? ` · ${u.error}` : ''}</small></span>
                  <progress value={u.size ? u.sent : 0} max={u.size || 1} />
                  {(u.status === 'queued' || u.status === 'uploading') && (
                    <button type="button" className="src-dfos danger" onClick={() => fileInspector.onCancelUpload?.(u.id)}>Cancel</button>
                  )}
                </li>
              ))}
            </ul>
          )}
        </section>
        <section className="inspector-file-section" aria-label="Trash">
          <h3>Trash ({fileInspector.trash.length})</h3>
          {fileInspector.trash.length > 0 && (
            <ul className="file-list">
              {fileInspector.trash.map((t) => (
                <li key={String(t.id)} className="row wrap">
                  <span><code>{String(t.originalPath)}</code></span>
                  <button type="button" className="src-dfos" onClick={() =>
                    fileInspector.onRestoreTrash?.(String(t.id), String(t.originalPath))}>Restore</button>
                </li>
              ))}
            </ul>
          )}
        </section>
        <section className="inspector-file-section" aria-label="Snapshots">
          <h3>Snapshots ({fileInspector.snapshots.length})</h3>
          {fileInspector.snapshots.length > 0 && (
            <ul className="file-list">
              {fileInspector.snapshots.map((s) => (
                <li key={String(s.name)} className="row wrap">
                  <code>{String(s.name)}</code>
                  <button type="button" className="src-sampqol" onClick={() =>
                    fileInspector.onRestoreSnapshot?.(String(s.name))}>Restore snapshot</button>
                </li>
              ))}
            </ul>
          )}
        </section>
      </div>
    )}
    {['routing', 'mirror'].includes(page) && track && pad && (
      <div className="inspector">
        <div className="inspector-kv"><span>Track</span><strong>{track.id} {track.name}</strong></div>
        <div className="inspector-kv"><span>Pad</span><strong>{pad.id} {pad.name}</strong></div>
        <div className="inspector-kv"><span>Sequence</span><strong>{state.transport.sequence}</strong></div>
        <div className="inspector-kv"><span>BPM</span><strong>{state.transport.bpm}</strong></div>
      </div>)}
  </aside>;
}

/** F06 + F07 Mixer: Tracks | Pads (A–H) | Buses / Master, Mute Groups 1–4, Multi Select (no F43, no fake meters). */
export function MixerPanel() {
  const state = useStore((s) => s.state);
  const selectedTrack = useStore((s) => s.selectedTrack);
  const setTrack = useStore((s) => s.setTrack);
  const selectTrack = useStore((s) => s.selectTrack);
  const renameTrack = useStore((s) => s.renameTrack);
  const clearAutomationLane = useStore((s) => s.clearAutomationLane);
  const setPartVolume = useStore((s) => s.setPartVolume);
  const command = useStore((s) => s.command);

  const [tab, setTab] = useState<'tracks' | 'pads' | 'buses'>('tracks');
  const [padBank, setPadBank] = useState<string>(
    state.padBank.letter && /^[A-H]$/.test(state.padBank.letter) ? state.padBank.letter : 'A'
  );
  const [eqPadNum, setEqPadNum] = useState<number>(1);
  const [eqPresetName, setEqPresetName] = useState<string>('');
  const [eqEnvPos, setEqEnvPos] = useState<number>(0);
  const [eqEnvBand, setEqEnvBand] = useState<'low' | 'mid' | 'high'>('low');
  const [eqEnvDb, setEqEnvDb] = useState<number>(0);
  const mx = (state.wingman0336.mixer as Record<string, unknown> | undefined) ?? {};
  const multiSelect = Array.isArray(mx.multiSelect) ? (mx.multiSelect as number[]) : [];
  const insertsMap = (mx.inserts && typeof mx.inserts === 'object' && !Array.isArray(mx.inserts))
    ? mx.inserts as Record<string, string[]> : {};
  const sendsMap = (mx.sends && typeof mx.sends === 'object' && !Array.isArray(mx.sends))
    ? mx.sends as Record<string, number> : {};
  const returnsMap = (mx.returns && typeof mx.returns === 'object' && !Array.isArray(mx.returns))
    ? mx.returns as Record<string, number> : {};
  const outputsMap = (mx.outputs && typeof mx.outputs === 'object' && !Array.isArray(mx.outputs))
    ? mx.outputs as Record<string, string> : {};
  const killEqMap = (mx.killEq && typeof mx.killEq === 'object' && !Array.isArray(mx.killEq))
    ? mx.killEq as Record<string, boolean> : {};
  const activeGroupsMap = (mx.activeMuteGroups && typeof mx.activeMuteGroups === 'object' && !Array.isArray(mx.activeMuteGroups))
    ? mx.activeMuteGroups as Record<string, boolean> : {};
  const padEqMap = (mx.padEq && typeof mx.padEq === 'object' && !Array.isArray(mx.padEq))
    ? mx.padEq as Record<string, Record<string, unknown>> : {};
  const eqPresetsMap = (mx.eqPresets && typeof mx.eqPresets === 'object' && !Array.isArray(mx.eqPresets))
    ? mx.eqPresets as Record<string, Record<string, unknown>> : {};
  const sendPadEq = (pk: string, patch: Record<string, unknown>) => {
    void command({ type: 'set_pad_eq', partKey: pk, ...patch }, (s) => {
      const curMx = (s.wingman0336.mixer && typeof s.wingman0336.mixer === 'object')
        ? s.wingman0336.mixer as Record<string, unknown> : {};
      const curMap = (curMx.padEq && typeof curMx.padEq === 'object')
        ? curMx.padEq as Record<string, Record<string, unknown>> : {};
      const nextEq = { ...(curMap[pk] ?? {}), ...patch };
      delete nextEq.savePresetAs;
      const nextPresets = (curMx.eqPresets && typeof curMx.eqPresets === 'object')
        ? { ...(curMx.eqPresets as Record<string, unknown>) } : {};
      if (typeof patch.savePresetAs === 'string' && patch.savePresetAs.trim()) {
        nextPresets[patch.savePresetAs.trim()] = nextEq;
      }
      return {
        ...s,
        wingman0336: {
          ...s.wingman0336,
          mixer: { ...curMx, padEq: { ...curMap, [pk]: nextEq }, eqPresets: nextPresets },
        },
      };
    });
  };

  const track = state.tracks.find((t) => t.id === selectedTrack) ?? state.tracks[0];
  const [renameDraft, setRenameDraft] = useState(track?.name ?? '');
  useEffect(() => { setRenameDraft(track?.name ?? ''); }, [track?.id, track?.name]);

  const activeMt = (state.musicalTracks ?? []).find(
    (m) => m.trackIndex === state.selectedProjectTrackIdx
  ) ?? (state.musicalTracks ?? [])[0] ?? null;
  const partTi = activeMt ? activeMt.trackIndex : (state.selectedProjectTrackIdx ?? 0);
  const bankIdx = Math.max(0, Math.min(7, padBank.charCodeAt(0) - 65));
  const partMutes = state.partMutes ?? [];
  const partSolos = state.partSolos ?? [];
  const partKeyOf = (padNum: number) => `${partTi}:${padBank}:${padNum}`;

  const sendMixer = (id: string, patch: Record<string, unknown>) => {
    void command({ type: 'set_mixer_extra', _sourceId: id, _sourceColor: 'sampqol', ...patch }, (s) => {
      const cur = (s.wingman0336.mixer && typeof s.wingman0336.mixer === 'object')
        ? s.wingman0336.mixer as Record<string, unknown> : {};
      const next: Record<string, unknown> = { ...cur };
      for (const [k, v] of Object.entries(patch)) {
        if (['inserts', 'sends', 'returns', 'outputs', 'killEq', 'muteGroups', 'activeMuteGroups'].includes(k)
            && v && typeof v === 'object' && !Array.isArray(v)) {
          const prevSub = (cur[k] && typeof cur[k] === 'object' && !Array.isArray(cur[k]))
            ? cur[k] as Record<string, unknown> : {};
          next[k] = { ...prevSub, ...(v as Record<string, unknown>) };
        } else {
          next[k] = v;
        }
      }
      return { ...s, wingman0336: { ...s.wingman0336, mixer: next } };
    });
  };

  const togglePartMute = (pk: string, nextMuted: boolean) => {
    void command({ type: 'set_part_mute', partKey: pk, muted: nextMuted }, (s) => {
      const cur = new Set(s.partMutes ?? []);
      if (nextMuted) cur.add(pk); else cur.delete(pk);
      return { ...s, partMutes: Array.from(cur).sort() };
    });
  };

  const togglePartSolo = (pk: string, nextSolo: boolean) => {
    void command({ type: 'set_part_solo', partKey: pk, soloed: nextSolo }, (s) => {
      const sols = new Set(s.partSolos ?? []);
      const mutes = new Set(s.partMutes ?? []);
      if (nextSolo) { sols.add(pk); mutes.delete(pk); } else sols.delete(pk);
      return { ...s, partSolos: Array.from(sols).sort(), partMutes: Array.from(mutes).sort() };
    });
  };

  const trKey = track ? String(track.id) : '1';
  const curInserts = Array.isArray(insertsMap[trKey]) ? insertsMap[trKey] : ['None', 'None', 'None', 'None'];
  const curSend = typeof sendsMap[trKey] === 'number' ? sendsMap[trKey] : 0;
  const curReturn = typeof returnsMap[trKey] === 'number' ? returnsMap[trKey] : 0.5;
  const curOutput = typeof outputsMap[trKey] === 'string' ? outputsMap[trKey] : 'Main 1/2';
  const curKillEq = Boolean(killEqMap[trKey]);
  const buses = state.mixerBuses ?? [];

  return <section className="panel" aria-label="Mixer">
    <div className="panel-head">
      <h2>Mixer</h2>
      <span className="muted">
        {state.tracks.length} tracks · Multi Select ({multiSelect.length}) · Meters unavailable (unit tap unpinned) · F43 rejected
      </span>
    </div>

    <div className="row wrap mixer-status-badges">
      <span className="mixer-badge xpj">XPJ patch (reload needed): Pad Vol</span>
      <span className="mixer-badge sidecar">Sidecar / model only — unit DSP hook unpinned</span>
      <span className="mixer-badge muted-badge">Song-playback-only M/S (partMutes_/partSolos_)</span>
    </div>

    <div className="row wrap">
      <div className="mixer-tabs" role="tablist" aria-label="Mixer views">
        <button type="button" role="tab" aria-selected={tab === 'tracks'}
          className={`toggle${tab === 'tracks' ? ' on' : ''}`} onClick={() => setTab('tracks')}>Tracks (F06)</button>
        <button type="button" role="tab" aria-selected={tab === 'pads'}
          className={`toggle${tab === 'pads' ? ' on' : ''}`} onClick={() => setTab('pads')}>Pads A–H (F07)</button>
        <button type="button" role="tab" aria-selected={tab === 'buses'}
          className={`toggle${tab === 'buses' ? ' on' : ''}`} onClick={() => setTab('buses')}>Buses / Master ({buses.length})</button>
      </div>
      <div className="row small" role="group" aria-label="Mute Groups">
        <span className="muted">Mute Groups:</span>
        {[1, 2, 3, 4].map((g) => {
          const active = Boolean(activeGroupsMap[String(g)]);
          return (
            <button key={g} type="button"
              className={`src-dfos toggle${active ? ' on' : ''}`}
              aria-pressed={active}
              title={`Toggle Mute Group ${g} (Song-playback-only partMutes_)`}
              onClick={() => void command({ type: 'set_mute_group_active', group: g, active: !active, bank: padBank }, (s) => s)}>
              G{g}
            </button>
          );
        })}
      </div>
    </div>

    {tab === 'tracks' && <>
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
            <select value={curOutput} onChange={(e) => sendMixer('mixer-out', { outputs: { [trKey]: e.target.value } })}>
              {['Main 1/2', 'Submix 1', 'Submix 2', 'Out 3/4'].map((o) => <option key={o} value={o}>{o}</option>)}
            </select></label>
          <label className="inline">Inserts (4):
            {[0, 1, 2, 3].map((slotIdx) => {
              const opts = slotIdx < 2 ? ['None', 'EQ', 'Compressor', 'Limiter'] : ['None', 'Delay', 'Reverb', 'Distortion', 'Limiter'];
              const val = curInserts[slotIdx] ?? 'None';
              return (
                <select key={slotIdx} aria-label={`Insert slot ${slotIdx + 1}`} value={val}
                  onChange={(e) => {
                    const nextSlots = [0, 1, 2, 3].map((i) => i === slotIdx ? e.target.value : (curInserts[i] ?? 'None'));
                    sendMixer(`mixer-insert-${slotIdx + 1}`, { inserts: { [trKey]: nextSlots } });
                  }}>
                  {opts.map((x) => <option key={x} value={x}>{x}</option>)}
                </select>
              );
            })}
          </label>
          <label className="inline">Send
            <input type="number" min={0} max={1} step={0.05} value={curSend}
              onChange={(e) => sendMixer('mixer-send', { sends: { [trKey]: Math.max(0, Math.min(1, Number(e.target.value) || 0)) } })}
              style={{ width: '4.5rem' }} /></label>
          <label className="inline">Return
            <input type="number" min={0} max={1} step={0.05} value={curReturn}
              onChange={(e) => sendMixer('mixer-return', { returns: { [trKey]: Math.max(0, Math.min(1, Number(e.target.value) || 0)) } })}
              style={{ width: '4.5rem' }} /></label>
          <button type="button" className={`src-dfos toggle${curKillEq ? ' on' : ''}`}
            aria-pressed={curKillEq}
            onClick={() => sendMixer('mixer-kill-eq', { killEq: { [trKey]: !curKillEq } })}>
            Kill EQ {curKillEq ? 'on' : 'off'}</button>
          {(['killLow', 'killMid', 'killHigh'] as const).map((kb) => {
            const pk = partKeyOf(track.id);
            const teq = padEqMap[pk] ?? {};
            const on = Boolean(teq[kb]);
            const lbl = kb === 'killLow' ? 'Kill Low' : kb === 'killMid' ? 'Kill Mid' : 'Kill High';
            return (
              <button key={kb} type="button" className={`src-dfos toggle${on ? ' on' : ''}`}
                aria-pressed={on}
                onClick={() => sendPadEq(pk, { [kb]: !on })}>{lbl}</button>
            );
          })}
        </div>
      )}

      <div className="mixer-strips">{state.tracks.map((t) => {
        const selMulti = multiSelect.includes(t.id);
        const pk = partKeyOf(t.id);
        const isMuted = partMutes.includes(pk);
        const isSolo = partSolos.includes(pk);
        const targetIds = selMulti && multiSelect.length > 1 ? multiSelect : [t.id];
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
            onChange={(v) => { for (const id of targetIds) setTrack(id, { volume: v }); }} />
          <Knob label="Pan" size="small" value={t.pan} min={-1} max={1} step={0.01}
            bipolar defaultValue={0} format={panLabel}
            ariaLabel={`${t.name} pan`}
            onChange={(v) => { for (const id of targetIds) setTrack(id, { pan: v }); }} />
          <div className="row small">
            <button className={`src-both ${isMuted ? 'toggle on' : 'toggle'}`} aria-pressed={isMuted}
              onClick={() => { for (const id of targetIds) togglePartMute(partKeyOf(id), !isMuted); }}>M</button>
            <button className={`src-both ${isSolo ? 'toggle on solo' : 'toggle'}`} aria-pressed={isSolo}
              onClick={() => { for (const id of targetIds) togglePartSolo(partKeyOf(id), !isSolo); }}>S</button>
            <button className={`src-dfos ${selMulti ? 'toggle on' : 'toggle'}`} aria-pressed={selMulti}
              onClick={() => {
                const next = selMulti ? multiSelect.filter((x) => x !== t.id) : [...multiSelect, t.id];
                sendMixer(`mixer-multi-${t.id}`, { multiSelect: next });
              }}>Multi</button>
          </div>
          {t.muteGroup > 0 && <small className="muted">G{t.muteGroup}</small>}
        </div>);
      })}</div>
    </>}

    {tab === 'pads' && <>
      <div className="row wrap">
        <div className="pad-bank-strip" style={{ flex: '1 1 280px' }} role="group" aria-label="Mixer Pad Bank">
          {['A', 'B', 'C', 'D', 'E', 'F', 'G', 'H'].map((b) => (
            <button key={b} type="button"
              className={`pad-bank-btn${padBank === b ? ' active' : ''}`}
              aria-pressed={padBank === b} onClick={() => setPadBank(b)}>{b}</button>
          ))}
        </div>
        <span className="muted">Active track index: {partTi} · Volume writes .xpj <code>mixable.volume</code> (reload needed)</span>
      </div>
      <div className="mixer-strips">
        {Array.from({ length: 16 }, (_, idx) => {
          const padNum = idx + 1;
          const padIdx = bankIdx * 16 + idx;
          const midiNote = activeMt ? (activeMt.noteForPad[padIdx] ?? (36 + padIdx)) : (36 + padIdx);
          const sName = activeMt ? (activeMt.sampleNameForNote[midiNote] ?? '') : '';
          const vol = activeMt?.volumeForPad?.[padIdx] ?? (state.pads[idx]?.volume ?? 1.0);
          const pk = partKeyOf(padNum);
          const isMuted = partMutes.includes(pk);
          const isSolo = partSolos.includes(pk);
          return (
            <div key={pk} className="mixer-strip">
              <span className="strip-name" title={sName || `${padBank}${padNum}`}>
                <strong>{padBank}{String(padNum).padStart(2, '0')}</strong> {sName || '—'}
              </span>
              <Knob label="Vol" size="small" value={vol} min={0} max={1} step={0.01}
                defaultValue={1.0} format={(v) => `${Math.round(v * 100)}%`}
                ariaLabel={`Pad ${padBank}${padNum} volume`}
                onChange={(v) => setPartVolume(partTi, padIdx, pk, v)} />
              <div className="row small">
                <button className={`src-both ${isMuted ? 'toggle on' : 'toggle'}`} aria-pressed={isMuted}
                  onClick={() => togglePartMute(pk, !isMuted)}>M</button>
                <button className={`src-both ${isSolo ? 'toggle on solo' : 'toggle'}`} aria-pressed={isSolo}
                  onClick={() => togglePartSolo(pk, !isSolo)}>S</button>
                <button className={`src-dfos ${eqPadNum === padNum ? 'toggle on' : 'toggle'}`}
                  aria-pressed={eqPadNum === padNum}
                  onClick={() => setEqPadNum(padNum)}>EQ</button>
              </div>
            </div>
          );
        })}
      </div>
      {(() => {
        const eqPk = partKeyOf(eqPadNum);
        const eq = padEqMap[eqPk] ?? {};
        const low = typeof eq.low === 'number' ? eq.low : 0;
        const mid = typeof eq.mid === 'number' ? eq.mid : 0;
        const high = typeof eq.high === 'number' ? eq.high : 0;
        const enabled = eq.enabled !== false;
        const killLow = Boolean(eq.killLow);
        const killMid = Boolean(eq.killMid);
        const killHigh = Boolean(eq.killHigh);
        const env = Array.isArray(eq.envelope) ? eq.envelope as { pos: number; band: string; db: number }[] : [];
        const presetNames = Object.keys(eqPresetsMap);
        return (
          <div className="callout pad-eq-card" role="region" aria-label="Pad EQ and Kill EQ">
            <div className="row wrap" style={{ justifyContent: 'space-between' }}>
              <strong>Pad EQ / Kill EQ — {padBank}{String(eqPadNum).padStart(2, '0')}</strong>
              <span className="mixer-badge sidecar">Sidecar / model only — unit DSP hook unpinned</span>
            </div>
            <div className="row wrap">
              <button type="button" className={`toggle${enabled ? ' on' : ''}`}
                aria-pressed={enabled} onClick={() => sendPadEq(eqPk, { enabled: !enabled })}>
                EQ {enabled ? 'on' : 'off'}
              </button>
              <Knob label="Low" size="small" bipolar value={low} min={-12} max={12} step={0.5}
                defaultValue={0} format={(v) => `${v > 0 ? '+' : ''}${v.toFixed(1)}dB`}
                onChange={(v) => sendPadEq(eqPk, { low: v })} />
              <Knob label="Mid" size="small" bipolar value={mid} min={-12} max={12} step={0.5}
                defaultValue={0} format={(v) => `${v > 0 ? '+' : ''}${v.toFixed(1)}dB`}
                onChange={(v) => sendPadEq(eqPk, { mid: v })} />
              <Knob label="High" size="small" bipolar value={high} min={-12} max={12} step={0.5}
                defaultValue={0} format={(v) => `${v > 0 ? '+' : ''}${v.toFixed(1)}dB`}
                onChange={(v) => sendPadEq(eqPk, { high: v })} />
              <button type="button" className={`src-dfos toggle${killLow ? ' on' : ''}`}
                onClick={() => sendPadEq(eqPk, { killLow: !killLow })}>Kill Low</button>
              <button type="button" className={`src-dfos toggle${killMid ? ' on' : ''}`}
                onClick={() => sendPadEq(eqPk, { killMid: !killMid })}>Kill Mid</button>
              <button type="button" className={`src-dfos toggle${killHigh ? ' on' : ''}`}
                onClick={() => sendPadEq(eqPk, { killHigh: !killHigh })}>Kill High</button>
            </div>
            <div className="row wrap">
              <label className="inline">Preset
                <select value={typeof eq.presetName === 'string' ? eq.presetName : ''}
                  onChange={(e) => {
                    const pn = e.target.value;
                    const p = eqPresetsMap[pn];
                    if (p) sendPadEq(eqPk, { ...p, presetName: pn });
                  }}>
                  <option value="">(custom)</option>
                  {presetNames.map((pn) => <option key={pn} value={pn}>{pn}</option>)}
                </select></label>
              <input value={eqPresetName} onChange={(e) => setEqPresetName(e.target.value)}
                placeholder="New preset name" style={{ width: '9rem' }} />
              <button type="button" className="src-sampqol" disabled={!eqPresetName.trim()}
                onClick={() => {
                  const nm = eqPresetName.trim();
                  sendPadEq(eqPk, { low, mid, high, killLow, killMid, killHigh, enabled, presetName: nm, savePresetAs: nm });
                  setEqPresetName('');
                }}>Save Preset</button>
            </div>
            <div className="row wrap">
              <span className="muted">Envelope ({env.length} pts):</span>
              <input type="number" min={0} max={100} step={5} value={eqEnvPos}
                onChange={(e) => setEqEnvPos(Math.max(0, Math.min(100, Number(e.target.value) || 0)))}
                style={{ width: '3.5rem' }} aria-label="Envelope position %" />
              <select value={eqEnvBand} onChange={(e) => setEqEnvBand(e.target.value as 'low' | 'mid' | 'high')}>
                <option value="low">low</option>
                <option value="mid">mid</option>
                <option value="high">high</option>
              </select>
              <input type="number" min={-12} max={12} step={1} value={eqEnvDb}
                onChange={(e) => setEqEnvDb(Math.max(-12, Math.min(12, Number(e.target.value) || 0)))}
                style={{ width: '3.5rem' }} aria-label="Envelope dB" />
              <button type="button" className="src-sampqol"
                onClick={() => sendPadEq(eqPk, { envelope: [...env, { pos: eqEnvPos, band: eqEnvBand, db: eqEnvDb }] })}>
                + Point</button>
              {env.length > 0 && (
                <button type="button" className="src-dfos"
                  onClick={() => sendPadEq(eqPk, { envelope: [] })}>Clear Env</button>
              )}
            </div>
          </div>
        );
      })()}
    </>}

    {tab === 'buses' && (
      <div className="mixer-strips">
        {buses.length === 0 ? (
          <p className="muted">No Submix/Outputs buses parsed from the currently loaded project (.xpj read-only display).</p>
        ) : buses.map((b) => (
          <div key={b.trackIndex} className="mixer-strip">
            <span className="strip-name">{b.name}</span>
            <small className="muted">{b.kind} · type {b.programType} · read-only</small>
            <Knob label="Vol" size="small" disabled value={typeof b.volume === 'number' ? b.volume : 1}
              min={0} max={1} step={0.01} defaultValue={1}
              format={(v) => `${Math.round(v * 100)}%`} onChange={() => {}} />
            <Knob label="Pan" size="small" disabled bipolar value={typeof b.pan === 'number' ? b.pan : 0}
              min={-1} max={1} step={0.01} defaultValue={0}
              format={panLabel} onChange={() => {}} />
            <span className="muted">{b.mute ? 'Muted' : 'Active'}</span>
          </div>
        ))}
      </div>
    )}
  </section>;
}
