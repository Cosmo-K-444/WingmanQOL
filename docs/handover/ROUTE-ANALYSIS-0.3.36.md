# WingmanQOL 0.3.36 — Consolidated Route Analysis & Control Matrix

Date: 2026-12-18
Branch: `antigravity-20261218`
Target firmware pin: `1.4.0.8` (`/usr/bin/MPC Sample`)

## 1. Executive Evidence Summary

### Files and Functions Checked
- [mod/include/wingman/wingman.hpp](../../mod/include/wingman/wingman.hpp) — `PathGuard`, `InternalGuard`, `HookPoint`, `FeatureRegistry`, `StateModel`, `Service`
- [mod/include/wingman/helper.hpp](../../mod/include/wingman/helper.hpp) — `kPopupCaptureSiteOffset` (`0x1b8b5a4`), `kPopupWrapperOffset` (`0x1e05190`), measured offsets (`0x80`, `0xd8`, `0x110`, `0x130`), Ch1 button notes, Ch10 pad notes, CCs `16/17/18/19/20/57-64/100`
- [mod/src/helper_shim.cpp](../../mod/src/helper_shim.cpp) — `LD_PRELOAD` ALSA raw/seq hook, `writeHelperTrigger`, surface button/pad/CC/encoder capture and synthetic injection, `popup_read`, `ask_once`
- [mod/src/core.cpp](../../mod/src/core.cpp) — `PathGuard`, `InternalGuard`, `HookTable`, `SafetyNet`, `Settings`
- [mod/src/midi.cpp](../../mod/src/midi.cpp) — `AlsaMidiOut` (`Start`, `Stop`, `Clock`, `ControlChange` CC120/123, `ProgramChange`, `NoteOn`/`NoteOff`)
- [mod/src/server.cpp](../../mod/src/server.cpp) — `Service::route` HTTPS `:7443`, `/api/files*`, `/api/mirror/*`, `/api/command`, `/api/events`, `/api/debug/*`
- [mod/src/state.cpp](../../mod/src/state.cpp) — `StateModel::applyCommand`, `.wmqol` sidecar read/write, snapshot creation, pure DSP command bridge
- [mod/src/phase3.cpp](../../mod/src/phase3.cpp) — `StateModel::applyPhase3Command` (Track View F04, Quantize/Humanize/Spread F05, Sequence/Song F17, Per-seq Mutes F18, Metronome F19, Automation Erase F23, Page sync, Undo)
- [mod/src/dsp.cpp](../../mod/src/dsp.cpp) — `detectTransients`, `chopSlices`, `estimatePitch`, `detectKey`, `fftMagnitudeDb`, WAV/DSP processing
- [mod/src/feedback.cpp](../../mod/src/feedback.cpp) — `RouteGraph::findCycle`, `LevelGrowthDetector`, `HowlDetector`
- [mod/src/remote_screen.cpp](../../mod/src/remote_screen.cpp) — `RemoteScreenRelay` (Akai Remote Screen binary tile stream)
- [mod/config/hook-points.conf.example](../../mod/config/hook-points.conf.example) — Fail-closed unpinned hook table

