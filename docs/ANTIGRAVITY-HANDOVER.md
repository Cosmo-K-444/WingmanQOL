# WingmanQOL Antigravity handover

Date: 18 Dec 2026
Repo: https://github.com/Cosmo-K-444/WingmanQOL
Review branch: opencode-phase3-review-20261217
Main: 6c179858c33672bfa70895d657f2caf26d786175, version 0.3.32
Review branch before handover pack: af4e81e17c90c5f00c62f0b32318e826c4b7c3f7
OpenCode 0.3.35 commit: 4fe98a878852e55d3c856a10c6cfeeeee0ff65d2
OpenCode 0.3.34 commit: f3aeb8661df531c9d1a5f42f8b38183a2bd9c86b

## Separation rule

- Antigravity must use separate clone/folder/branch.
- Do not work in E:\OpenCode\wingmanqol-review.
- Do not overlap or copy OpenCode side into Gemini/Antigravity side without Kramer decision.
- Suggested Antigravity folder from other chat: E:\Antigravity\WingmanQOL-gemini.
- Antigravity works in local Git checkout folder, not GitHub URL only.

## Kramer standing rules

- No merge into main until Kramer says exact words: merge into main.
- Song UI walk decisions items 1 to 7 recorded in unknown list, 18 Dec 2026.
- Item 8 onward still open. Left click Arrange cell in item 2 still open.
- No install without separate exact go-ahead.
- Building is not installing.
- Only literal go ahead authorises build/change/install of named scope.
- Question is answer/log only.
- No optional scope decision by Muse, Gemini, Antigravity, OpenCode, subagents.
- No implementation order decision by builder tools.
- Everything Kramer lists is included unless Kramer explicitly says optional/excluded/removed.
- Unclear scope/order/amount: decision needed from Kramer, with recommendation and reasons, buttons.
- No proving gates. No adding gates without Kramer knowledge and approval.
- Stance: help move project forward, not block or hold it back.
- No silent failure on instructed settings.
- Zero brief mode. Plain layman full explanation: important points complete, who does what, why, expected result, failure meaning, next action with buttons.
- Lists in chat numbered, plain lines, letters/Roman only when needed.
- Documents: bullets, numbered points, short paragraphs, never big single blocks.
- Buttons for next action, decision, go-ahead choices.
- Estimates in tokens, not days.
- No guesses. Ask Kramer if not sure.
- Large Gemini/Antigravity output by file/branch only, not chat paste.
- Never buy anything for Kramer.
- DFOS public reference only, no decompile, no copied code.
- SampQOL method/manual reference only, no copied code.
- Public repo history cleaned of SampQOL/REA/decompiling mentions; do not reintroduce them in public docs/code. Decision/handover docs in this branch are working docs; check wording before any main merge.

## Read first

1. docs/handover/SONG-UI-ANTIGRAVITY-WORK.md
2. docs/handover/SONG-UI-VERIFICATION.md
3. docs/handover/SONG-UI-UNKNOWN-BLOCKS.md
4. docs/handover/song-ui-mockup/Song Panel Mockup.html
5. docs/DECISIONS-20261218.md
6. docs/handover/PAGE-CONTROL-TABLES.txt
7. docs/handover/FEEDBACK-LOOP-DETECTION-SPEC.txt
8. docs/handover/HTTP-7411-REMOVAL-SPEC.txt
9. docs/handover/REMOTE-SCREEN-SETTINGS-PATH-SPEC.txt
10. docs/handover/INTERNAL-MEMORY-PATH-SPEC.txt
11. docs/handover/STATUS-0.3.35.md
12. docs/handover/LESSONS-SUMMARY.md
13. docs/NEXT-BUILD.md
14. docs/INSTALL.md

## Current status plain

- 0.3.35 built, not installed, not merged.
- Feedback detector built; layers 2/3 runtime unavailable until helper audio tap/meter feed live; route stop model-only until unit routing hook real.
- HTTP 7411 removal done in 0.3.35 report: HTTPS only, no active 7411 bind/use.
- Remote Screen exact message/steps done, no Companion password entry.
- Internal /data allow-list done, no card-Internal fallback.
- Page tables audited in 0.3.35; Routing, File, Mirror fixed; decision-needed controls remain per page.
- Companion build passed, MCP HTTPS passed 97 tools, C++ compile passed Zig aarch64, package build passed.
- C++ unit tests, helper-capture test, live 7411/7443 tests not run on PC due no POSIX runtime/WSL/Docker.
- Supervisor test 21 failures reported pre-existing environmental identical at base.
- Route analysis: most Companion controls staged/model-only for unit edits; synthetic surface route exists for stock screens/buttons; bulk timeline/grid/transform/mixer/FX/sample assignment needs direct in-process hook; sidecar required where stock cannot store Wingman data; sidecar alone does not change stock playback.

