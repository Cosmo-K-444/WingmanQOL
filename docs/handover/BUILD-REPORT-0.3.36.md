# WingmanQOL 0.3.36 — Consolidated Build Report

- **Date**: 2026-12-18
- **Workspace**: `E:\Antigravity\WingmanQOL` (`E:\OpenCode\wingmanqol-review` untouched)
- **Branch**: `antigravity-20261218`
- **Start HEAD**: `24c213052f7191302fea4e531f15a54757d90533`
- **Commit status**: Working tree uncommitted (not merged to `main`, not pushed, not installed to MPC Sample card/unit)
- **Version**: `0.3.36` (bumped from `0.3.35` across all sources)

---

## 1. Consolidated Scope Implemented

### Core C++ Mod & Service (`mod/`)
- **Version & Hook Fail-Closed Safety**: Bumped `kModVersion = "0.3.36"` in [wingman.hpp](../../mod/include/wingman/wingman.hpp). Expanded `defaultHookTable()` ([core.cpp](../../mod/src/core.cpp)) and [hook-points.conf.example](../../mod/config/hook-points.conf.example) with explicit unpinned `HookPoint` slots (`pinned = false`) for every missing in-process stock hook (`song.arrange-state`, `song.dfos-overlay`, `tracks.timeline-edit`, `sequence.transform-write`, `sample.engine-edit`, `chop.assign-extract`, `sample-select.kit-assign`, `mixer.engine-control`, `padfx.engine-control`, `sample-record.audio-engine`, `seq-record.overdub-overlay`, `feedback.audio-tap`, `feedback.route-stop`).
- **Real File, DFOS Trash, Snapshot & Security Operations** ([core.cpp](../../mod/src/core.cpp), [media_ops.cpp](../../mod/src/media_ops.cpp), [server.cpp](../../mod/src/server.cpp)):
  - Added `/api/files/rename` (updates matching `.wmqol` sidecars), `/api/files/delete` (DFOS-style non-destructive move to `WingmanQOL/Trash` or `/data/WingmanQOL/Trash` with `.manifest.json`, item count, and byte size; `confirm:true` required), `/api/files/trash`, `/api/files/restore` (`confirm:true`), `/api/files/move` (`confirm:true`), `/api/files/copy`, `/api/files/mkdir`, `/api/files/snapshots`, `/api/files/snapshot-restore` (`confirm:true`).
  - `PathGuard::deleteRefusalReason` & `InternalGuard::deleteRefusalReason` refuse loaded project folders/parents, root `autorun.sh`/`autorun`, `.` system folders, `WingmanQOL` mod folder, `TempProjects`, and `/data` top-level protected folders.
  - `/api/files` hides `autorun`, `autorun.sh`, `System`, and dot-prefixed entries by default. `/api/files/internal/upload` supports `?importFolder=true` only inside `InternalGuard::importFolderAllowed`.
  - Preserved HTTPS-only `:7443` transport (zero active HTTP `7411` listeners or fallbacks).
- **Audio Probe, Wingman DSP & Expansion / Kit / Keygroup / `.xpn` / `.sxq` Engine** ([media_ops.cpp](../../mod/src/media_ops.cpp), [server.cpp](../../mod/src/server.cpp)):
  - `/api/files/sample-info`: Real RIFF/WAVE PCM (8/16/24/32/IEEE float) reader + peak bins + `detectKey`, FLAC `fLaC` STREAMINFO header probe, MP3 probe. Reports exact `decodeStatus` (`native-loaded`, `preview-only`, `failed`, `unavailable`).
  - `/api/files/process-wav`: Real pure C++ WAV DSP (`trim`, `reverse`, `normalize`, `gainDb`, `fadeInMs`, `fadeOutMs`, resampling `wingman-dsp`), failing closed (`unavailable`) on unbundled external stretch engines (`rubberband-r2`, `rubberband-r3`, `signalsmith`).
  - `/api/files/scan-expansions`: Scans Card `EXPANSIONS`, `Expansions`, `Kit Home`, `currentFolder`, and Internal `/data/Kits`, `/data/Samples`, `/data/Projects` for `.xpj`, `.xpm`, `.xtd`, `.xpn`, `.mpcsample`, `.sxq`, `.wav`, `.flac`, `.mp3`; parses `Expansion.xml` (`Title`, `Manufacturer`, `Description`, `Image`) and marks duplicate filenames.
  - `/api/files/inspect-kit` & `/api/files/unpack-xpn`: Parses `.xpm` Drum & Keygroup XML preserving all layers (`velocity`, `cycle`, `random`, `simultaneous`/stack, `VelStart`/`VelEnd`, `RootNote`, tune/pan/vol, semitone delta to target pad) and scanning for missing sample files; parses `.sxq` sequence metadata; lists ZIP central directory & unpacks `.xpn` (method 0 STORED and method 8 DEFLATE via `dlopen("libz.so.1")`) with traversal blocking and no silent overwrite.