### Verified Real Routes Available on Unit (`0.3.36`)
1. **HTTPS/WSS API & UI (`:7443`)**: `Service::route` (`mod/src/server.cpp`). HTTP `7411` completely removed.
2. **Remote Screen Tile Stream**: `RemoteScreenRelay` (`mod/src/remote_screen.cpp`), missing password banner with exact Settings steps (`SHIFT + PAD 8 -> Dev Enhancements (Beta) -> Remote Screen`).
3. **Filesystem (Card & `/data` Internal Allow-List)**: `PathGuard`, `InternalGuard`, `/api/files/*`, `/api/files/rename`, `/api/files/delete` (DFOS-style Trash to `WingmanQOL/Trash`), `/api/files/restore`, `/api/files/move`, `/api/files/copy`, `/api/files/mkdir`, `/api/files/trash`, `/api/files/snapshots`, `/api/files/snapshot-restore`, `/api/files/scan-expansions`, `/api/files/sample-info`. Loaded project folders/parents and system/root `autorun.sh` are guarded against delete/overwrite.
4. **ALSA Sequencer MIDI Out**: `AlsaMidiOut` (`mod/src/midi.cpp`) for transport Start/Stop/Clock, Program Change (`select_sequence`), CC 120/123 panic (`stop_all`), and Pad Note On/Off (`36–51`).
5. **Helper `LD_PRELOAD` Surface Injection & Physical Mirroring**: `helper_shim.cpp` for all 24 measured buttons (`b1`, `b2`, `b3`, `shift`, `pad_fx`, `knob_fx`, `sample`, `seq`, `mute`, `stop`, `play`, `encoder_push`, `pad_bank`, `minus`, `plus`, `chop`, `loop`, `sixteen_levels`, `sample_select`, `note_repeat`, `tap_tempo`, `erase`, `sample_record`, `seq_record`), held `shift`, `pad_bank`, CCs `16–20`, encoder `100`, Ch10 pads `1–16`, TX bank LEDs `57–64`, `popup_read` mode/popup addresses (`0x1b8b5a4` / `0x1e05190`).
6. **Pure C++ DSP + Project Sidecar (`.wmqol`) + Kit/Expansion/Keygroup/SXQ Parsers**: `dsp.cpp`, `state.cpp`, `core.cpp` (transient/chop, YIN pitch, Krumhansl key, Wingman DSP simple audio process, WAV decode/encode, `.xpm`/`.xpj`/`.xpn`/`.sxq` scan/parse, `.wmqol` sidecar persistence).
7. **Browser WebAudio**: Audition, Metronome preview, Microphone tuner, and `AudioContext.decodeAudioData` FLAC/MP3 browser decode/preview + WAV transcode upload (`companion/src/audio.ts`).

### Missing In-Process Routes & Exact Blockers
- **Root Blocker**: `/usr/bin/MPC Sample` (firmware `1.4.0.8`) executable and its C++ class layouts/symbol tables are not present in this repository, and no additional binary offsets beyond `kPopupCaptureSiteOffset = 0x1b8b5a4` and `kPopupWrapperOffset = 0x1e05190` (`0x80` mode, `0xd8` popup, `0x110` stuck-at-1 overlay, `0x130` registry) have been pinned from hardware capture.
- **Unpinned Hook Slots Added (Fail-Closed `pinned = false`)**:
  - `song.arrange-state` / `song.dfos-overlay` (Song Arrange chain & `SHIFT+PAD12` unit screen overlay)
  - `tracks.timeline-edit` (Direct note/grid/probability/fade/explode/type/MIDI clock write into stock engine)
  - `sequence.transform-write` (Direct Rec Quantize strength/humanize/spread/chance/bars/BPM/name/locators/automation write into stock engine)
  - `sample.engine-edit` (Direct sample load/trim/loop/slice assign into stock memory)
  - `chop.assign-extract` (Direct chop bank/slice Extract/Link/playback lights state into stock memory)
  - `sample-select.kit-assign` (Direct Kit/Keygroup/SXQ/FLAC/Match-Key load into stock track/pad engine)
  - `mixer.engine-control` (Direct Mixer volume/pan/mute/solo/inserts/sends/returns/output/meters/param map)
  - `padfx.engine-control` (Direct Pad FX / Knob FX / Flex Beat chain & Print Pad FX)
  - `sample-record.audio-engine` (Direct Input FX 1–3, To Seq, 4-loop looper, skip-back, Flatten, live input meters)
  - `seq-record.overdub-overlay` (Direct `SHIFT+B1` hold-SHIFT overlay, Overdub-into-new-track engine route, Tracks-full `B1/B2/B3` MPC overlay hook)
  - `feedback.audio-tap` / `feedback.route-stop` (Live helper audio tap / meter feed for Layers 2–3 and direct unit audio route stop hook)

