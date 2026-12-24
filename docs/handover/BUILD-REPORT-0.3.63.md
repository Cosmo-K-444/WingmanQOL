# WingmanQOL 0.3.63 Consolidated Build Report

- **Date:** 25 Dec 2026
- **Branch:** `antigravity-20261218` (synced via `git reset --keep origin/antigravity-20261218` to `4b82d890c4197ae3d927ec472a745aa76e535062`; `main` untouched/unmerged)
- **Git actions:** **NOT** committed, **NOT** pushed, **NOT** installed, **NOT** rebooted (stopped as requested).
- **Cleanup performed:** Deleted stale untracked `install359.sh`, `manifest359.txt`, and `card-0357-out/`.
- **Changed file count:** `41` tracked modified/deleted files (`1741 insertions(+), 2566 deletions(-)`, excluding removed `mod/bin/lib/` and SMB/AFP licence files in `mod/bin/licences/`), plus this report and `WingmanQOL-0.3.63-card.zip`.

---

## 1. Packaged Artifact

| Field | Value |
| --- | --- |
| Path | `E:\Antigravity\WingmanQOL\WingmanQOL-0.3.63-card.zip` |
| Size | `19,697,022` bytes (18.78 MiB) |
| SHA-256 | `f2dfc29c3dd7730be4a2902a1b846ddd4988ef4a0eb7609ce441f09a7a7f3283` |
| Entries | `63` (forward-slash only via Python `zipfile`) |
| Backslashes in zip paths | `0` |
| CRLF in text files | `0` (verified across `.sh`, `.conf`, `.md`, `.txt`, `.json`, `.html`, `.css`, `.js`, `.mjs`, `.svg`, `.example`, `autorun.sh`, `READ-FIRST.md`, `mod-pins.conf`) |
| SMB/AFP files or `bin/lib/` | `0` |
| `mod-pins.conf` | `41` entries, `<sha256>  <relpath>` (two spaces, no asterisks), `0` mismatches |
| Warp helpers present | `WingmanQOL/bin/warp-rubberband` (`740,464` B), `WingmanQOL/bin/warp-signalsmith` (`493,616` B) |
| Licences present | `RUBBERBAND-COPYING.txt`, `SIGNALSMITH-LINEAR-LICENSE.txt`, `SIGNALSMITH-STRETCH-LICENSE.txt` |

> Note: Fixed a real packaging bug caught by the zip audit where `tools/package-card.sh` ran its LF pass before copying `firmware-pins.conf` and `supervisor.conf`. Moved the LF pass after config copy and before `mod-pins.conf` hashing.

---

## 2. Build & Test Results

| Check | Result | Notes |
| --- | --- | --- |
| `sh tools/check-version-labels.sh` | **PASS** (`RC=0`) | `version gate: all current labels 0.3.63` |
| Companion `npm.cmd --prefix companion run build` | **PASS** | `tsc -b && vite build` (`index-DO1Pv9op.js` 761.32 kB, `index-ORTVRnld.css` 58.85 kB) |
| Companion `npm.cmd --prefix companion run test:mcp` | **PASS** | 139 tools, HTTPS-only, 0.3.36 guards, loopback guard |
| `aarch64` cross-compile (`mod/`) | **PASS** | `libwingman_core.a`, `libwingmanqol.so`, `wingman-service`, `libwingman-helper.so` |
| Warp helpers `aarch64` rebuild (`--timemap`) | **PASS** | Both `warp-rubberband` (commit `4b373f45...`) and `warp-signalsmith` (commit `88061fd4...`, Linear `7bb1c8f3...`) compiled with Zig `aarch64-linux-gnu.2.31` |
| `tests/mod/test_main.cpp` `aarch64` compile check | **PASS** | `TEST_MAIN COMPILE OK` (not executed on Windows — no POSIX runtime / WSL / Docker) |
| `sh tests/mod/test_supervisor.sh` | `19` environmental failures (baseline `21`) | All failures are Windows MSYS2 / `LD_PRELOAD` / `FIND.exe` incompatibilities; all `0.3.63` version/splash/pin/autorun checks passed |