- **0.3.36 Extended Page Models & `.wmqol` Sidecars** ([wingman0336.cpp](../../mod/src/wingman0336.cpp), [state.cpp](../../mod/src/state.cpp)):
  - `wingman0336` persisted inside `.wmqol` alongside `phase2` and `phase3` (preserving unknown fields).
  - Covers DFOS Song Arrange + `flatten_song_to_sequence`, Track `trackType`/`midiClock`/`muteGroup`/`copy_track_region`/`paste_track_region`/`explode_track` (confirm)/`add_audio_region`, Sequence bank/tempoMode/capture/recall, Chop 128 slices A–H + `chop_extract`/`chop_assign_all` (confirm), Sample/Stem jobs queue + cancel + honest missing-weights/library failures, Match Key + Kit/Keygroup/SXQ partial-load missing-pad clearing + decoded FLAC/MP3 source tracking, Mixer (4 inserts, sends, returns, outputs, multi-select, mute groups, kill EQ, auto mode/shape), Pad FX (stack up to 4, latch, Fixed fader, Flex Beat, Color Comp, hide states, print/remove confirm; **F43 explicitly rejected**), Sample Record (Rear+USB, Input FX 1–3, To Seq, 4-loop Looper, skip-back 40s, Flatten/Keep/Discard confirm), Seq Record (`overdubNewTrack` default `false`, `SHIFT+B1`, empty pass = no new track, copied name+number, `tracks_full_choice` `B1`/`B2`/`B3` without overwrite), and Debug Black Box (`/api/debug/blackbox`, `/api/debug/crash-dumps` retaining max 5 dumps without secrets/audio, `/api/debug/restart`, slow action timer >=50ms).

### Companion UI & MCP (`companion/`)
- Bumped `COMPANION_VERSION = '0.3.36'` ([store.ts](../../companion/src/store.ts)) and `"version": "0.3.36"` ([package.json](../../companion/package.json)).
- Added React `CompanionErrorBoundary` with Crash Alert + Reload button + Persistent Previous Crash Banner in [App.tsx](../../companion/src/App.tsx), plus live `SHIFT` indicator for `SHIFT+B1` Overdub toggle.
- Upgraded `blackboxActions` (500-entry ring buffer) in [store.ts](../../companion/src/store.ts) to capture button `sourceId`, test colour (`sampqol`/`dfos`/`both`/`core`), duration ms, and slow flag (>=50ms).
- Updated [Pages.tsx](../../companion/src/components/Pages.tsx), [Panels.tsx](../../companion/src/components/Panels.tsx), [Phase2Panels.tsx](../../companion/src/components/Phase2Panels.tsx), [Phase3Panels.tsx](../../companion/src/components/Phase3Panels.tsx), and [RoutingMirror.tsx](../../companion/src/components/RoutingMirror.tsx) across all 15 sidebar pages + Follow Unit, keeping temporary test source outline classes (`.src-sampqol`, `.src-dfos`, `.src-both`), required confirm popups, honest route labels, and no F43 / Mirror blind-text controls.
- Added browser WebAudio FLAC/MP3 `AudioContext.decodeAudioData` -> 16-bit PCM WAV transcode + peak extraction in [audio.ts](../../companion/src/audio.ts) (`decodeAndEncodeWav`).
- Expanded MCP server ([index.mjs](../../companion/mcp-server/index.mjs)) & test suite ([test.mjs](../../companion/mcp-server/test.mjs)) from 97 to **139 tools** with explicit `confirm:true` guards on all new destructive tools.