### External DSP / Stem Dependency & Licence Audit (`18 Dec 2026` Decisions)
- **Warp / Stretch**: Spec selects Rubber Band (`R2` unit default, `R3` PC/HQ; GPLv2/commercial) + Signalsmith Stretch fallback (MIT) + Wingman DSP simple process. **Present in build**: Wingman C++ DSP simple time/pitch/normalize/reverse/trim/fade (`dsp.cpp`). Rubber Band and Signalsmith native libraries are **not** bundled in the repo/toolchain (`unavailable` on-unit external stretch engine; Wingman DSP fallback runs honestly when selected, external R2/R3/Signalsmith job routes report exact missing-library reason).
- **Stems (On-Unit Spleeter / HT-Demucs; Companion Spleeter / HT-Demucs / SCNet / Open-Unmix)**: Requires ONNX Runtime (MIT) / `onnxruntime-web` (MIT) and neural weight `.onnx` models (Spleeter MIT, HT-Demucs MIT, SCNet MIT, Open-Unmix MIT). **Present in build**: Engine selection, job progress/cancel, licence notices, and destination pad wiring are built across C++ and Companion; actual `.onnx` model weights and `onnxruntime-web` WASM/WebGPU binaries are **not** bundled in the workspace (reports exact `unavailable: ONNX Runtime / model weights not installed` failure reason without silent fallback).
- **FLAC / MP3 (`dr_flac` / `dr_mp3` / native load)**: `dr_flac.h` / `dr_mp3.h` (MIT-0/Unlicense) are **not** bundled in `mod/`; unit C++ parses FLAC/MP3 headers and probes native paths honestly (`native-loaded` / `preview-only` / `unavailable` on C++ header parse), while Companion decodes FLAC/MP3 via browser `AudioContext.decodeAudioData` for preview/waveform/chop/key/Match Key and transcodes WAV upload to ProjectData (`transcoded-loaded`) with `.wmqol` sidecar recording original source.

---

## 2. Per-Page Control Status Matrix

Status legend:
- **real**: Executes directly against real hardware/service/filesystem/ALSA MIDI/helper surface/Remote Screen/browser WebAudio.
- **sidecar**: Saved persistently to project `.wmqol` sidecar and reloaded with project; does not alter stock `/usr/bin/MPC Sample` playback without unit hook.
- **model-only**: Updates `StateModel` shared state (`mod/src/state.cpp` / `phase3.cpp`) + Companion UI; direct in-process unit hook unpinned (`hook-points.conf`).
- **placeholder**: UI/diagnostic readout only where measurement cannot yet happen without external data.
- **unavailable**: Blocked on missing runtime dependency, binary hook, or model weights; plain error shown.

### Page 0: Follow Unit (Header Toggle & Auto-Follow Logic)
- **Header `Follow unit` toggle / `mpcPage` sync**: `real` (reads helper `popup_read` `0x80` mode -> Companion page follows) + `model-only` (Companion -> unit only sends measured `SAMPLE`/`SEQ` surface keys; arbitrary page switch unpinned).

### Page 1: Song
| # | Control | Route Status | Source Route / Exact Blocker |
|---|---|---|---|
| S1 | Mode link / Song mode open | `real` (surface `seq`/`pad` nav) / `model-only` | No `song.arrange-state` in-process hook; Companion opens `song` page |
| S2 | Song step chain add/remove/reorder | `sidecar` + `model-only` | Stored in `.wmqol` & `StateModel`; `phase3.cpp` (`add_song_step`, `remove_song_step`, `move_song_step`) |
| S3 | Step repeats / hold / BPM override / stop-or-loop mode | `sidecar` + `model-only` | `phase3.cpp` (`update_song_step`); unit stock song table offset unpinned |
| S4 | Song play / stop | `real` (transport MIDI Start/Stop) + `model-only` (step chain advance) | `state.cpp` (`play_song` -> `AlsaMidiOut`); unit stock song player hook unpinned |
| S5 | DFOS Arrange grid / blocks / lanes / Quick Add | `sidecar` + `model-only` | Stored in `.wmqol` `dfosArrange`; `SHIFT+PAD12` unit screen overlay unpinned (`song.dfos-overlay`) |
| S6 | Export / Flatten / Convert Song to Sequence | `model-only` + `sidecar` | Generates merged model sequence & sidecar; stock `.xpj`/audio flatten needs unit audio mixdown hook |
| S7 | Clear Song (`Clear All` confirm) | `sidecar` + `model-only` | `phase3.cpp` (`clear_song`), confirms before wipe |
| S8 | Song Undo/Redo | `model-only` | `store.ts` local history + `undo_phase3` snapshot |