### Windows vs MPC Sample Verification Limits
- **Not run on PC:** `wingman-tests` ELF execution, `libwingman-helper.so` `LD_PRELOAD` capture/injection, `warp-rubberband`/`warp-signalsmith` ARM64 execution & audio ear test, live HTTPS `7443`, ALSA MIDI `Program Change` / `SPP` / `Continue` on stock firmware `1.4.0.8`, DRM/fb0 blit & overlay ack, and atomic `rename()` project save detection.

---

## 3. Legacy `cellMutes` Migration Notice (Item 4)

Starting in **0.3.63**, legacy bank-ambiguous `cellMutes` entries (track integers without bank/pad identity) are **no longer applied to sound muting or Song overlay cell dimming**. Only exact `trackIndex:bank:pad` entries (`partMutes`, `partSolos`, and step `cellPartMutes`) control playback muting and dimming.

---

## 4. Scope Status (Real vs Model vs Hardware-Unverified)

| Item(s) | Summary | Status |
| --- | --- | --- |
| **1–4** | Exact `bank:pad` Mute/Solo engine (`Solo` wins, multiple solos allowed, `Solo` on clears row `Mute`), Song-playback-only scope, stock-mute restore on Song Stop (Wingman list preserved), legacy `cellMutes` dropped, bank-aware `mute_tracks <bank> <pads>` in helper, `"MUTE TRACK"` status wording (no new SHIFT labels), solo/dim rendering in `song_overlay.cpp` | **Implemented (real service/helper code); hardware-unverified** |
| **5** | Intra-sequence playhead start via MIDI `Program Change` + `SongPosition` (`SND_SEQ_EVENT_SONGPOS`) + `Continue` (`SND_SEQ_EVENT_CONTINUE`) when offset > 0 | **Implemented; stock firmware SPP honouring hardware-unverified** |
| **6** | Device double `STOP` inside Arrange (Option A): 2nd press within `600 ms` emits `double_stop` immediately; Arrange stays open | **Implemented; hardware-unverified** |
| **7** | `Tracks` hidden from Companion `Sidebar`; hidden `tracks` fallbacks redirected to `song` (`PageId` union kept intact) | **Real (UI + state defaults)** |
| **8–11** | `SamplePanel` reads exact 128 bank/pad entries from `musicalTracks` (with `volumeForPad` now preserved in `normalizeState`), Bank A–H switching, bounded-concurrency (4) peak fetch/cache for all 16 bank pads, label under pad tile, viewport-fit 4×4 grid with yellow selected glow | **Real (UI + real peak API); hardware-unverified** |
| **12 & 19** | Default Warp engine `rubberband-r3` (Settings picks `rubberband-r3` or `signalsmith`), `start_sample_job` wired to `media::processWavFile` helpers with `.wmqol-bak` backup + confirmation prompt + atomic `rename()` replace, peaks/waveform refresh, plain errors. All 6 approved transient-to-BPM defaults included: threshold `0.35`, min spacing `60 ms`, default grid `1/16` (`1/4`, `1/8`, `1/16`, `1/32`, `1/8T`, `1/16T`), strict monotonic snap + persistent `warpMarkers`, per-segment clamp `[0.50, 2.00]` (global `[0.25, 4.00]`) with warning, toggleable marker ticks + snap guides, and `--timemap <file.txt>` on both helpers | **Real (compiled ARM64 helpers + service + UI); ear-test/CPU hardware-unverified** |
| **13** | BPM/Semitone knobs and Warp button disabled when no sample is loaded; high-contrast scoped `.pad-sample-panel` styles on beige panel | **Real (UI)** |
| **14** | `overlay_open` handler added to `helper_shim.cpp` with explicit ack/error; Mirror stays on real stock framebuffer until helper confirms overlay opened (`songOverlayConfirmed_`) | **Implemented; hardware-unverified** |
| **15** | Chonky2 `FileExplorer.tsx` restyled to approved File page mockup (beige panel, blue gradient buttons, orange active actions, red SD Card & Internal tabs, NO Servers tab) | **Real (UI)** |
| **16** | Double-click `.xpj` opens warning dialog (`Load Project` / `Cancel`) reporting honest Companion/sidecar-bind status (no direct internal stock load call proven) | **Real (dialog + sidecar bind); stock load still manual on unit** |
| **17** | File Save relabelled `Save Sidecar` (sidecar-only); dead `triggerStockSave` removed from `Pages.tsx` and `state.cpp`; non-existent save paths refused; `rename()`/`renameat()` hooks + 250 ms close-write coalescing in helper/service; damaged sidecar protected from overwrite unless edited or `forceOverwrite:true` | **Real; `rename`/`renameat` hook hardware-unverified** |
| **18** | `patchXpjMixableVolume` re-reads and verifies `.xpj` `mixable.volume` after write; returns `filePatched` and `unitReloaded: false`; Companion rolls back knob on failure and warns reload interrupts playback/discards unsaved edits | **Real (file patch + verify); stock reload still manual** |
| **21** | Plain `PLUS`/`MINUS` → `move_selected_step` (ends no-op, selection follows, playhead stays put, allowed while playing, brace stays on its bars); `SHIFT+encoder` → `track_nav`; `SHIFT+MINUS`/`PLUS` → service-side `song_undo`/`song_redo` snapshots; K3 `"ZOOM"` label removed (keeps `"BARS ACROSS"`); zero new SHIFT labels; `bpm` added to overlay state & status line | **Implemented; hardware-unverified** |
| **23** | SMB & AFP completely removed (code, routes, settings, UI, API, CMake, packaging, tests, binaries/libs/licences). Warp helpers + 3 licences retained. Items 20 & 22 NOT built | **Real (removed cleanly)** |
| **Mirror width** | `.shell` right column `392px` → `414px`, `.inspector-panel` `370px` → `392px` so exact `320×240` Mirror fits without clipping | **Real (CSS)** |
| **Drag handle** | `.song-chip-drag-ghost` renders full chip (name, bracketed sequence/bars line, height, width, colour) while dragging | **Real (UI)** |