## Next builder prompt requirements

- Include exact page tables, not summaries only.
- Include exact route per control: stock button, direct hook, sidecar, model-only, placeholder, unavailable.
- Include sidecar fields, confirm rules, failure messages.
- Include real/model/sidecar/placeholder/unavailable reporting per control.
- No generic decision-needed without exact evidence: files/functions checked, missing data path, exact blocker.
- Pre-builder analysis first: flag missing routes/blockers to Kramer before build starts.
- Builder must not be first to discover decision-needed unit-command gaps during build.
- One consolidated build, no piecemeal builds.
- Test steps filtered against existing tests/manual/stock/prior proof; include only new functionality or truly needed new test.
- Report every 10 minutes during builds, include errors and elapsed time, pause on missing tools/error.
- OpenCode/Antigravity learning checked after each step; append lessons; learning is not a gate.

## Decisions summary

See docs/DECISIONS-20261218.md for full decisions.
Key decisions: Rubber Band warp main plus Signalsmith fallback; on-unit stems Spleeter/HT-Demucs both included; Companion stems Spleeter/HT-Demucs/SCNet/Open-Unmix; kit all layers; kit missing partial load; .xpn unpack/list/load; keygroup-to-pads; .sxq preview/load; expansion scan EXPANSIONS+Kit Home+current folder; FLAC/MP3 native first/decode preview/fallback WAV; File DFOS-style Trash never permanent.


## Packaging root cause 0.3.36, 18 Dec 2026

- Antigravity Windows packaging produced CRLF line endings in Linux boot scripts.
- Installed autorun.sh and supervisor scripts had CRLF.
- Kramer answered Yes, no Wingman logo appeared, supervisor did not start, HTTPS API did not answer, logs had no new boot entry.
- Root cause: MPC Sample Linux shell expects LF only; CRLF can make shell treat carriage return as part of command/path/name.
- Second fault: card zip entries used Windows backslash paths, unit unzip created flat files with backslashes in names.
- Permanent rule for next run: force LF for all .sh and .conf files in repo, staging, package; zip entries must use forward slash paths only; verify package by listing zip entries and checking staged autorun.sh/scripts for CR bytes before reporting build ready.
- Required checks: no CR byte in autorun.sh, WingmanQOL/scripts/*.sh, settings.conf, mod-pins.conf, supervisor.conf, hook-points.conf, firmware-pins.conf; zip listing must show WingmanQOL/companion/index.html with forward slashes, never WingmanQOL\companion\index.html.
- .gitattributes now forces *.sh and *.conf to LF.
- Generate mod-pins.conf only after LF normalization; CRLF script hashes caused pin check failed, plain stock, no logo on 0.3.36.
- mod-pins.conf format must be sha256 plus two spaces plus relative path, no asterisk; asterisk path made supervisor pin check fail plain stock no logo.


## Antigravity packaging note, 18 Dec 2026

- Do not copy CRLF into staging/package.
- Normalize every text file copied into card staging to LF before packaging, especially autorun.sh, scripts/*.sh, *.conf, companion/index.html, READ-FIRST.md, README.md.
- Generate mod-pins.conf only after LF normalization.
- mod-pins.conf format: sha256, two spaces, relative path. No asterisk.
- Zip entries must use forward slash paths only.
- Before reporting build ready, scan staging and zip text files for CR bytes and scan zip entries for backslash. Report scan result in build report.
- 0.3.36 boot failed no logo from CRLF scripts/configs and pin mismatch; after LF/pin fixes rebooted with logo, API modVersion 0.3.36 connected true firmware 1.4.0.8.


## Song UI work pack, 18 Dec 2026

- Song UI work for Antigravity is in `docs/handover/SONG-UI-ANTIGRAVITY-WORK.md`.
- Step-by-step verification is in `docs/handover/SONG-UI-VERIFICATION.md`.
- Unknown, block, and Kramer decision list is in `docs/handover/SONG-UI-UNKNOWN-BLOCKS.md`.
- Mockup HTML and PNG are in `docs/handover/song-ui-mockup/`.
- Muse must not make any Wingman build going forward.
- Antigravity builds only when Kramer separately instructs Antigravity.
- Antigravity must not decide scope, order, optional items, or unknown routes.
- Standing instruction: do not add text or comments on your own.
- Song mockup hint texts are mouseover tooltips on Song, Selected step, and Arrange titles.
- No Hold or Hold off in Song UI. Drag handle alone, not a button.
- Local clone history is old diverged history after GitHub identity rewrite.
- Refresh or re-clone before Antigravity starts.
- No commit without Kramer go ahead for that commit.
- No merge into main until Kramer says exact words: merge into main.