### Page 2: Tracks
| # | Control | Route Status | Source Route / Exact Blocker |
|---|---|---|---|
| T1 | Timeline canvas + zoomed Track View | `real` (UI) + `sidecar`/`model-only` | `Timeline.tsx` + `StateModel::tracks_` |
| T2 | Track list add/remove/duplicate/move/rename | `sidecar` + `model-only` | `state.cpp` (`add_track`, `remove_track`, `duplicate_track`, `rename_track`, `move_track`); `tracks.timeline-edit` unpinned |
| T3 | Track colour & track type (`drum`, `keygroup`, `plugin`, `midi`, `cv`, `audio`) | `sidecar` + `model-only` | Stored in `.wmqol` sidecar; stock track type header unpinned |
| T4 | Copy / Paste notes & bars between tracks/regions | `sidecar` + `model-only` | Wingman `copy_track_region` / `paste_track_region` in `.wmqol` & `StateModel` |
| T5 | Part-bar selection & selection loop (`startTick`..`endTick`) | `sidecar` + `model-only` | `phase3.cpp` (`set_track_selection`, `set_selection_loop`) |
| T6 | Selection fades (`fadeInTicks`, `fadeOutTicks`, target, preview/apply) | `sidecar` + `model-only` | `phase3.cpp` (`apply_selection_fades`); unpinned engine note envelope |
| T7 | Note probability (`0%` = silent) | `sidecar` + `model-only` | `phase3.cpp` (`set_note_probability`) |
| T8 | Explode track to per-pad tracks (confirm) | `sidecar` + `model-only` | Wingman `explode_track` splits notes by pad in `StateModel` & `.wmqol`; requires confirm |
| T9 | Grid edit (add/remove/move/velocity notes, clear lane confirm) | `sidecar` + `model-only` | `state.cpp` (`add_note`, `remove_note`, `set_note_velocity`, `move_note`, `clear_steps`) |
| T10 | Recorded/per-seq mutes & Track Mute | `real` (surface `mute` button) + `sidecar`/`model-only` | `helper_shim.cpp` (`mute` ch1 note 43) + `phase3.cpp` (`set_mutes`, `clear_mutes`) |
| T11 | Audio regions / MIDI clock out per track | `sidecar` + `model-only` | Stored in `.wmqol` sidecar; stock MIDI clock port routing hook unpinned |
| T12 | Automation lane view, add point, Clear Lane (confirm) | `sidecar` + `model-only` | `phase3.cpp` (`add_automation_point`, `clear_automation`) |

### Page 3: Sequence
| # | Control | Route Status | Source Route / Exact Blocker |
|---|---|---|---|
| Q1 | Sequence select (1–128) | `real` (MIDI Program Change) + `model-only` | `state.cpp` (`select_sequence` -> `AlsaMidiOut::sendProgramChange`) |
| Q2 | Sequence banks (A–H), create, duplicate, rename, delete | `sidecar` + `model-only` | `phase3.cpp` (`create_sequence`, `rename_sequence`, `duplicate_sequence`, `delete_sequence`) |
| Q3 | Bars & BPM (`set_bpm`, `set_sequence_bars`, SEQ/GBL tempo mode) | `real` (ALSA clock BPM) + `sidecar`/`model-only` | `state.cpp` (`set_bpm` updates internal MIDI clock thread) + `phase3.cpp`; stock project BPM write unpinned |
| Q4 | Rec Quantize / Time Correct / Q / Swing | `real` (surface `SEQ`/`SHIFT` button access) + `sidecar`/`model-only` | `phase3.cpp` (`set_rec_quantize`, `quantize_notes`) |
| Q5 | Quantize strength / window, Humanize timing/velocity/length, Spread, Chance (`0` silent) | `sidecar` + `model-only` | `phase3.cpp` (`quantize_notes`, `humanize_notes`, `spread_notes`, `set_note_probability`) |
| Q6 | Step Edit toggle/grid, Locators, Quick Add to Song link | `sidecar` + `model-only` | `.wmqol` + `StateModel`; `sequence.transform-write` unpinned |
| Q7 | Capture & Recall snapshot/settings, Silent track marks, Solo moves | `sidecar` + `model-only` | Wingman `capture_sequence_state` / `recall_sequence_state` / `set_silent_tracks` in `.wmqol` |
| Q8 | Automation erase bar / preview & confirm | `sidecar` + `model-only` | `phase3.cpp` (`preview_automation_erase`, `erase_automation`) |

