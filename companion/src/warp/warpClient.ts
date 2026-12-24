import type { WarpWorkerRequest, WarpWorkerResponse } from './warpWorker';
import {
  buildMonotonicTimeMap,
  type DecodedWav,
  type FormantWarpSettings,
  type WarpEngineId,
} from './types';

let worker: Worker | null = null;
let nextId = 1;
const pending = new Map<number, {
  resolve: (r: WarpWorkerResponse) => void;
  reject: (e: Error) => void;
}>();

function ensureWorker(): Worker {
  if (!worker) {
    worker = new Worker(new URL('./warpWorker.ts', import.meta.url), { type: 'module' });
    worker.onmessage = (ev: MessageEvent<WarpWorkerResponse>) => {
      const msg = ev.data;
      const p = pending.get(msg.id);
      if (!p) return;
      pending.delete(msg.id);
      if (msg.ok) p.resolve(msg);
      else p.reject(new Error(msg.error || 'WASM warp failed'));
    };
    worker.onerror = (ev) => {
      const err = new Error(ev.message || 'WASM warp worker crashed');
      for (const [, p] of pending) p.reject(err);
      pending.clear();
      worker?.terminate();
      worker = null;
    };
  }
  return worker;
}

export async function renderWarpWasm(
  wav: DecodedWav,
  engine: WarpEngineId,
  baseBpm: number,
  settings: FormantWarpSettings,
): Promise<{ outInterleaved: Float32Array; outFrames: number; elapsedMs: number }> {
  const safeBaseBpm = Math.max(20, Math.min(300, baseBpm || 120));
  const safeTargetBpm = Math.max(20, Math.min(300, settings.bpm || safeBaseBpm));
  const pitchScale = Math.pow(2, settings.pitchSt / 12);
  const timeFactor = settings.mode === 'repitch'
    ? Math.max(0.25, Math.min(4.0, 1 / pitchScale))
    : Math.max(0.25, Math.min(4.0, safeBaseBpm / safeTargetBpm));
  const outFrames = Math.max(64, Math.round(wav.frames * timeFactor));
  const timeMapPairs = buildMonotonicTimeMap(settings.pinnedMarkers, wav.frames, outFrames);
  const wasmUrl = engine === 'signalsmith'
    ? '/wasm/warp-signalsmith.wasm'
    : '/wasm/warp-rubberband.wasm';

  const id = nextId++;
  const copyIn = new Float32Array(wav.interleaved);
  const w = ensureWorker();
  const req: WarpWorkerRequest = {
    id,
    engine,
    wasmUrl,
    interleaved: copyIn,
    inFrames: wav.frames,
    channels: wav.channels,
    sampleRate: wav.sampleRate,
    timeFactor,
    semitones: settings.pitchSt,
    mode: settings.mode,
    formantPct: settings.formants,
    timeMapPairs,
    outFrames,
  };
  const resp = await new Promise<WarpWorkerResponse>((resolve, reject) => {
    pending.set(id, { resolve, reject });
    w.postMessage(req, [copyIn.buffer]);
  });
  return {
    outInterleaved: resp.outInterleaved ?? new Float32Array(0),
    outFrames: resp.outFrames ?? outFrames,
    elapsedMs: resp.elapsedMs ?? 0,
  };
}

let activeAudioCtx: AudioContext | null = null;
let activeSource: AudioBufferSourceNode | null = null;

export function stopWarpPreview(): void {
  try { activeSource?.stop(); } catch { /* already stopped */ }
  activeSource = null;
}

export function playWarpPreview(
  interleaved: Float32Array,
  frames: number,
  channels: number,
  sampleRate: number,
): void {
  stopWarpPreview();
  if (!activeAudioCtx || activeAudioCtx.state === 'closed') {
    activeAudioCtx = new AudioContext();
  }
  if (activeAudioCtx.state === 'suspended') {
    void activeAudioCtx.resume();
  }
  const ab = activeAudioCtx.createBuffer(channels, frames, sampleRate);
  for (let c = 0; c < channels; c++) {
    const ch = ab.getChannelData(c);
    for (let i = 0; i < frames; i++) ch[i] = interleaved[i * channels + c] ?? 0;
  }
  const src = activeAudioCtx.createBufferSource();
  src.buffer = ab;
  src.connect(activeAudioCtx.destination);
  src.onended = () => { if (activeSource === src) activeSource = null; };
  activeSource = src;
  src.start();
}
