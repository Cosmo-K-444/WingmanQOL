# WingmanQOL 0.3.64 Consolidated Build Report (Companion WASM Formant Warp)

- **Date:** 25 Dec 2026
- **Branch:** `antigravity-20261218` (all uncommitted `0.3.63` changes kept intact; `main` untouched/unmerged)
- **Git actions:** **NOT** committed, **NOT** pushed, **NOT** installed, **NOT** rebooted.
- **Changed file count:** `42` tracked modified/deleted files (`+1,837 / -2,590`, excluding removed `mod/bin/lib/` & SMB/AFP licence files) + new WASM sources/binaries/UI files (`companion/wasm-src/`, `companion/public/wasm/`, `companion/src/warp/`, `companion/src/components/WarpEditorPane.tsx`).

---

## 1. Packaged Artifacts

| Package | Path | Size | SHA-256 |
| --- | --- | --- | --- |
| **0.3.64 (new)** | `E:\Antigravity\WingmanQOL\WingmanQOL-0.3.64-card.zip` | `19,880,184` B (18.96 MiB) | `a2279438a3ac3c5e15831e4316a4f18379da372041fa953b989893f10b185bd8` |
| **0.3.63 (untouched)** | `E:\Antigravity\WingmanQOL\WingmanQOL-0.3.63-card.zip` | `19,697,022` B (18.78 MiB) | `f2dfc29c3dd7730be4a2902a1b846ddd4988ef4a0eb7609ce441f09a7a7f3283` |

### `0.3.64` Zip Audit
- Entries: **`66`** (forward slashes only; **`0`** backslashes)
- CRLF in text files: **`0`**
- SMB/AFP binaries, libs, or `bin/lib/`: **`0`**
- `mod-pins.conf`: **`41`** entries (`<sha256>  <relpath>`, no asterisks, **`0`** mismatches)
- WASM assets: `WingmanQOL/companion/wasm/warp-rubberband.wasm` (`403,307` B), `WingmanQOL/companion/wasm/warp-signalsmith.wasm` (`81,573` B), `WingmanQOL/companion/assets/warpWorker-CXuB3k5q.js` (`2.69 kB`)
- Standalone device helpers retained untouched: `WingmanQOL/bin/warp-rubberband`, `WingmanQOL/bin/warp-signalsmith` + 3 licences (`RUBBERBAND-COPYING.txt`, `SIGNALSMITH-LINEAR-LICENSE.txt`, `SIGNALSMITH-STRETCH-LICENSE.txt`)

---

## 2. Node.js WebAssembly Smoke Test Results

Both modules compiled with `zig c++ -target wasm32-wasi-musl -mexec-model=reactor -Oz -std=c++17` (`-fno-exceptions` for Signalsmith; minimal `__cxa_throw`/`__cxa_allocate_exception` abort stubs for `RubberBandSingle.cpp` + `-lwasi-emulated-mman`), running single-threaded with **no COOP/COEP headers required**.

Test input: `0.5 s` stereo `44.1 kHz` `440 Hz` sine (`22,050` frames, `ch=2`).

| Engine | Raw Size | Case | Output Frames | RMS | NaN | Time |
| --- | --- | --- | --- | --- | --- | --- |
| `rubberband-r3` | `403,307` B | `Standard` (`1.25×`, `+3 st`) | `27563 / 27563` | `0.3497` | `0` | `102 ms` |
| `rubberband-r3` | `403,307` B | `Formant100` (`1.0×`, `+5 st`, `100%`) | `22050 / 22050` | `0.1176` | `0` | `123 ms` |
| `rubberband-r3` | `403,307` B | `RePitch` (`-4 st`, linked speed) | `27781 / 27781` | `0.3536` | `0` | `0 ms` |
| `rubberband-r3` | `403,307` B | `Timemap` (`[0,0, 11025,14000, 22050,27562]`) | `26368 / 27563` | `0.3160` | `0` | `41 ms` |
| `signalsmith` | `81,573` B | `Standard` (`1.25×`, `+3 st`) | `27563 / 27563` | `0.3430` | `0` | `17 ms` |
| `signalsmith` | `81,573` B | `Formant100` (`1.0×`, `+5 st`, `100%`) | `22050 / 22050` | `0.2495` | `0` | `9 ms` |
| `signalsmith` | `81,573` B | `RePitch` (`-4 st`, linked speed) | `27781 / 27781` | `0.3536` | `0` | `0 ms` |
| `signalsmith` | `81,573` B | `Timemap` (`[0,0, 11025,14000, 22050,27562]`) | `27563 / 27563` | `0.3528` | `0` | `12 ms` |

