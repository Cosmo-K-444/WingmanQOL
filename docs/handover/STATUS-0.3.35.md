# WingmanQOL status 0.3.35

Date: 18 Dec 2026
Branch: opencode-phase3-review-20261217
0.3.35 commit: 4fe98a878852e55d3c856a10c6cfeeeee0ff65d2
Base: f3aeb8661df531c9d1a5f42f8b38183a2bd9c86b
Tree clean at build finish. Not installed. Not merged. Main remains 6c17985.

## Build result

- OpenCode fix build finished 18 Dec 2026 02:27 SGT, elapsed 40m38s, exit code 0.
- 33 files changed, 1655 insertions, 215 deletions.
- Feedback detector built: graph cycle, level growth, FFT howl, stop rule, state/UI wiring, unit tests written.
- Feedback layers 2/3 runtime unavailable: no audio level/sample source yet.
- Feedback route stop model-only: no unit routing hook yet.
- HTTP 7411 removal done: service HTTPS only, Companion/MCP/docs HTTPS-only, no active 7411 bind/use.
- Remote Screen exact message/steps done, no Companion password entry.
- Internal /data allow-list done, no card-Internal fallback.
- Page tables audited; Routing, File, Mirror fixed.
- Decision-needed controls remain per page, labels kept, no gates added.
- Version labels gate passed all current labels 0.3.35.
- Companion build passed 45 modules.
- MCP HTTPS passed 97 tools, HTTP unit URL refused.
- C++ compile passed Zig aarch64 13/13 translation units, CMake cross-build linked binaries.
- Package build passed.

## Not run / limits

- C++ unit tests not run: no POSIX runtime, no WSL/Docker, Zig Windows target lacks headers.
- Helper-capture test not run: needs LD_PRELOAD host execution, helper aarch64 ELF.
- Live 7411-refused/7443-serving tests not run same runtime reason.
- Supervisor test 21 failures reported pre-existing environmental identical at base f3aeb86, not regression.
- Full per-control colour audit not rerun.

## Route analysis after 0.3.35

- Most Companion controls staged/model-only for unit edits.
- Synthetic surface route exists for stock screens/buttons.
- Synthetic route cannot do bulk timeline/grid/transform/mixer/FX/sample assignment edits.
- In-process hook can do direct edits but exact hook evidence must be pinned, builder must not guess.
- Sidecar required where stock cannot store Wingman data.
- Sidecar alone does not change stock playback.
- Song stock list route exists; DFOS Arrange needs sidecar plus overlay/input hook.
- Tracks/Sequence need note/track event hook.
- Sample/Chop/Sample Select need pad/sample assignment hook.
- Mixer/Pad FX need direct parameter/FX hook and meter/readback routes.
- Sample Record stock arm/play exists; meter/Input FX/looper/skip-back/Flatten hook missing.
- Seq Record stock transport exists; overdub-new-track hook missing.
- File list/download/upload exists; rename/delete/move/copy/new folder/snapshot restore endpoints missing.
- Feedback helper audio tap, meter/sample feed, route-stop hook missing.

## Stock FLAC/MP3 save evidence

- Stock Save Project writes decoded WAV into ProjectData through WaveFileWriter, forces .wav extension, does not copy/reference original FLAC/MP3.
- Sample Save defaults .wav.
- Sidecar must record original FLAC/MP3 source path.