---

## 5. Short MPC Sample Hardware Checklist (After Manual Install)

1. Confirm `mod-pins.conf` passes supervisor boot check (41 entries, two spaces, no asterisks, LF).
2. Confirm Companion header shows `0.3.63`, `Tracks` is absent from sidebar, right-hand Mirror is unclipped at `320×240`, and Song Arrange chip drag shows full chip.
3. Open Song Arrange on device (`SHIFT+PAD12`): check BPM shows in status line, K3 shows `BARS ACROSS` only (no `ZOOM`), plain `PLUS`/`MINUS` move selected step (playhead & brace stay put), `SHIFT+encoder` changes track, `SHIFT+MINUS`/`PLUS` undo/redo, and double `STOP` stops ringing samples while keeping Arrange open.
4. Confirm Companion Song Arrange opens device Arrange and Mirror stays on stock screen until helper confirms `overlay_open`.
5. Test Song Mute/Solo across Bank A/B: Solo wins over mute, multiple solos work, live pads remain audible when Song stops, and stock mutes restore on Stop.
6. Test `play_song` from mid-sequence bar to confirm whether firmware `1.4.0.8` honours MIDI `SPP` + `Continue` under clock sync.
7. **Item 19 Warp ear test & CPU check:** on a test WAV sample (back up first), run both `rubberband-r3` and `signalsmith` (and once with transient markers / grid snap enabled). Check audio quality, click-freeness at segment boundaries, CPU/time on ARM64, `.wmqol-bak` creation, and waveform refresh.
8. Test double-click `.xpj`, `Save Sidecar` honesty, stock Save rename/close-write tracking, and `set_part_volume` write verification + rollback.