### Page 4: Sample
| # | Control | Route Status | Source Route / Exact Blocker |
|---|---|---|---|
| SA1 | Waveform viewer & zoom/audition | `real` | Card/Internal download + browser WebAudio decode (`audio.ts`) + WAV peak scan |
| SA2 | Trim start/end, Loop, Reverse, Normalize, Gain, Tune, Sample Tail | `real` (DSP preview & WAV file process) + `model-only` (in-memory unit pad) | `state.cpp` (`set_sample_*`) + Wingman `process_sample_audio` (confirm on destructive WAV write) |
| SA3 | 128-slice view & bank mapping A–H, Tap/Threshold/Regions chop | `real` (C++ `chopSlices` DSP) + `sidecar` | `dsp.cpp` + `.wmqol` `slices128`; unit memory pad slice table unpinned |
| SA4 | Transient detect & Quantize | `real` (C++ `detectTransients`) + `model-only` | `dsp.cpp` |
| SA5 | Link / Extract / Auto-assign slices | `sidecar` + `model-only` | `state.cpp` (`chop_assign`, `extract_slices` confirm); `chop.assign-extract` unpinned |
| SA6 | Warp BPM, Pitch/Tempo adjust (`R2`/`R3` Rubber Band, Signalsmith, Wingman DSP) | `real` (`Wingman DSP` pitch/rate process) / `unavailable` (`Rubber Band R2/R3`, `Signalsmith` not bundled) | Honest engine selector + job queue with progress/cancel & plain missing-lib notice |
| SA7 | Stems separation (`Spleeter`, `HT-Demucs` on-unit; +`SCNet`, `Open-Unmix` Companion) | `unavailable` (ONNX Runtime / model weights not installed in package) | Job queue UI/API + memory guard + licence notes + destination pad config built; fails closed cleanly without silent fallback |
| SA8 | Plugin instrument handling flag / Sample jobs queue | `sidecar` + `model-only` | Job queue state + cancel (`cancel_sample_job`) |

### Page 5: Chop
| # | Control | Route Status | Source Route / Exact Blocker |
|---|---|---|---|
| C1 | Source pad select, waveform zoom, chop mode (`threshold`, `regions`, `manual`, `tap`) | `real` (audio waveform & transient chop) + `sidecar` | `dsp.cpp` (`chopSlices`), threshold error triggers Retry with previous real slices preserved (no fake model slices) |
| C2 | 128 slices across banks A–H, slice trim/nudge, Link, Remap | `sidecar` + `model-only` | `state.cpp` (`nudge_slice`) + expanded 128-slice table in `.wmqol`; `chop.assign-extract` unpinned |
| C3 | Extract / Auto-assign / Assign All / Process / Send (confirm overwrite) | `sidecar` + `model-only` | Confirms overwrite before writing slice/pad assignments in model & `.wmqol` |
| C4 | Playback lights (`real` state source only) | `real` (TX MIDI LED/surface) / `model-only` | Reads `state.padBank` + last triggered real pad; never fakes playback LEDs when idle |
| C5 | Process / Stem before chop / Warp / Arrange chopped parts | `sidecar` + `model-only` / `unavailable` (external stem weights) | Uses Sample job pipeline |

### Page 6: Sample Select
| # | Control | Route Status | Source Route / Exact Blocker |
|---|---|---|---|
| SS1 | Target pad, surface `SAMPLE SELECT` mirror (no SHIFT), Browse/Search/Sort/Filter | `real` | Card & `/data` Internal list + `helper_shim` `sample_select`; hides `autorun/` and system folders by default |
| SS2 | Preview audio & Preview volume & Remember Folder & Home Folder & Recent & Pool & Tags | `real` (audition, folders) + `sidecar` (Pool, Tags, Recent, Home Folder) | `audio.ts` + `.wmqol` sidecar |
| SS3 | FLAC / MP3 load (`native-loaded`, `transcoded-loaded`, `preview-only`, `failed`, `unavailable`) | `real` (browser `decodeAudioData` WAV transcode & preview; C++ header probe; `dr_flac`/`dr_mp3` not vendored) | Writes decoded WAV to ProjectData on transcode; `.wmqol` logs original source path & decode status |
| SS4 | Expansions scan (`EXPANSIONS`, `Kit Home`, current folder, internal read-only Kits) + `Expansion.xml` metadata & duplicates | `real` | `/api/files/scan-expansions` scans `.xpj`, `.xpm`, `.xtd`, `.xpn`, `.mpcsample`, keygroup, `.sxq`; parses `Expansion.xml` title/cover/maker/desc |
| SS5 | `.xpn` unpack / list / load | `real` (list/unpack inside PathGuard) + `model-only` (in-process stock load) | Path-guarded ZIP list/unpack; no silent overwrite |
| SS6 | Kit load (confirm) + all layers preserved (`velocity`, `cycle`, `random`, `stack`, tune/pan/vol) + missing-file partial load report | `real` (file parse & missing-file check) + `sidecar` + `model-only` (stock engine load) | Missing pads cleared empty & listed; layer data kept in `.wmqol` sidecar |
| SS7 | Keygroup-to-pads mapping (confirm zones/roots/targets/pitch/missing) | `real` (`.xpm` zone parse) + `sidecar` + `model-only` | Preserves original zones in `.wmqol`; maps to target pads & pitch deltas |
| SS8 | Demo `.sxq` preview & load (confirm target seq/BPM/bars/pads/missing) | `real` (`.sxq` parse) + `model-only` | Snapshot before overwrite; no auto-overwrite |
| SS9 | Match Key (detect/show key, target note picker, autowarp semitone delta before load/apply) + Load Pad / Load Bank (confirm) | `real` (C++ `detectKey` / browser chroma) + `model-only` (pad engine load) | Computes exact semitone shift from detected key to target note before apply |

