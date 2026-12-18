# WingmanQOL Antigravity handover

Date: 18 Dec 2026
Repo: https://github.com/Cosmo-K-444/WingmanQOL
Review branch: antigravity-20261218
Review branch head before this handover update: 7e4da1f210e79823a0bda510b8a092b522755feb
Main: c4965925a66fd71f8864ad114bb5480c550fa7a8
Installed and verified on MPC Sample: 0.3.36, firmware 1.4.0.8
Song UI documents are on review branch antigravity-20261218. This handover update commit is based on 7e4da1f; Antigravity must fetch latest GitHub review branch and verify the actual head before starting.
Walk items 1 to 24 decided and renumbered in GitHub Song documents to match the decisions table. Item 20 decided by GitHub-default desync fix. Item 4 closed: hide Load Step Sequence button, do not ask again. Left click Arrange cell, Duplicate position, Stop place, playhead bar snap decided.
Song Panel Mockup refreshed everywhere: hosted Muse space, exported HTML/PNG, and GitHub mockup HTML/PNG. Header Play and Stop removed. Load Step Sequence button hidden. Hosted extra Selected step tooltip wording removed and closed.
Editor Playback route table contradiction fixed. Selected step editor labels are Sequence, Repeats, and Tempo (BPM) only. Per-step Loop or Once is removed; whole-song Loop or Play Once and loop brace apply.
Reconciliation gaps closed: items 1 to 4 numbering, stale mockup controls, and Editor Playback route table.
Still open: device side Song arranger specs are next. Item 15 exact Seq section place is for Kramer to decide later. Item 18 narrow Stitch version later, current narrow behaviour kept. Item 13 migration after launch only; do not ask before launch.
History only, not current starting point:
- Old review branch: opencode-phase3-review-20261217, rewritten head 4ed9f1adcbe18d7aabf36c843cdb415d4427d9f4.
- Old main before identity rewrite: 24c213052f7191302fea4e531f15a54757d90533.
- OpenCode 0.3.35 and 0.3.34 commits in old history are history only.

## Separation rule

- Antigravity must use separate clone/folder/branch.
- Do not work in E:\OpenCode\wingmanqol-review.
- Do not overlap or copy OpenCode side into Gemini/Antigravity side without Kramer decision.
- GitHub is single truth. Do not touch local repo unless Kramer says so. Default is GitHub.
- Antigravity must fetch latest GitHub review branch before starting, verify head and Song UI documents, set exact commit identity CosmoK <15144977+Cosmo-K-444@users.noreply.github.com> before first commit, verify first commit author and GitHub contributors after first push, and not push old PC history.

## Kramer standing rules

- No merge into main until Kramer says exact words: merge into main.
- Song UI walk decisions items 1 to 24 recorded in unknown list, 18 Dec 2026. Item 20 decided by GitHub-default desync fix.
- Item 4 closed: hide Load Step Sequence button, do not ask again. Left click Arrange cell decided.
- Mirror replica unchanged: Antigravity must not touch MPC Sample replica in Mirror.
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
- Public repo history cleaned of SampQOL/REA/decompiling mentions; do not reintroduce them in public docs/code. Decision/handover docs in this branch are working docs.
- Pre-merge wording scan: before any main merge, scan changed docs/code for SampQOL, REA, decompile, decompiling, DFOS copied-code claims, personal Gmail, home address, tokens, private keys. Report every hit plainly. Do not merge until Kramer says exact words: merge into main.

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

- 0.3.36 Antigravity build installed and verified running 18 Dec 2026, firmware 1.4.0.8.
- Song UI work pack is on review branch antigravity-20261218. Review branch head before this handover update was 7e4da1f; fetch latest GitHub head before starting.
- Walk items 1 to 24 decided and renumbered to match the decisions table. Item 20 decided by GitHub-default desync fix. Item 4 closed: hide Load Step Sequence button, do not ask again.
- Song Panel Mockup refreshed everywhere: header Play and Stop removed, Load Step Sequence button hidden, hosted extra Selected step tooltip wording removed.
- Editor Playback contradiction fixed: Selected step editor labels are Sequence, Repeats, and Tempo (BPM) only.
- Reconciliation gaps closed: numbering, stale mockup controls, Editor Playback.
- Still open: device side Song arranger specs next; item 15 Seq section exact place later; item 18 narrow Stitch version later; item 13 migration after launch only.
- No Antigravity Song UI build authorised by this handover. Antigravity builds only when Kramer separately instructs Antigravity. Muse must not make any Wingman build going forward. No merge into main until Kramer says exact words: merge into main.
- History only below: 0.3.35 built, not installed, not merged at that time.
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
- GitHub review branch head before this handover update: 7e4da1f210e79823a0bda510b8a092b522755feb. Fetch latest GitHub review branch and verify actual head before starting.
- Item 21: Song play icon plays whole song from placed playhead; whole-song Loop or Play Once and loop brace repeat apply. Remove Play and Stop controls in header. Approved row 2 superseded.
- Song play icon becomes Stop while playing. Click stop square stops playback, icon returns to play triangle.
- Item 22 Choice B: Add step at playhead; inside a cell, whole cell and later cells shift right, song grows, no split, no replace; empty song Add makes first step.
- Item 23 Choice A: Duplicate copies all step fields with new identity, copy after original step.
- Item 24 Choice A: Clear All confirm exact wording `Clear the whole song chain?`; confirm clears whole song arrangement only.
- Left click Arrange cell, item 1, selects step and places playhead at clicked bar. Playhead snaps to bar start.
- Item 4 final, Kramer exact words: "i don't understand your question. hide the load step sequence button and don't ask again". Hide Load Step Sequence button in Inspector Selected step card. Do not ask item 4 pieces again. Antigravity must not show that button or invent a replacement.
- GitHub is single truth. Do not touch local repo unless Kramer says so. Default is GitHub.
- Antigravity must fetch latest GitHub review branch antigravity-20261218 before starting, verify head and documents, set exact identity CosmoK <15144977+Cosmo-K-444@users.noreply.github.com> before first commit, and not push old PC history.
- Mirror replica unchanged in Component Kit, Song, and DESIGN work.
- No commit without Kramer go ahead for that commit.
- No merge into main until Kramer says exact words: merge into main.
