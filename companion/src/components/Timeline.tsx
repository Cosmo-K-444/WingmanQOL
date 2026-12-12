import { useEffect, useRef } from 'react';
import { useStore } from '../store';
import { sequences } from '../mock';

export default function Timeline() {
  const ref = useRef<HTMLCanvasElement>(null);
  const state = useStore((s) => s.state);
  const playheadBeat = useStore((s) => s.playheadBeat);
  const selectedTrack = useStore((s) => s.selectedTrack);
  const selectTrack = useStore((s) => s.selectTrack);
  const setPlayhead = useStore((s) => s.setPlayhead);
  const bars = sequences.find((q) => q.id === state.transport.sequence)?.bars ?? 4;
  const totalBeats = bars * 4;

  useEffect(() => {
    const canvas = ref.current; if (!canvas) return;
    const draw = () => {
      const parent = canvas.parentElement; if (!parent) return;
      const w = parent.clientWidth, h = Math.max(240, state.tracks.length * 30 + 34);
      const dpr = window.devicePixelRatio || 1;
      canvas.width = w * dpr; canvas.height = h * dpr; canvas.style.height = `${h}px`;
      const c = canvas.getContext('2d'); if (!c) return;
      c.scale(dpr, dpr);
      const labelW = Math.min(130, Math.max(72, w * 0.18)), rulerH = 26, rowH = 30;
      const gridW = w - labelW, beatW = gridW / totalBeats;
      c.fillStyle = '#171a21'; c.fillRect(0, 0, w, h);
      c.fillStyle = '#20242e'; c.fillRect(0, 0, w, rulerH);
      c.font = '11px system-ui'; c.textBaseline = 'middle';
      for (let b = 0; b <= totalBeats; b++) {
        const x = labelW + b * beatW, isBar = b % 4 === 0;
        c.strokeStyle = isBar ? '#3a4152' : '#262b36';
        c.beginPath(); c.moveTo(x, rulerH); c.lineTo(x, h); c.stroke();
        if (isBar && b < totalBeats) { c.fillStyle = '#9aa4b5'; c.fillText(String(b / 4 + 1), x + 5, rulerH / 2); }
      }
      state.tracks.forEach((t, i) => {
        const y = rulerH + i * rowH;
        c.fillStyle = t.id === selectedTrack ? '#2a3040' : i % 2 ? '#191d26' : '#171a21';
        c.fillRect(0, y, w, rowH);
        c.fillStyle = t.mute ? '#6b7280' : '#dbe2ee';
        c.fillText(`${t.id}. ${t.name}`.slice(0, 18), 8, y + rowH / 2);
        // Placeholder clips derived from track id until note data lands in a later phase.
        for (let bar = 0; bar < bars; bar++) {
          if ((t.id * 3 + bar * 5) % 4 === 0) continue;
          const x = labelW + bar * 4 * beatW + 3, cw = 4 * beatW - 6;
          c.fillStyle = t.mute ? '#39404e' : `hsl(${(t.id * 47) % 360} 45% 38%)`;
          c.beginPath(); c.roundRect(x, y + 5, cw, rowH - 10, 4); c.fill();
          c.fillStyle = 'rgba(255,255,255,.75)';
          for (let n = 0; n < 8; n++) if ((t.id + n + bar) % 3 !== 0) c.fillRect(x + 6 + n * (cw - 12) / 8, y + 9 + ((t.id * n) % 10), Math.max(3, beatW / 3), 3);
        }
      });
      const px = labelW + (playheadBeat % totalBeats) * beatW;
      c.strokeStyle = '#f5c542'; c.lineWidth = 2;
      c.beginPath(); c.moveTo(px, 0); c.lineTo(px, h); c.stroke(); c.lineWidth = 1;
    };
    draw();
    const ro = new ResizeObserver(draw); if (canvas.parentElement) ro.observe(canvas.parentElement);
    return () => ro.disconnect();
  }, [state, playheadBeat, selectedTrack, bars, totalBeats]);

  return (
    <section className="panel timeline-panel" aria-label="Timeline">
      <div className="panel-head"><h2>Timeline</h2><span className="muted">Sequence {state.transport.sequence} · {bars} bars · click a row to select, ruler area to seek</span></div>
      <div className="timeline-scroll">
        <canvas ref={ref} onClick={(e) => {
          const r = e.currentTarget.getBoundingClientRect();
          const labelW = Math.min(130, Math.max(72, r.width * 0.18));
          const row = Math.floor((e.clientY - r.top - 26) / 30);
          if (row >= 0 && row < state.tracks.length) selectTrack(state.tracks[row].id);
          if (e.clientX - r.left > labelW) setPlayhead(Math.max(0, Math.min(totalBeats - 0.01, (e.clientX - r.left - labelW) / (r.width - labelW) * totalBeats)));
        }} />
      </div>
    </section>
  );
}