---

## 2. Route Analysis & Dependency Notices

- Full control-by-control matrix and missing in-process hook evidence: see [ROUTE-ANALYSIS-0.3.36.md](ROUTE-ANALYSIS-0.3.36.md).
- **External DSP / Stem / Codec Dependency & Licence Audit (`18 Dec 2026` Decisions)**:
  - **Warp / Stretch**: Spec selects **Rubber Band** (`R2` unit default, `R3` PC/HQ; GPLv2/commercial) + **Signalsmith Stretch** (MIT) + **Wingman DSP** simple process. In this build, pure C++ **Wingman DSP** runs locally (`dsp.cpp` + `media_ops.cpp`); external Rubber Band and Signalsmith binaries are not bundled and report `unavailable` with no silent fallback.
  - **Stem Separation**: On-unit choices **Spleeter** (MIT) & **HT-Demucs** (MIT); Companion choices **Spleeter**, **HT-Demucs**, **SCNet** (MIT), **Open-Unmix** (MIT) via **ONNX Runtime Web** (MIT, WebGPU/WebAssembly). Neither ONNX Runtime binaries nor `.onnx` model weights are bundled in the workspace; stem jobs fail closed with exact missing-weights status and licence notices visible.
  - **FLAC / MP3 (`dr_flac` / `dr_mp3`)**: `dr_flac.h` / `dr_mp3.h` (MIT-0/Unlicense) are not vendored in `mod/`. Unit C++ performs native container header probe (`preview-only`), while Companion decodes FLAC/MP3 via browser `AudioContext.decodeAudioData`, transcodes to 16-bit WAV into `WingmanQOL/ProjectData/`, and logs original source paths in `.wmqol` (`transcoded-loaded`).

---

## 3. Verification Results

### Passed Checks (Run After Final Code Edits)
| Check | Command | Result |
|---|---|---|
| Version Labels (Repo & Staged Package) | `sh tools/check-version-labels.sh` | **PASS** — `version gate: all current labels 0.3.36` |
| Companion TypeScript + Vite Build | `cd companion && npm.cmd run build` | **PASS** — `tsc -b` 0 errors, Vite built 45 modules (`dist/assets/index-BjCFhcL-.js` 445.44 kB) |
| MCP HTTPS Smoke Test | `cd companion && npm.cmd run test:mcp` | **PASS** — 139 tools verified, `http://` refused (HTTPS-only), `trash_file` confirm guard verified, `debug_blackbox` secrets=false verified, loopback guard verified (`MCP TEST PASS`) |
| C++ `aarch64` Cross-Compile + Link | `cmake -S mod -B build-aarch64 -G Ninja ... && cmake --build build-aarch64` | **PASS** — 19/19 targets compiled & linked (`libwingman_core.a`, `libwingmanqol.so`, `libwingman-helper.so`, `wingman-service`) via Zig 0.17.1 (`Clang 22.1.8`) |
| C++ Unit Test Binary Cross-Compile | `aarch64-linux-gnu-g++.cmd ... tests/mod/test_main.cpp ... -o wingman-tests-aarch64` | **PASS** — Compiled & linked with 0 errors |
| Card Layout Package (`tools/package-card.sh`) | `sh tools/package-card.sh build-aarch64/card-staging build-aarch64` | **PASS** — Generated `mcp-pc/wingman-mcp-pc.zip`, `mod-pins.conf`, and verified staged version labels `0.3.36` |
| Active HTTP `7411` Code Scan | `Select-String ... -Pattern "7411"` | **PASS** — Comments/UI removal badges only; zero active 7411 binds/clients |

