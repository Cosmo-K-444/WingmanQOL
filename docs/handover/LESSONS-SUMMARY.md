# WingmanQOL lessons summary

- Zero brief mode. Plain layman full explanation, important points complete, who does what, why, expected result, failure meaning, next action buttons.
- No optional scope or implementation order decisions by builder tools.
- No proving gates. No adding gates without Kramer knowledge and approval.
- Help move project forward, do not block progress.
- No silent failure on instructed settings; verify running flags before builder run.
- Pre-builder analysis first: exact unit routes/hooks/data paths, flag missing routes/blockers to Kramer before build, builder prompt includes route specifics.
- Exact approved page tables must be attached/included in builder prompt, not summaries only.
- Large prompt must use file attachment route, not command-line argument. OpenCode large prompt as argument failed silently; --file route worked.
- One consolidated build/test run. No piecemeal builds. No re-verifying known manual/stock/prior-proven behaviour.
- Test steps: exact button/knob, expected screen/light/sound, how to exit, what not to press; include only new functionality or truly needed new test.
- Inspect actual interface layout before writing test steps. Do not infer panels/pages from group numbering.
- Report every 10 minutes during builds, include errors and elapsed time, pause on missing tools/error. Monitor must actually relay reports to chat.
- Learning checked after each builder step; append lessons; learning is not a gate.
- CRLF preservation on Windows edits. Helper scripts outside repo where needed. Avoid inline nested-quote Python; write .py file first.
- PC tools verified before build: make, zip, 7z, pkg-config, jq, rsync, ninja, zig, sh, aarch64-linux-gnu-g++.
- Zig objcopy strip wrapper unreliable in one test; -s strips at link time and avoids broken objcopy step, does not fix Zig.
- Basalt required flags: --kv nvfp4 --ple-io direct --resident-experts --resident-budget-gib 6 --max-context 262144 --adapt-swaps 12 --adapt-decay 0.97 --drafter dflash2 --fit-max-tokens. Verify every run, no rollback/change without Kramer.
- OpenCode default model local/gpt-oss-20b; explicit basalt/swift-qwen4 required for Wingman builds.
- Token rule: reuse winMCP token transiently until unavailable, never repeat/log/store/commit.
- Gemini/Antigravity large output by file/branch only, not chat paste.
- Security-flag exact go-ahead presented as button.
- Side chats stay in side chats.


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
