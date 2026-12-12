let ctx: AudioContext | null = null;
function ac(): AudioContext { ctx ??= new AudioContext(); if (ctx.state === 'suspended') void ctx.resume(); return ctx; }
function kick(vol: number) { const a = ac(), o = a.createOscillator(), g = a.createGain(); o.frequency.setValueAtTime(150, a.currentTime); o.frequency.exponentialRampToValueAtTime(45, a.currentTime + 0.12); g.gain.setValueAtTime(vol, a.currentTime); g.gain.exponentialRampToValueAtTime(0.001, a.currentTime + 0.18); o.connect(g).connect(a.destination); o.start(); o.stop(a.currentTime + 0.2); }
function noise(vol: number, dur: number, freq: number) { const a = ac(), len = Math.floor(a.sampleRate * dur), buf = a.createBuffer(1, len, a.sampleRate), d = buf.getChannelData(0); for (let i = 0; i < len; i++) d[i] = (Math.random() * 2 - 1) * (1 - i / len); const src = a.createBufferSource(); src.buffer = buf; const f = a.createBiquadFilter(); f.type = 'bandpass'; f.frequency.value = freq; const g = a.createGain(); g.gain.value = vol; src.connect(f).connect(g).connect(a.destination); src.start(); }
export function previewPad(id: number, volume: number) {
  const v = Math.max(0.01, Math.min(1, volume)) * 0.7;
  if (id === 1 || id === 7 || id === 8) kick(v);
  else if (id === 2 || id === 5 || id === 6) noise(v, 0.16, 1800);
  else if (id === 3 || id === 4 || id === 11) noise(v * 0.5, id === 4 ? 0.3 : 0.06, 8000);
  else { const a = ac(), o = a.createOscillator(), g = a.createGain(); o.type = 'triangle'; o.frequency.value = 220 * Math.pow(2, (id % 12) / 12); g.gain.setValueAtTime(v * 0.6, a.currentTime); g.gain.exponentialRampToValueAtTime(0.001, a.currentTime + 0.35); o.connect(g).connect(a.destination); o.start(); o.stop(a.currentTime + 0.4); }
}
export function metronomeClick(beatInBar: number, volume: number) { if (beatInBar % 2 === 0) kick(volume * 0.8); else noise(volume * 0.7, 0.14, 2000); }

/** Short pitched tone preview for a MIDI pitch (pencil edits, tuner). */
export function previewPitch(midi: number, volume = 0.5) {
  const a = ac(), o = a.createOscillator(), g = a.createGain();
  o.type = 'triangle';
  o.frequency.value = 440 * Math.pow(2, (midi - 69) / 12);
  g.gain.setValueAtTime(Math.max(0.01, Math.min(1, volume)) * 0.5, a.currentTime);
  g.gain.exponentialRampToValueAtTime(0.001, a.currentTime + 0.3);
  o.connect(g).connect(a.destination);
  o.start(); o.stop(a.currentTime + 0.35);
}

/**
 * Chop-slice audition placeholder: a click plus a short tone whose pitch
 * rises with slice index and whose length follows the slice length.
 * This is NOT the sample audio — the companion has no sample bytes until
 * download/playback lands; the UI labels it as a placeholder.
 */
export function auditionSlicePlaceholder(index: number, start: number, end: number, volume = 0.6) {
  const v = Math.max(0.01, Math.min(1, volume));
  noise(v * 0.5, 0.03, 3000); // transient click at the slice head
  const a = ac(), o = a.createOscillator(), g = a.createGain();
  const dur = Math.max(0.08, Math.min(0.8, (end - start) * 2));
  o.type = 'sine';
  o.frequency.value = 220 * Math.pow(2, ((index - 1) % 12) / 12);
  g.gain.setValueAtTime(v * 0.45, a.currentTime);
  g.gain.exponentialRampToValueAtTime(0.001, a.currentTime + dur);
  o.connect(g).connect(a.destination);
  o.start(); o.stop(a.currentTime + dur + 0.05);
}

/** F19 schedule preview in the browser (mock mode): count-in bars
 * first, then playback bars; kick on odd beats, snare on even.
 * Returns a cancel function. This is browser audio only — on the
 * unit the click is monitor-only and stays out of recordings. */
export function previewMetronomeSchedule(
  bpm: number, bars: number, countInBars: number, volume: number,
): () => void {
  const timers: number[] = [];
  const secPerBeat = 60 / Math.max(20, Math.min(300, bpm));
  const totalBeats = (countInBars + bars) * 4;
  for (let beat = 0; beat < totalBeats; beat++) {
    const beatInBar = beat % 4;
    timers.push(window.setTimeout(
      () => metronomeClick(beatInBar, volume), beat * secPerBeat * 1000));
  }
  return () => timers.forEach((t) => window.clearTimeout(t));
}
