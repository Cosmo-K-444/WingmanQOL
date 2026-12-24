export type WarpMode = 'standard' | 'formant' | 'repitch';
export type WarpEngineId = 'rubberband-r3' | 'signalsmith';
export type QuantizeGridId =
  | '1/4'
  | '1/8'
  | '1/8T'
  | '1/8+1/8T'
  | '1/16'
  | '1/16T'
  | '1/16+1/16T'
  | '1/32';

export const QUANTIZE_GRIDS: QuantizeGridId[] = [
  '1/4',
  '1/8',
  '1/8T',
  '1/8+1/8T',
  '1/16',
  '1/16T',
  '1/16+1/16T',
  '1/32',
];

export interface PinnedWarpMarker {
  id: string;
  srcFrame: number; // source sample frame
  dstFrame: number; // target output sample frame
}

export interface FormantWarpSettings {
  mode: WarpMode;
  formants: number;       // 0..100 (default 100)
  bpm: number;            // target BPM
  pitchSt: number;        // semitones (-24..+24)
  quantizeGrid: QuantizeGridId;
  amountPct: number;      // 0..100
  pinnedMarkers: PinnedWarpMarker[];
}

export const DEFAULT_FORMANT_WARP: FormantWarpSettings = {
  mode: 'standard',
  formants: 100,
  bpm: 120,
  pitchSt: 0,
  quantizeGrid: '1/16',
  amountPct: 100,
  pinnedMarkers: [],
};

export interface DecodedWav {
  sampleRate: number;
  channels: number;
  bitsPerSample: number;
  frames: number;
  interleaved: Float32Array;
}

export function decodeWavBuffer(buf: ArrayBuffer): DecodedWav {
  const view = new DataView(buf);
  if (buf.byteLength < 44) throw new Error('WAV file shorter than 44 bytes');
  const tag = (off: number) =>
    String.fromCharCode(
      view.getUint8(off),
      view.getUint8(off + 1),
      view.getUint8(off + 2),
      view.getUint8(off + 3),
    );
  if (tag(0) !== 'RIFF' || tag(8) !== 'WAVE') {
    throw new Error('Not a RIFF/WAVE file');
  }
  let fmt = 0;
  let channels = 0;
  let sampleRate = 0;
  let bits = 0;
  let dataOff = 0;
  let dataLen = 0;
  let pos = 12;
  while (pos + 8 <= buf.byteLength) {
    const id = tag(pos);
    const sz = view.getUint32(pos + 4, true);
    pos += 8;
    if (pos + sz > buf.byteLength) break;
    if (id === 'fmt ' && sz >= 16) {
      fmt = view.getUint16(pos, true);
      channels = view.getUint16(pos + 2, true);
      sampleRate = view.getUint32(pos + 4, true);
      bits = view.getUint16(pos + 14, true);
    } else if (id === 'data') {
      dataOff = pos;
      dataLen = sz;
    }
    pos += sz + (sz & 1);
  }
  if (channels <= 0 || sampleRate <= 0 || dataLen === 0) {
    throw new Error('WAV missing valid fmt or data chunk');
  }
  const bytesPerSample = bits >> 3;
  if (bytesPerSample <= 0) throw new Error('Invalid WAV bit depth');
  const frames = Math.floor(dataLen / (channels * bytesPerSample));
  const out = new Float32Array(frames * channels);

  if (fmt === 1 && bits === 16) {
    for (let i = 0; i < frames * channels; i++) {
      out[i] = view.getInt16(dataOff + i * 2, true) / 32768;
    }
  } else if (fmt === 1 && bits === 24) {
    for (let i = 0; i < frames * channels; i++) {
      const o = dataOff + i * 3;
      let v = view.getUint8(o) | (view.getUint8(o + 1) << 8) | (view.getUint8(o + 2) << 16);
      if (v & 0x800000) v |= ~0xffffff;
      out[i] = v / 8388608;
    }
  } else if (fmt === 3 && bits === 32) {
    for (let i = 0; i < frames * channels; i++) {
      out[i] = view.getFloat32(dataOff + i * 4, true);
    }
  } else {
    throw new Error(`Unsupported WAV format (fmt=${fmt}, bits=${bits}); use 16/24-bit PCM or 32-bit float`);
  }
  return { sampleRate, channels, bitsPerSample: bits, frames, interleaved: out };
}

export function encodeWav16(
  interleaved: Float32Array,
  frames: number,
  channels: number,
  sampleRate: number,
): Blob {
  const dataSize = frames * channels * 2;
  const buf = new ArrayBuffer(44 + dataSize);
  const view = new DataView(buf);
  const writeStr = (off: number, s: string) => {
    for (let i = 0; i < s.length; i++) view.setUint8(off + i, s.charCodeAt(i));
  };
  writeStr(0, 'RIFF');
  view.setUint32(4, 36 + dataSize, true);
  writeStr(8, 'WAVE');
  writeStr(12, 'fmt ');
  view.setUint32(16, 16, true);
  view.setUint16(20, 1, true);
  view.setUint16(22, channels, true);
  view.setUint32(24, sampleRate, true);
  view.setUint32(28, sampleRate * channels * 2, true);
  view.setUint16(32, channels * 2, true);
  view.setUint16(34, 16, true);
  writeStr(36, 'data');
  view.setUint32(40, dataSize, true);
  let off = 44;
  for (let i = 0; i < frames * channels; i++) {
    const v = Math.max(-1, Math.min(1, interleaved[i] ?? 0));
    view.setInt16(off, Math.round(v * 32767), true);
    off += 2;
  }
  return new Blob([buf], { type: 'audio/wav' });
}