---

## 3. All Build & Test Checks

| Check | Result |
| --- | --- |
| `sh tools/check-version-labels.sh` | **PASS** (`version gate: all current labels 0.3.64`) |
| Companion `tsc -b && vite build` | **PASS** (`3.06 s`, ES worker + lazy `.wasm` copied to `dist/wasm/`) |
| Companion `npm.cmd run test:mcp` | **PASS** (`139` tools, HTTPS-only) |
| Node.js WASM smoke test (8 cases) | **PASS** (`ALL WASM SMOKE TESTS PASS`) |
| `aarch64` rebuild (`mod/`) | **PASS** (`libwingman_core.a`, `libwingmanqol.so`, `wingman-service`) |

---

## 4. What Was Added / Changed for `0.3.64`

- **WASM engines:** [repitch.h](file:///E:/Antigravity/WingmanQOL/companion/wasm-src/repitch.h), [warp_rubberband_wasm.cpp](file:///E:/Antigravity/WingmanQOL/companion/wasm-src/warp_rubberband_wasm.cpp), [warp_signalsmith_wasm.cpp](file:///E:/Antigravity/WingmanQOL/companion/wasm-src/warp_signalsmith_wasm.cpp)
- **Web Worker & client:** [types.ts](file:///E:/Antigravity/WingmanQOL/companion/src/warp/types.ts), [warpWorker.ts](file:///E:/Antigravity/WingmanQOL/companion/src/warp/warpWorker.ts), [warpClient.ts](file:///E:/Antigravity/WingmanQOL/companion/src/warp/warpClient.ts), [vite.config.ts](file:///E:/Antigravity/WingmanQOL/companion/vite.config.ts)
- **Backend MIME fix:** Added `.wasm` → `application/wasm` in [server.cpp](file:///E:/Antigravity/WingmanQOL/mod/src/server.cpp#L457-L461)
- **Companion UI:** [WarpEditorPane.tsx](file:///E:/Antigravity/WingmanQOL/companion/src/components/WarpEditorPane.tsx), [Phase2Panels.tsx](file:///E:/Antigravity/WingmanQOL/companion/src/components/Phase2Panels.tsx), [styles.css](file:///E:/Antigravity/WingmanQOL/companion/src/styles.css)
  - Clicking `WARP` swaps **only the upper waveform area**; Bank A–H and 4×4 pads stay visible and clickable underneath.
  - Left `175px` strip: Mode (`Standard` default, `Formant`, `Re-Pitch`), horizontal `Formants` bar (`0–100%`, default `100%`, disabled at `0 st` or non-Formant mode), `BPM` with `/2` and `×2`, `Pitch (st)` knob, `Quantize Grid` (`1/4`, `1/8`, `1/8T`, `1/8 + 1/8T`, `1/16`, `1/16T`, `1/16 + 1/16T`, `1/32`), `Amount` knob (`0–100%`), `Apply`. Zero fake controls (`Envelope`, `Scale`, `Groove` omitted).
  - Right waveform pane: sample info strip (name, rate, bit depth, channels), bar/beat ruler (`1, 1.2, 1.3…`), vertical grid lines, grey auto-transient triangles, orange draggable monotonic warp markers (double-click ruler to add, double-click marker to remove, Shift-drag off-grid), and bottom bar (`Preview`, `Reset Markers`, `Replace Sample` with confirm dialog → normalize path → `POST /api/files/upload` snapshot + atomic rename → peak/WAV cache bust + RAM reload reminder).
  - Persists per-sample `{ mode, formants, bpm, pitchSt, quantizeGrid, amountPct, pinnedMarkers[] }` under `sampleExtra.formantWarpByPath[samplePath]` via `set_sample_extra`.

---

## 5. Windows-vs-MPC-Sample Verification Limits

- **Verified on Windows:** Compilation of both `.wasm` engines, Node.js WebAssembly execution across all 4 modes/timemap, Companion TS/Vite production build (including ES worker bundling), MCP HTTPS test, `aarch64` C++ rebuild, version label gate, and full zip/pin/LF audit.
- **Requires live browser + MPC Sample hardware:** HTTPS `7443` `.wasm` streaming load (`application/wasm`), Web Audio `PREVIEW` ear test (especially `Formant` vocal/harmonic timbre on both `rubberband-r3` and `signalsmith`), drag/double-click ergonomics on the waveform ruler, `REPLACE SAMPLE` round-trip (`POST /api/files/upload` snapshot + atomic rename), `.wmqol` sidecar persistence across reload, and whether stock MPC Sample reloads the replaced WAV automatically or needs a manual sample/project reload.