### Partially Run / Not Run on Windows Build Host (Exact Reasons)
- **C++ Unit Tests Runtime (`wingman-tests-aarch64`)**: Compiled cleanly for `aarch64-linux-gnu`, **not executed** because this Windows host has no `aarch64` Linux / POSIX runtime, WSL, or Docker.
- **Helper Capture `LD_PRELOAD` Test (`tests/mod/test_helper_capture.sh`)**: **Not run** because it requires executing a Linux `LD_PRELOAD` target ELF.
- **Supervisor Shell Suite (`tests/mod/test_supervisor.sh`)**: Observed `supervisor_ok=163 supervisor_fail=28` on Windows Git Bash (MSYS2 environment helper-sourcing failures such as `wm_reboot_b2_mode: command not found`, pre-existing environmental gap matching `STATUS-0.3.35.md`).
- **Live Unit Hardware Tests (HTTPS `:7443`, ALSA MIDI, Remote Screen, Helper Surface Capture, Audio Tap)**: **Not run**; build was not installed to the MPC Sample hardware/card.

---

## 4. Card Package Details

- **Package Archive**: `E:\Antigravity\WingmanQOL\WingmanQOL-0.3.36-card.zip`
- **Staged Folder**: `E:\Antigravity\WingmanQOL\build-aarch64\card-staging`
- **Archive Size**: `13,815,617` bytes
- **SHA-256**: `B172B0E22AA7569ED652F4D3F332F30574FECB3EB25A6D1CAA4DDAB69B55722C`

---

## 5. Modified & Added Files

- **Git Diff Summary (tracked modified files)**: 24 modified files, `+1653` insertions, `-264` deletions:
  - `companion/mcp-server/index.mjs`, `companion/mcp-server/test.mjs`, `companion/package.json`
  - `companion/src/App.tsx`, `companion/src/api.ts`, `companion/src/audio.ts`, `companion/src/store.ts`, `companion/src/types.ts`
  - `companion/src/components/Pages.tsx`, `Panels.tsx`, `Phase2Panels.tsx`, `Phase3Panels.tsx`, `RoutingMirror.tsx`
  - `mod/CMakeLists.txt`, `mod/config/hook-points.conf.example`, `mod/config/settings.conf.example`
  - `mod/include/wingman/wingman.hpp`, `mod/scripts/autorun.sh`, `mod/scripts/supervisor.sh`, `mod/scripts/supervisor-lib.sh`
  - `mod/src/core.cpp`, `mod/src/server.cpp`, `mod/src/state.cpp`, `tests/mod/test_main.cpp`
- **New Files Created**:
  - [mod/src/media_ops.cpp](../../mod/src/media_ops.cpp)
  - [mod/src/wingman0336.cpp](../../mod/src/wingman0336.cpp)
  - [docs/handover/ROUTE-ANALYSIS-0.3.36.md](ROUTE-ANALYSIS-0.3.36.md)
  - [docs/handover/BUILD-REPORT-0.3.36.md](BUILD-REPORT-0.3.36.md)

---

## 6. SampQOL Method Deviations Flagged

1. External HTTPS service (`wingman-service`) + `LD_PRELOAD` helper + `.wmqol` sidecars are used instead of patching proprietary `/usr/bin/MPC Sample` binary widgets/unpinned structs; all unpinned engine hooks ship fail-closed (`pinned = false`).
2. DFOS Song Arrange, Tracks-Full (`B1/B2/B3`), and `SHIFT+B1` Overdub overlays run in Companion + `StateModel` rather than an unpinned on-device DRM/framebuffer draw hook.
3. HTTP `7411` is removed completely (HTTPS `7443` only), and no Remote Screen password input exists in Companion.
4. File deletion routes exclusively through DFOS-style restorable Trash (`WingmanQOL/Trash`), blocking active loaded projects and system/`autorun.sh` paths.