/** Return grid division positions inside one 4/4 bar (0..1 fraction of bar). */
export function gridFractionsInBar(grid: QuantizeGridId): number[] {
  const add = (set: Set<number>, count: number) => {
    for (let i = 0; i < count; i++) set.add(i / count);
  };
  const s = new Set<number>();
  switch (grid) {
    case '1/4': add(s, 4); break;
    case '1/8': add(s, 8); break;
    case '1/8T': add(s, 12); break;
    case '1/8+1/8T': add(s, 8); add(s, 12); break;
    case '1/16': add(s, 16); break;
    case '1/16T': add(s, 24); break;
    case '1/16+1/16T': add(s, 16); add(s, 24); break;
    case '1/32': add(s, 32); break;
  }
  return Array.from(s).sort((a, b) => a - b);
}

/** Snap a frame index to the nearest selected grid line for the given BPM. */
export function snapFrameToGrid(
  frame: number,
  sampleRate: number,
  bpm: number,
  grid: QuantizeGridId,
): number {
  const safeBpm = Math.max(20, Math.min(300, bpm || 120));
  const barFrames = (sampleRate * 60 * 4) / safeBpm;
  if (barFrames <= 0) return frame;
  const barIdx = Math.floor(frame / barFrames);
  const inBar = frame / barFrames - barIdx;
  const fracs = gridFractionsInBar(grid);
  let best = inBar;
  let bestDist = Infinity;
  for (const f of fracs) {
    const d = Math.abs(inBar - f);
    if (d < bestDist) { bestDist = d; best = f; }
  }
  const dEnd = Math.abs(inBar - 1);
  if (dEnd < bestDist) best = 1;
  return Math.max(0, Math.round((barIdx + best) * barFrames));
}

/** Detect transient onset frames from mono-summed interleaved PCM (0.35 / 60 ms defaults). */
export function detectTransientsFromPcm(
  wav: DecodedWav,
  threshold = 0.35,
  minSpacingMs = 60,
): number[] {
  const hop = Math.max(64, Math.round(wav.sampleRate * 0.005)); // 5 ms energy window
  const bins = Math.floor(wav.frames / hop);
  if (bins < 3) return [];
  const env = new Float32Array(bins);
  let maxPeak = 0;
  for (let b = 0; b < bins; b++) {
    let peak = 0;
    const base = b * hop * wav.channels;
    for (let i = 0; i < hop; i++) {
      let mono = 0;
      for (let c = 0; c < wav.channels; c++) {
        mono += Math.abs(wav.interleaved[base + i * wav.channels + c]);
      }
      mono /= wav.channels;
      if (mono > peak) peak = mono;
    }
    env[b] = peak;
    if (peak > maxPeak) maxPeak = peak;
  }
  if (maxPeak < 1e-4) return [];
  const minBins = Math.max(1, Math.round((minSpacingMs / 1000) * (wav.sampleRate / hop)));
  const hits: number[] = [];
  let last = -minBins;
  for (let b = 1; b < bins - 1; b++) {
    const rise = (env[b] - env[b - 1]) / maxPeak;
    const norm = env[b] / maxPeak;
    if (norm >= threshold && rise >= threshold * 0.35 && env[b] >= env[b + 1] && b - last >= minBins) {
      hits.push(b * hop);
      last = b;
    }
  }
  return hits;
}

/** Build strict monotonic [src0, dst0, src1, dst1, ...] Int32Array from pinned markers. */
export function buildMonotonicTimeMap(
  markers: PinnedWarpMarker[],
  inFrames: number,
  outFrames: number,
): Int32Array {
  if (markers.length === 0) return new Int32Array(0);
  const sorted = [...markers]
    .map((m) => ({
      src: Math.max(0, Math.min(inFrames, Math.round(m.srcFrame))),
      dst: Math.max(0, Math.min(outFrames, Math.round(m.dstFrame))),
    }))
    .sort((a, b) => a.src - b.src);
  const kept: { src: number; dst: number }[] = [];
  for (const pt of sorted) {
    if (kept.length === 0 || (pt.src > kept[kept.length - 1].src && pt.dst > kept[kept.length - 1].dst)) {
      kept.push(pt);
    }
  }
  if (kept.length === 0) return new Int32Array(0);
  if (kept[0].src > 0 && kept[0].dst > 0) kept.unshift({ src: 0, dst: 0 });
  if (kept[kept.length - 1].src < inFrames && kept[kept.length - 1].dst < outFrames) {
    kept.push({ src: inFrames, dst: outFrames });
  }
  if (kept.length < 2) return new Int32Array(0);
  const arr = new Int32Array(kept.length * 2);
  for (let i = 0; i < kept.length; i++) {
    arr[i * 2] = kept[i].src;
    arr[i * 2 + 1] = kept[i].dst;
  }
  return arr;
}