### Page 7: Mixer
| # | Control | Route Status | Source Route / Exact Blocker |
|---|---|---|---|
| M1 | Track/Pad strips, volume, pan, mute, solo, rename, colour, Multi Select, Mute groups | `sidecar` + `model-only` | `state.cpp` (`set_track_volume`, `set_track_pan`, `set_mute`, `set_solo`, `set_track_color`, `rename_track`) + `.wmqol`; `mixer.engine-control` unpinned |
| M2 | Meters readout | `placeholder` | No live helper audio tap (`mixer.engine-control` unpinned); shows idle/zero with honest unavailable source note |
| M3 | Inserts (4 slots for pads/tracks/submix/master), Sends, Returns, Output route, Kill EQ | `sidecar` + `model-only` | Stored in `.wmqol` & `StateModel`; stock insert/DSP param IDs unpinned |
| M4 | Automation point edit, lane shapes/mode, recorded moves, silent track writing, mute/solo writing, Clear Lane (confirm) | `sidecar` + `model-only` | `phase3.cpp` + `.wmqol` |
| M5 | F43 macros / XY / snapshots / mastering | **REJECTED** | Explicitly excluded per `PAGE-CONTROL-TABLES.txt` |

### Page 8: Pad FX
| # | Control | Route Status | Source Route / Exact Blocker |
|---|---|---|---|
| PF1 | Stock `PAD FX` / `KNOB FX` screen button access & Opens Mixer | `real` (surface `pad_fx` 1, `knob_fx` 0) | `helper_shim.cpp` |
| PF2 | Select Pad FX, Amount, Latch, Stack up to 4, Flex Beat, Color Comp, Master slot hide/remove, hide toggles | `sidecar` + `model-only` | `.wmqol` & `StateModel`; `padfx.engine-control` unpinned |
| PF3 | Knob FX select, parameters, Hold, Bypass, Hide, Fixed fader amount, Plugin inserts, Extra inserts, Sends/Returns, Recorded FX automation | `sidecar` + `model-only` | `state.cpp` (`set_knob_fx`) + `.wmqol`; unpinned plugin FX chain |
| PF4 | Print Pad FX / Print Knob FX / Remove FX (confirm) | `sidecar` + `model-only` | Confirmation required; destructive print to pad needs unpinned audio render hook |
| PF5 | F43 controls | **REJECTED** | Explicitly excluded |

### Page 9: Sample Record
| # | Control | Route Status | Source Route / Exact Blocker |
|---|---|---|---|
| SR1 | Label `Sample Record`, `SAMPLE RECORD` arm button & `PLAY` start (no `B3` Record start) | `real` (surface `sample_record`, `play`) | `helper_shim.cpp` Ch1 notes `sample_record`, `play` |
| SR2 | Input source, Rear+USB input, Threshold, Seq-length record, Stop, Target pad, Monitor, Input/Record volume | `sidecar` + `model-only` | `.wmqol` + `StateModel`; `sample-record.audio-engine` unpinned |
| SR3 | Input meter readout | `placeholder` | No live unit audio input tap (`sample-record.audio-engine` unpinned) |
| SR4 | Input FX 1–3, To Seq, 4-loop Looper, Merged passes, Skip-back 40s, Audio tracks 10m, Looper metronome/count-in, Flatten, Discard, Keep | `sidecar` + `model-only` | Intent/metadata stored in `.wmqol` & `StateModel`; direct stock recorder buffers unpinned |

