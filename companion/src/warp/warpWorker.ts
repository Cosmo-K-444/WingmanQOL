/// <reference lib="webworker" />
import type { WarpEngineId, WarpMode } from './types';

interface WarpExports {
  memory: WebAssembly.Memory;
  _initialize?: () => void;
  wasm_malloc: (bytes: number) => number;
  wasm_free: (ptr: number) => void;
  warp_rubberband_pcm?: (
    inPtr: number, inFrames: number, channels: number, sampleRate: number,
    timeFactor: number, semitones: number, mode: number, formantPct: number,
    tmPtr: number, numPairs: number, outPtr: number, outFrames: number,
  ) => number;
  warp_signalsmith_pcm?: (
    inPtr: number, inFrames: number, channels: number, sampleRate: number,
    timeFactor: number, semitones: number, mode: number, formantPct: number,
    tmPtr: number, numPairs: number, outPtr: number, outFrames: number,
  ) => number;
}

const instances = new Map<WarpEngineId, Promise<WarpExports>>();

function createMinimalWasiImports(getMemory: () => WebAssembly.Memory | null) {
  const noop = () => 0;
  return {
    wasi_snapshot_preview1: {
      proc_exit: (code: number) => { throw new Error(`WASM exited with code ${code}`); },
      fd_write: (_fd: number, iovsPtr: number, iovsLen: number, nwrittenPtr: number) => {
        const mem = getMemory();
        if (!mem) return 0;
        const dv = new DataView(mem.buffer);
        let written = 0;
        for (let i = 0; i < iovsLen; i++) {
          written += dv.getUint32(iovsPtr + i * 8 + 4, true);
        }
        dv.setUint32(nwrittenPtr, written, true);
        return 0;
      },
      fd_close: noop,
      fd_read: (_fd: number, _iovs: number, _len: number, nreadPtr: number) => {
        const mem = getMemory();
        if (mem) new DataView(mem.buffer).setUint32(nreadPtr, 0, true);
        return 0;
      },
      fd_seek: (_fd: number, _off: bigint, _whence: number, newOffPtr: number) => {
        const mem = getMemory();
        if (mem) new DataView(mem.buffer).setBigUint64(newOffPtr, 0n, true);
        return 0;
      },
      fd_fdstat_get: () => 8,
      fd_prestat_get: () => 8,
      fd_prestat_dir_name: () => 8,
      environ_sizes_get: (countPtr: number, sizePtr: number) => {
        const mem = getMemory();
        if (mem) {
          const dv = new DataView(mem.buffer);
          dv.setUint32(countPtr, 0, true);
          dv.setUint32(sizePtr, 0, true);
        }
        return 0;
      },
      environ_get: noop,
      args_sizes_get: (countPtr: number, sizePtr: number) => {
        const mem = getMemory();
        if (mem) {
          const dv = new DataView(mem.buffer);
          dv.setUint32(countPtr, 0, true);
          dv.setUint32(sizePtr, 0, true);
        }
        return 0;
      },
      args_get: noop,
      clock_time_get: (_id: number, _prec: bigint, outPtr: number) => {
        const mem = getMemory();
        if (mem) {
          new DataView(mem.buffer).setBigUint64(outPtr, BigInt(Math.floor(performance.now() * 1e6)), true);
        }
        return 0;
      },
      random_get: (bufPtr: number, bufLen: number) => {
        const mem = getMemory();
        if (mem) {
          const view = new Uint8Array(mem.buffer, bufPtr, bufLen);
          crypto.getRandomValues(view);
        }
        return 0;
      },
      sched_yield: noop,
    },
  };
}

function loadEngine(engine: WarpEngineId, wasmUrl: string): Promise<WarpExports> {
  const cached = instances.get(engine);
  if (cached) return cached;
  const p = (async () => {
    let memRef: WebAssembly.Memory | null = null;
    const imports = createMinimalWasiImports(() => memRef);
    const resp = await fetch(wasmUrl);
    if (!resp.ok) throw new Error(`Failed to fetch ${wasmUrl} (${resp.status})`);
    const bytes = await resp.arrayBuffer();
    const { instance } = await WebAssembly.instantiate(bytes, imports);
    const exp = instance.exports as unknown as WarpExports;
    memRef = exp.memory;
    if (typeof exp._initialize === 'function') exp._initialize();
    return exp;
  })();
  instances.set(engine, p);
  p.catch(() => instances.delete(engine));
  return p;
}

export interface WarpWorkerRequest {
  id: number;
  engine: WarpEngineId;
  wasmUrl: string;
  interleaved: Float32Array;
  inFrames: number;
  channels: number;
  sampleRate: number;
  timeFactor: number;
  semitones: number;
  mode: WarpMode;
  formantPct: number;
  timeMapPairs: Int32Array;
  outFrames: number;
}

export interface WarpWorkerResponse {
  id: number;
  ok: boolean;
  error?: string;
  outInterleaved?: Float32Array;
  outFrames?: number;
  elapsedMs?: number;
}

self.onmessage = async (ev: MessageEvent<WarpWorkerRequest>) => {
  const req = ev.data;
  const t0 = performance.now();
  try {
    const exp = await loadEngine(req.engine, req.wasmUrl);
    const fn = req.engine === 'signalsmith' ? exp.warp_signalsmith_pcm : exp.warp_rubberband_pcm;
    if (typeof fn !== 'function') {
      throw new Error(`WASM export missing for engine ${req.engine}`);
    }
    const modeCode = req.mode === 'formant' ? 1 : req.mode === 'repitch' ? 2 : 0;
    const inBytes = req.interleaved.byteLength;
    const outBytes = req.outFrames * req.channels * 4;
    const tmBytes = req.timeMapPairs.byteLength;

    const inPtr = exp.wasm_malloc(inBytes);
    const outPtr = exp.wasm_malloc(outBytes);
    const tmPtr = tmBytes > 0 ? exp.wasm_malloc(tmBytes) : 0;
    try {
      new Float32Array(exp.memory.buffer, inPtr, req.interleaved.length).set(req.interleaved);
      if (tmPtr && tmBytes > 0) {
        new Int32Array(exp.memory.buffer, tmPtr, req.timeMapPairs.length).set(req.timeMapPairs);
      }
      const numPairs = Math.floor(req.timeMapPairs.length / 2);
      const got = fn(
        inPtr, req.inFrames, req.channels, req.sampleRate,
        req.timeFactor, req.semitones, modeCode, req.formantPct,
        tmPtr, numPairs, outPtr, req.outFrames,
      );
      if (got < 0) throw new Error(`${req.engine} returned error code ${got}`);
      const outCopy = new Float32Array(req.outFrames * req.channels);
      outCopy.set(new Float32Array(exp.memory.buffer, outPtr, outCopy.length));
      const resp: WarpWorkerResponse = {
        id: req.id,
        ok: true,
        outInterleaved: outCopy,
        outFrames: req.outFrames,
        elapsedMs: Math.round(performance.now() - t0),
      };
      self.postMessage(resp, [outCopy.buffer]);
    } finally {
      exp.wasm_free(inPtr);
      exp.wasm_free(outPtr);
      if (tmPtr) exp.wasm_free(tmPtr);
    }
  } catch (err) {
    const resp: WarpWorkerResponse = {
      id: req.id,
      ok: false,
      error: err instanceof Error ? err.message : String(err),
    };
    self.postMessage(resp);
  }
};