### Page 10: Seq Record
| # | Control | Route Status | Source Route / Exact Blocker |
|---|---|---|---|
| QR1 | Label `Seq Record`, stock flow (`SEQ RECORD` arms, `PLAY` starts, `SEQ RECORD` again stops rec/keeps play, `STOP` stops) | `real` (surface `seq_record`, `play`, `stop`) + `model-only` | `helper_shim.cpp` + `StateModel` |
| QR2 | Overdub into new track toggle (default off; physical `SHIFT+B1` toggles; holding `SHIFT` shows toggle; empty pass = no track; copied name + number) | `sidecar` + `model-only` | Companion & `StateModel` implement toggle, empty-pass rule, naming, and state; stock engine intercept (`seq-record.overdub-overlay`) unpinned |
| QR3 | Tracks full prompt (`B1 Keep current`, `B2 Stop`, `B3 New sequence`; no overwrite choice; Companion popup + overlay model) | `sidecar` + `model-only` | Triggerable/testable in Companion + `StateModel`; stock hardware screen overlay unpinned |
| QR4 | Auto snapshot before stock Save + Undo follow stock + sidecar save + Track Mute stays open + Recorded mutes/automation/solo + Recall notes + Rec Quantize + Note Repeat + Click/Count-in | `real` (snapshot, `save_project`, `note_repeat`/`erase`/`mute` buttons) + `sidecar` + `model-only` | `state.cpp` (`writeSaveSnapshot`) + `.wmqol` |

### Page 11: File
| # | Control | Route Status | Source Route / Exact Blocker |
|---|---|---|---|
| F1 | List Card & Internal `/data` allow-list, Download, Upload (auto-snapshot on overwrite) | `real` | `server.cpp`, `PathGuard`, `InternalGuard`, `SafetyNet` |
| F2 | Rename, Copy, Move (confirm), New Folder, DFOS-style Trash (`delete` confirm with count/size/Trash path), Trash List & Restore (confirm) | `real` | Implemented in `server.cpp` + `core.cpp` for allowed folders; loaded project & system/root `autorun.sh` delete refused; updates `.wmqol` refs |
| F3 | Snapshots list & Snapshot Restore (confirm), Save Project (stock + sidecar + auto snapshot, no separate Wingman button) | `real` (snapshots + sidecar) / `model-only` (stock project save hook) | `server.cpp` + `SafetyNet` |
| F4 | Hide `autorun`/system by default, Pool, Sample/Stem Jobs listing, Kit/Sidecar listing, Interchange status | `real` (listing & jobs) + `sidecar` | `PathGuard` / `StateModel` |

### Page 12: Routing & Feedback
| # | Control | Route Status | Source Route / Exact Blocker |
|---|---|---|---|
| R1 | Routing direction (one-way/both-ways + loopback confirm), preset, buffer size, MIDI Learn/64/macro, Audio track I/O, helper status | `sidecar` + `model-only` | `state.cpp` (`set_routing`); direct unit ALSA/audio matrix write unpinned |
| R2 | Feedback Layer 1 (Route Graph Cycle check) | `real` | `feedback.cpp` (`RouteGraph::findCycle`), fires on `set_routing` |
| R3 | Feedback Layers 2 & 3 (Level growth & Narrowband howl) & Direct Route Stop | `unavailable` (Layers 2/3) + `model-only` (Route Stop) | `FEEDBACK-LOOP-DETECTION-SPEC.txt`: awaiting live `feedback.audio-tap` / meter feed and `feedback.route-stop` unit hook |
| R4 | Exact feedback warning banner (`Feedback loop detected. Route stopped.`) & thresholds/graph/event Black Box telemetry | `real` | `state.cpp`, `feedback.cpp`, `RoutingMirror.tsx` |
| R5 | Remote Screen Share Audio (`future`) | `unavailable` | Spec explicitly states logged future only |

### Page 13: Mirror
| # | Control | Route Status | Source Route / Exact Blocker |
|---|---|---|---|
| MR1 | Live Remote Screen stream, auto-connect while page visible, tile render, disconnect pause | `real` | `mod/src/remote_screen.cpp` + `RoutingMirror.tsx` |
| MR2 | Missing password prompt & exact steps (`SHIFT + PAD 8 -> Dev Enhancements (Beta) -> Remote Screen`), no Companion password field | `real` | `RoutingMirror.tsx` + `REMOTE-SCREEN-SETTINGS-PATH-SPEC.txt` |
| MR3 | Direct surface taps (24 buttons, 16 pads, K1–K3, fader, main_volume, encoder, SHIFT hold, PAD BANK + last-known letter A–H without flicker) | `real` | `helper_shim.cpp` + `state.cpp` |
| MR4 | SampQOL/DFOS mirror enhancements & F31 screen-text blind mode | **REJECTED** | Explicitly forbidden on Mirror |

### Page 14: Phase 3
| # | Control | Route Status | Source Route / Exact Blocker |
|---|---|---|---|
| P3 | Status-only overview of Phase 3 items 1–8 (`real` / `model` / `placeholder`), zero duplicate edit controls | `real` (status query) | `phase3.cpp` (`phase3_status`), `Phase3Panels.tsx` |

### Page 15: Settings & Debug Black Box
| # | Control | Route Status | Source Route / Exact Blocker |
|---|---|---|---|
| ST1 | Tuner (ref freq Hz, track/model key estimate, mic pitch, reference tone) | `real` (browser mic + ref tone + C++ DSP analyze) | `audio.ts` + `dsp.cpp` (`estimatePitch`, `detectKey`) |
| ST2 | Metronome (global, on/off, volume, count-in bars, Sequence/Song/Record/Sample Record toggles, real browser click preview) | `real` (browser preview) + `model-only` (unit click audio) | `audio.ts` (`previewMetronomeSchedule`) + `state.cpp` |
| ST3 | Service Enabled (default on), HTTPS Enabled (default on, 7411 removed), Password status only (never shown), Erase All/Restore defaults (confirm) | `real` | `settings.conf` / `server.cpp` / `Settings` |
| ST4 | MCP status, PC MCP installer zip download, endpoint telemetry | `real` | `/api/mcp/status`, `/api/mcp-pc/wingman-mcp-pc.zip` |
| ST5 | Debug Black Box (crash log, last 500 actions ring buffer with source ID & test colour, React ErrorBoundary Reload, service/helper health, device snapshot, audio dropout counter, slow action timer, build fingerprint, one-click bug bundle download, safe recovery reload/service restart, previous crash banner, crash dump policy max 5 minidumps without secrets/audio) | `real` (telemetry, ring buffer, bundle, crash marker/dumps status) | `store.ts` + `server.cpp` (`/api/debug/blackbox`, `/api/debug/crash-dumps`, `/api/debug/restart`) |

---

## 3. Intentional & Technical SampQOL Deviations
1. **External Daemon + Sidecar Model Architecture vs Stock Binary Patching**: WingmanQOL runs `wingman-service` (`:7443`) + `libwingman-helper.so` (`LD_PRELOAD`) + `.wmqol` sidecars instead of patching proprietary `/usr/bin/MPC Sample` Qt/JUCE widgets or unpinned engine structs. Every unpinned unit hook fails closed (`pinned = false`).
2. **No On-Device Custom Framebuffer Overlay (`SHIFT+PAD12` / Tracks-Full / `SHIFT+B1` Overlay)**: Stock splash uses the unit boot splash socket; live UI overlays for DFOS Arrange, Tracks Full (`B1/B2/B3`), and Overdub-New-Track live in the Companion web app and `StateModel` rather than drawing directly over `/usr/bin/MPC Sample`'s framebuffer.
3. **HTTPS-Only Transport (`7443`), No HTTP `7411`**: Required by `HTTP-7411-REMOVAL-SPEC.txt`.
4. **No Password Input in Companion**: Remote Screen password is never entered or stored in Companion (`REMOTE-SCREEN-SETTINGS-PATH-SPEC.txt`).
5. **DFOS-Style Non-Destructive Trash**: Card/Internal file deletion moves items to `WingmanQOL/Trash` (restorable) instead of `unlink()`, refusing active loaded project directories and system/`autorun.sh` paths.
