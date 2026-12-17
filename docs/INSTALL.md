# WingmanQOL install — Phase 0-3 + MIDI-control build 0.4.0

Read this fully before the first card test.

- **MCP quick line:** the companion **Settings** page explains MCP,
  checks connection status, and links the installer zip served by
  the unit (`/api/mcp-pc/wingman-mcp-pc.zip`, also on the card in
  `WingmanQOL/mcp-pc/`) with a copy-paste client config. Guided
  install only — nothing installs silently. If the PC has no
  Node 18+ (PATH or a portable copy), the installer offers a
  guided choice: download the official Node LTS portable zip
  from nodejs.org into `%LOCALAPPDATA%\WingmanQOL\node` (exact
  URL shown, typed confirmation, SHA256-verified; the MCP
  config then points at that `node.exe`), open the official
  download page and stop, or abort. Details in
  `tools/mcp-pc/README.md` and the redesign/Phase 3 section
  near the end of this file.

## 0.3.34 — gate removal, sidebar rebuild, Song view, safety changes

- All proving gates removed (no confirm gates on helper-trigger
  commands, no SHIFT+PAD/pads 9-16 refusals, no Reboot B2, no
  capture/confirm harness, no model chop slices).
- Companion sidebar order: Follow Unit, Song, Tracks, Sample,
  Sequence, Mixer, Pad FX, Chop, Sample Select, Sample Record,
  Seq Record, File, Routing, Mirror, Phase 3, Settings. Tuner
  and Metronome moved into Settings. Mock mode removed.
- Disconnect: disabled screen with Connect at top, auto-retry
  every 4 s; timers, event stream and held leases torn down.
- Project save: no confirm gate; an automatic safety snapshot of
  the model state is written before a multi-track stock save;
  the save fails closed only when the snapshot fails.
- Companion default unit address is now HTTPS only
  (https://192.168.155.1:7443); no HTTP fallback port 7411 in
  the companion.

### Remote Screen password — device Settings step-by-step

The service logs in to Remote Screen automatically from the
device's own stock settings. The companion never asks for a
password and has no password entry anywhere. Facts proven on
hardware (read-only probe, 14 Dec 2026): the stock settings
file is `/data/Settings/MPC Sample/MPC Sample.settings` and
the password is stored under the key
`Enhancements.RemoteScreenPassword`; Remote Screen is toggled
by `Enhancements.RemoteScreen` with `Enhancements.Enabled`.

Device-side steps (exact stock path, 0.3.35):

a. On MPC Sample, hold SHIFT and press PAD 8 (MIDI CONFIG).
b. Scroll to Dev Enhancements (Beta).
c. Turn on Remote Screen.
d. MPC Sample will show Address and Password.
e. Return to Companion and press Connect.

Companion Mirror page: with a password set the mirror goes
live. With the password missing (or Remote Screen off) the
Mirror stays blank and shows the exact message
"Disconnected. Set password for remote screen in device
Settings", with the steps above under it. There is no
Companion password entry — the service reads the password
from the device settings and the value is never shown or
logged.

## 0.3.20 — Reboot evidence, square pads, stale-tab warning

- Reboot B2 evidence: every reboot transition and conversion
  line is written and fsynced to the card immediately, so
  poweroff cannot lose the prompt-window log. B2 and B3 press
  lines carry candidate state, and a many-LED-off burst that
  misses the prompt signature is logged as near-miss with its
  off/on counts. Prompt behaviour is unchanged: B2 then B3
  Yes should reboot, B2 then B1 No cancels, B3 Yes alone
  shuts down, normal B2 Tune is untouched.
- Mirror pads are square, matching the actual pads. The whole
  front panel is taller in design size and still scales as
  one unit; labels and selected-pad highlight are preserved.
- The companion header shows the build version to the right
  of "Companion". If the tab version differs from the unit
  mod version, a stale-companion warning tells you to
  hard-reload (Ctrl+F5) before testing.
- SHIFT status in the Mirror reflects the confirmed service
  result for SHIFT down/up, and the service logs every
  shift_hold action. Lease and watchdog release are unchanged.
- Ask-once, synthetic pads, MAC pinning, and inactive decoy
  protection are unchanged. `autorun.sh` is never renamed,
  hidden, or moved.

## 0.3.19 — Reboot B2 CC fix, true held SHIFT, surface pads

- Reboot B2 fix: the helper now reads the real LED traffic
  (Control Change messages), ignores the repeating heartbeat,
  logs candidate counts, and removes the wtmp-only `-w` flag
  when converting the final poweroff to reboot. Prompt order
  is unchanged: B2 then B3 Yes reboots, B2 then B1 No cancels,
  B3 Yes alone shuts down, normal B2 Tune is untouched.
- True held SHIFT: companion SHIFT lock or hold sends a real
  SHIFT press to the unit and keeps it held under a short
  lease renewed while the companion stays open. Unlock,
  release, page hide, or disconnect releases SHIFT; if the
  tab dies, the helper watchdog releases it. While held, safe
  buttons, K1-K3, fader, and encoder act as themselves, so
  stock shows its own SHIFT labels (for example Loop Lock,
  Normalize, Flatten on A04). SHIFT+PAD is still refused.
- Companion pads: pad press now sends the measured physical
  pad press (channel 10) instead of an external MIDI note,
  so the sample should play once and the MPC screen should
  switch to that pad. The bank letter remains a local visual
  state only; PAD BANK is not measured and no device bank
  change is claimed.
- Ask-once, MAC pinning, and inactive decoy protection are
  unchanged. `autorun.sh` is never renamed, hidden, or moved.

## 0.3.18 — ask-once, pad bank indicator, Reboot B2

- Ask-once: answer Yes to the first Developer Mode prompt. The
  stock app relaunched by WingmanQOL should no longer ask the
  autorun question a second time. `autorun.sh` itself is never
  renamed, hidden, moved or touched; only the relaunched stock
  process is told it does not exist, so after a crash or
  improper shutdown the next boot still asks as usual. If a
  second prompt still appears, answer No; the duplicate guard
  refuses a second launch. Off switch: `helper.ask_once=false`
  in settings.conf, then reboot.
- Pad bank indicator: Mirror EFGH/ABCD letters are compact in
  one shared grid, active letter lit white, inactive letters
  dim, and the small green pill aligns under the active bank
  column. Letters change with the local bank state; PAD BANK
  remains visual-only and no device bank change is claimed.
- Reboot B2: in the stock shutdown prompt, B1 is No and B3 is
  Yes. Press B2 first, then B3 Yes, to reboot instead of
  shutting down. B2 then B1 No cancels and returns to the
  project. B3 Yes alone shuts down as stock. B2 outside the
  prompt keeps its normal Tune job and is never altered,
  delayed or swallowed. Stock save and shutdown work runs
  unchanged up to the final power-off step, which is the only
  step converted to reboot. Off switch:
  `helper.reboot_b2=false` in settings.conf, then reboot.
- Both helper switches default on when absent or true, because
  installs preserve existing settings.conf. Any other value is
  treated as off. Both also require the exact firmware
  fingerprint; any doubt leaves stock behaviour untouched.

## 0.3.17 — mirror layout, browser audio, icons, splash probe

- Mirror front panel: MAIN VOLUME removed, screen enlarged to
  480x360 design pixels, screen centre aligned to the K2 centre,
  B1-B3 span the full screen width above the screen text-menu
  columns. Whole-panel scaling and the disconnected blank-screen
  overlay are unchanged. Inspector encoder centre aligns with
  K1/K2/K3; inspector fader is a vertical slider inside the same
  row height.
- Browser audio: auto-defaults to the MPC Sample input by label
  (remembered choice first), never silently uses a Scarlett
  microphone, shows the exact selected input and exact browser
  error name/message per constraint-ladder attempt, and claims
  Browser output only after a verified MPC track is playing.
- Sidebar logo, favicon, touch icon and all app icons use the
  two-wings no-text mark, cache-busted; the WingmanQOL wordmark
  below the sidebar logo is separate text only.
- Splash: full bounded stdout/stderr logged per call (not first
  line only), with a bounded delay/--nowait/--drop probe ladder
  on frame failure inside the same budget and static fallback.
  Stock launch never depends on splash success. Animation is
  still a hardware check until frames_sent reaches 26/26.
- Double prompt: duplicate guard kept; no repo evidence proves
  safe second-prompt suppression, so autorun.sh is not renamed
  or hidden. Answer Yes first, No second.
- Stray root WingmanQOL: install-time cleanup only, never at
  boot and never auto-deleted. After companion HTTP+HTTPS
  verification, run tools/stray-root-cleanup.sh <card-root>
  (dry-run) then with --apply; it refuses unless the autorun
  layout is complete and the stray holds only logs//tls/, and
  preserves stray logs/tls whole under
  autorun/WingmanQOL/backups/ so cert/key pairs never mix.
- Power-button B2 Reboot remains blocked/logged: no safe prompt
  detection or reboot route is established in the repo, so it
  is not faked. B1 Yes shutdown / B3 No stay stock.

## 0.3.16 — card layouts, stray folder, boot prompts, splash

- Two layouts are supported, both with `autorun.sh` at the
  card root:
  1. Root layout: `autorun.sh` + `WingmanQOL/` at the root.
  2. Autorun layout: `autorun.sh` at the root +
     `autorun/WingmanQOL/` (Kramer's current card).
- Layout detection:
  1. A complete layout wins. Complete means it has
     `companion/index.html`, `settings.conf`, `mod-pins.conf`,
     `wingman-service` and `scripts/supervisor.sh` +
     `scripts/supervisor-lib.sh`.
  2. A stray root `WingmanQOL/` containing only `logs/` and
     `tls/` (created by the 0.3.15 service, which was launched
     with only the card root and 404'd the companion) does not
     shadow a complete `autorun/WingmanQOL/`.
  3. If both layouts are complete, the root layout wins.
     That is the deterministic documented choice; remove or
     rename the copy you do not want before booting.
  4. The supervisor passes the actual mod folder explicitly
     (`WINGMAN_MOD_DIR`) to the service and to stock/helper.
     Companion, settings, TLS, logs, MCP-PC downloads,
     snapshots and writes resolve under that folder only.
     `.wmqol` sidecars under the card root stay allowed.
- Stray-folder migration (manual, at install time only):
  1. Nothing auto-moves or auto-deletes user files. The
     supervisor only logs that a stray folder was detected.
  2. With the card in the computer, look inside the stray
     root `WingmanQOL/` first. Expect only `logs/` and `tls/`.
  3. Copy (do not move yet) any `tls/` certificate/key and
     any log you want to keep into
     `autorun/WingmanQOL/tls/` and `autorun/WingmanQOL/logs/`,
     without overwriting a certificate, key or
     `settings.conf` that is already there. If both places
     have a certificate/key pair, keep the pair from the
     complete layout and set the stray pair aside; never mix
     a certificate from one pair with a key from the other.
  4. Verify: boot once, answer Yes to the first prompt,
     confirm the companion loads over HTTP and HTTPS and the
     log names `mod_dir=.../autorun/WingmanQOL`.
  5. Only after that verification, remove the stray root
     `WingmanQOL/` folder yourself. If it contains anything
     other than `logs/`/`tls/`, stop and keep it until its
     contents are identified.
- Boot prompts:
  1. Answer **Yes** to the first prompt.
  2. If a second prompt appears, answer **No**. Stock is
     already running from the first Yes, and the duplicate
     guard refuses a second supervisor/stock launch.
  3. No repo evidence proves a safe way to suppress the
     second prompt or rename/hide `autorun.sh`, so neither
     is done. The prompt is stock behaviour.
- Splash (animated logo):
  1. Frames are sent with `az0x-splashctl show-image --keep
     --wait`; the final frame, or the static fallback image,
     uses `--drop --wait` to release splash ownership.
  2. Each call's stdout/stderr first line and exit code are
     logged (`splash 0.3.16 ctl ...`), with one bounded retry
     per frame, pacing between frames, a bounded total
     budget, and the static fallback on failure.
  3. Frame visibility on hardware is still a check, not a
     claim, until the next Yes boot proves it.

## Plain warnings first

- This build is a skeleton.
  - The packaged `libwingmanqol.so` is a real **aarch64** build
    (Zig cross-compile, glibc 2.31 target), so it can load on
    the unit — but hooks are unpinned and fail-closed.
  - Stock-facing features are off until pinned on the unit.
  - The harmless test is the overlay badge toggle.
- Same card, no backup: that is the owner's decision.
  - The mod writes only inside the `WingmanQOL/` folder,
    plus `.wmqol` sidecar files.
  - First boot is read-only outside that folder.
  - Even so: test with a throwaway project only.
  - Do not open a project you care about during Phase 0 tests.
- Nothing is flashed. Card out = stock. "No" at boot = stock.
- Developer Mode exposes other USB services.
  - Connect only to a trusted computer.

## Step 1: update the unit first

1. Update the MPC Sample to firmware **1.4.0.8**.
2. Confirm the version on the unit's system screen.
3. Do not test the card before this update.
   - The mod is pinned to 1.4.0.8.
   - Any other firmware = mod off, stock runs, by design.

## Step 2: enable Developer Mode

1. Turn on Developer Mode in the unit's settings
   (the firmware 1.4 developer enhancements option).
2. From then on, each start with the card in asks whether
   to run the card script.
   - **Yes**: WingmanQOL supervisor starts.
   - **No**, or no answer: fully stock.
3. Card out: fully stock, no prompt.

## Step 3: copy the card layout

Copy to the card root:

```text
READ-FIRST.md               <- this file, read before copying
autorun.sh                  <- card entry point
WingmanQOL/
  libwingmanqol.so          <- mod library (aarch64 build)
  settings.conf             <- from mod/config/settings.conf.example
  supervisor.conf           <- from mod/config/supervisor.conf.example
  firmware-pins.conf        <- 1.4.0.8 identity pinned (Step 4 done)
  mod-pins.conf             <- generated at packaging time
  companion/               <- companion web app (served by unit)
  mcp-pc/                  <- MCP installer zip + scripts
                              (served at /api/mcp-pc/...)
  scripts/
    supervisor.sh
    supervisor-lib.sh
    usb-gadget.sh
  logs/                     <- created automatically
                               (capture.txt lands here)
```

- `tools/package-card.sh <output-folder>` builds this layout.
- Root `autorun.sh` route above is the primary route.
- Boot-launcher route also works: if the card already boots
  through a launcher menu (SampleBoot), the same two items
  (`autorun.sh` + `WingmanQOL/`) can live together in
  `autorun/mods/<folder>/` on the card and be picked from
  the launcher menu. Keep them together in one folder;
  do not split them. Capture v1 was taken this way.
- Do not rename the `WingmanQOL` folder.
- Settings survive updates: replace scripts and library,
  keep `settings.conf`.

## Step 4: build identity — DONE 12 Dec 2026

Captured on the unit (capture v2) and pinned in the package
defaults: stock binary `/usr/bin/MPC Sample` (128398464
bytes), service `ac50.service`
(`ExecStart=/usr/bin/launch-ac50`), firmware 1.4.0.8
first-4096 hash in `firmware-pins.conf` / `settings.conf`.
No build-id exposed on the unit; none invented.
Capture still refreshes `capture.txt` fast on every Yes
boot (no stock wait), then stock is relaunched.
Re-capture only if firmware changes:

Primary route — capture-on-boot:

1. Copy the card layout (Step 3) to the card root, or
   replace `autorun.sh` + `WingmanQOL/` wherever they
   already are (boot-launcher route:
   `autorun/mods/<folder>/`, same folder as before).
   - Keep your existing `autorun` folder and other card
     content as they are; the root route adds
     `autorun.sh` at the root plus the `WingmanQOL/`
     folder.
   - If an `autorun.sh` already exists at the card root
     and it is not WingmanQOL's, stop and report back
     before overwriting it.
2. Card in the unit, power on, answer **Yes** to run
   the card script.
   - Before any mod activation, the supervisor runs a
     read-only capture (capture v2) and writes only
     `WingmanQOL/logs/capture.txt`. The first line reads
     `=== WingmanQOL capture v2 ===`.
   - Card boot stops the stock service, so capture does
     NOT wait for the stock process (`CAPTURE_WAIT_SECONDS=0`;
     the old 60s wait blanked the screen). Capture is fast,
     then the supervisor relaunches stock itself with
     `systemctl start ac50.service` and exits.
   - Capture covers: date, uname, os-release, stock
     process wait, process list, stock app candidates
     in `/usr/bin` (mpc/sample/akai) with `ls -l`,
     size/mtime, first-4096 byte count and sha256
     (read with `dd`; capture v1's `head` read produced
     the empty-input hash for `/usr/bin/MPC Sample`),
     build-id if exposed, service listing and status,
     `ac50.service` and `az0x-usb-gadget@.service` unit
     files, USB gadget config and function attribute
     values (network dev/host address and interface
     name, audio channel masks and sample rates, MIDI
     port counts), network addresses, audio cards,
     mounts.
   - Nothing outside `WingmanQOL/` is written, stock is
     not modified, and any failure still relaunches stock.
     Expect stock UI within seconds of the Yes answer.
3. Let the stock UI come up, then power off normally
   (power button, push Yes).
4. Card into the computer. Send back
   `WingmanQOL/logs/capture.txt` (and
   `WingmanQOL/logs/supervisor.log`).
5. From capture.txt, the pins get filled in for you:
   - `WingmanQOL/supervisor.conf`: `STOCK_APP`,
     `STOCK_SERVICE`.
   - `WingmanQOL/firmware-pins.conf`: `1.4.0.8 <hash>`.
   - `WingmanQOL/settings.conf`:
     `build.stock_binary_hash=<hash>` and
     `build.stock_build_id` if one was exposed.
     If no build-id is exposed, that is reported as-is;
     one is never invented.
   - Then a rebuilt card package comes back with the
     identity pinned, ready for Step 5.

Optional route — network/developer shell:

- If the USB network link answers (unit at
  192.168.155.1), the same values can be read live:
  stock app path/service, then
  `dd if="<stock-app-path>" bs=4096 count=1 | sha256sum`,
  plus USB gadget listing and the audio channel count
  the computer sees (F34 probe, see
  `shared/usb-gadget.md`).
- This is optional. Capture-on-boot above is the
  primary route and needs no network at all.

## Step 5: first boot test

Use a throwaway project. Then:

1. Card in, boot, answer **Yes** (or pick WingmanQOL in
   the SampleBoot launcher, `autorun/mods/wingman-qol-card/`).
   - Expect: **stock UI within seconds**. Card boot stops
     `ac50.service`; the supervisor captures fast, checks
     the pinned 1.4.0.8 identity, relaunches stock via
     `systemctl start ac50.service`, verifies the stock
     process, logs proof, and exits non-blocking.
   - A blank screen beyond ~30 seconds is a failure:
     power off, card out, boot stock, send the logs.
   - Check `WingmanQOL/logs/supervisor.log` afterwards:
     firmware line, `overlay badge true/false`,
     `stock relaunch via systemctl`,
     `stock process seen`.
2. Toggle the badge:
   - Set `overlay.badge=false` in `settings.conf`, reboot, Yes.
   - Set it back to `true`, reboot, Yes.
   - The log line `overlay badge on/off` is the Phase 0 proof
     until the drawing path is pinned.
3. Answer **No** at boot: fully stock, no new log lines.
4. Card out: fully stock.
5. Report back `supervisor.log` + `capture.txt` and
   exactly what the screen showed, and how long stock
   UI took to appear.

USB audio finding (capture v2): stock gadget `ac50`
(idVendor 0x09e8, idProduct 0x205c) is MIDI 1/1 ports +
NCM network (usb0 192.168.155.1/28) + UAC2 audio
**2 channels** (chmask=3, 44100 Hz). 16 USB outputs
(F34) therefore need gadget reconfiguration; stock
does not provide them.

## Step 6: companion service test (Phase 1)

Verified on hardware 12 Dec 2026 (firmware 1.4.0.8):

1. `service.enabled=true` ships in `settings.conf`.
   Boot with Yes. The supervisor copies the service binary
   to `/tmp` (card mount is noexec), starts it non-blocking,
   and still relaunches stock.
2. Companion page, served from the unit (0.3.35: HTTPS only):
   - Just open `https://192.168.155.1:7443/` on the computer
     connected by USB. It connects automatically; there is
     nothing to enter. The self-signed certificate shows a
     trust warning the first time -- accept it for
     192.168.155.1.
   - `wingman.local` (mDNS): planned / in the service-side
     code path, **untested on the unit**. If
     `https://wingman.local:7443/` resolves, it should reach
     the same service — but do not debug mDNS before the IP
     works. The fallback IP `192.168.155.1` is the reliable
     address and the one to report results against. Windows
     may need a Bonjour/mDNS resolver for `.local` names;
     that is a computer-side issue, not a unit fault.
   - No auth: the service is reachable only via the USB
     network link (192.168.155.1); anyone with USB access
     to the unit can use the API.
3. API checks, no auth header needed:
   - `GET /api/state` returns state JSON (firmware 1.4.0.8).
   - `GET /api/files?path=WingmanQOL` lists the mod folder.
   - `POST /api/command` with `{"command":"play"}` returns
     `applied:false, modelUpdated:true` — correct until
     stock dispatch is pinned.
   - `GET /api/screenshot` returns the labelled placeholder
     (`X-Wingman-Placeholder: true`). No framebuffer device
     exists on the unit; the stock remote-screen service
     listens on port 7447 and is not plain HTTP, so the
     real frame source is not pinned yet.
   - `/api/events` is a WebSocket, no auth.
4. All routes answer without any credential.
5. Stock UI/process must keep running throughout.

Unit quirks found 12 Dec 2026: `head` in a pipeline and
`od -An -tx1` fail on the unit; the supervisor avoids both.

## Phase 2 — built on the VM, NOT installed

Status, plainly:

- Phase 2 is built/prepared on the VM only.
- Nothing Phase 2 is installed on the unit or the PC.
- Nothing below runs anywhere until the explicit go-ahead
  for the Phase 2 install. This section is the plan for
  that day, written down in advance.
- Phase 2 scope in this package:
  1. MCP tools for tracks, notes, chop, tuner, key and
     sample trim (18 new, 52 total), destructive ones
     behind `confirm: true`, mapping to same-named
     service commands (`POST /api/command`).
  2. Permanent MCP server on the PC
     (`tools/mcp-pc/`, guided installer, no silent install).
  3. Screen-mirror probe tooling (`tools/mirror-probe/`).
     Evidence so far: no `/dev/fb*`, DRM over SPI, stock
     `az0x-webserver` on port 7447, not plain HTTP.
     The screenshot placeholder stays until a frame
     source is pinned.
  4. `wingman.local` mDNS name (see Step 6): planned /
     in the service-side code path, untested on the unit,
     fallback IP `192.168.155.1` stays authoritative.

### Warnings before any Phase 2 hardware test

- **Throwaway project only.** Same rule as Phase 0/1:
  do not open a project you care about.
- **Stock-save warning:** do not press Save in stock on
  a real project during Phase 2 tests.
  - Phase 2 commands may update the WingmanQOL service
    model before they are proven to reach stock
    (`applied: false, modelUpdated: true`).
  - A stock save writes the stock project as stock sees
    it, which may not include model-only changes — and
    saving over a good project to "keep" a test change
    can destroy the last known-good copy.
  - Test changes live and die in the throwaway project.
    If a change matters, it gets re-done deliberately
    after the exit criteria below pass.
- Destructive MCP tools (`duplicate_track`, `clear_track`,
  `delete_note`, `clear_notes`, `chop_sample`,
  `apply_sample_trim`, plus `load_project`, `save_project`,
  `assign_sample_to_pad`) refuse without `confirm: true`.
  That gate is a seatbelt, not a substitute for the
  throwaway-project rule.
- Card out / No at boot = stock, as before. Phase 2
  changes nothing about rollback.

### Install steps (later, only after the go-ahead)

1. Re-read the plain warnings at the top of this file
   and the Phase 2 warnings above.
2. Confirm firmware is still **1.4.0.8** on the unit.
   Any other firmware = stop; pins first, install later.
3. Package the card with the Phase 2 build
   (`tools/package-card.sh <output-folder>`), keeping
   your existing `settings.conf`.
4. Copy `autorun.sh` + `WingmanQOL/` to the card exactly
   as in Step 3 (root route or boot-launcher folder,
   kept together). If an `autorun.sh` that is not
   WingmanQOL's is already at the card root, stop and
   report back before overwriting it.
5. Boot with a **throwaway project**, answer **Yes**.
   Expect stock UI within seconds, as in Step 5.
   A blank screen beyond ~30 seconds is a failure:
   power off, card out, boot stock, send the logs.
6. Check the service from the computer by USB:
   - `https://192.168.155.1:7443/` loads the companion.
   - `GET /api/state` returns state JSON, firmware 1.4.0.8.
   - Only then, optionally, try `https://wingman.local:7443/`
     and record whether mDNS resolves. IP first, name second.
7. Install the permanent MCP server on the PC:
   - Follow `tools/mcp-pc/README.md` exactly
     (`-WhatIf` preview first, type `INSTALL`, merge the
     config example into the MCP client yourself).
   - No Node 18+ on the PC is handled by the installer itself:
     guided `PORTABLE` / `BROWSER` / `ABORT` choice, no silent
     download (see the MCP quick line at the top).
   - Check the client lists 52 `wingman-qol` tools.
8. Exercise Phase 2 in the throwaway project, one group
   at a time, checking the service envelope each time:
   tracks, notes, chop, tuner, key, sample trim.
   - `applied: true` = reached the unit.
   - `applied: false, modelUpdated: true` = model only;
     record it as such, never as a unit change.
   - Destructive tools: first call without `confirm`
     must be refused; then call with `confirm: true`.
9. Mirror probe, only if separately agreed:
   `python3 tools/mirror-probe/probe_mirror.py --dry-run`
   first, then the real run; send the JSON report back
   unedited. Placeholder stays either way until pinned.
10. Power off normally. Send back the logs and results
    listed under "What to report back" below, plus the
    Phase 2 checklist results.

### Hardware exit criteria

Phase 2 counts as working on hardware only when all of
these are observed on the unit, not inferred from the VM:

1. Boot with Yes: stock UI within seconds, stock process
   verified in `supervisor.log`, no blank-screen hang.
2. Companion loads at `https://192.168.155.1:7443/` and
   `/api/state` reports firmware 1.4.0.8.
3. `wingman.local` result recorded either way (resolves
   and serves, or does not); fallback IP works regardless.
4. MCP client on the PC lists 52 tools from the permanent
   install, and `get_state` answers against the unit.
5. Each Phase 2 group (tracks, notes, chop, tuner, key,
   sample trim) exercised in the throwaway project with
   the envelope recorded; anything `applied: false` is
   listed as model-only, not claimed as working.
6. Every destructive Phase 2 tool refused without
   `confirm: true` and accepted with it.
7. Stock UI stays responsive throughout; playback and
   stock save/load of the throwaway project still work.
8. No writes outside `WingmanQOL/` and `.wmqol` sidecars.
9. No at boot and card-out both give fully stock behaviour.
10. Logs (`supervisor.log`, `wingman.log`, `capture.txt`)
    and the mirror-probe JSON (if run) sent back.

Anything short of that is "Phase 2 partially verified",
with the failing items named — not a pass.

## Companion redesign + Phase 3 — installed 13 Dec 2026

Status, plainly:

- Built/prepared on the VM only. Not installed on the unit or PC.
- Nothing below runs anywhere until the explicit install go-ahead.
- Scope:
  1. Sidebar companion: Tracks, Step Edit, Sample, Chop, Mixer,
     Browser, Tuner/Key, Metronome, Routing, Mirror, Settings.
     Slim transport on top, contextual inspector on the right,
     phone layout collapses to a page strip + stacked inspector.
  2. Shared page state: `companionPage` / `mpcPage` in state,
     `GET/POST /api/page`, pushed over the event stream.
     Sidebar selection updates the model; making the unit screen
     follow stays `applied: false` (page dispatch/input hooks
     unpinned, no hardware evidence yet).
  3. Knobs everywhere (arc + pointer, 45px standard / 35px
     small): mouse wheel, Shift-fine, vertical drag,
     double-click reset, keyboard arrows, bipolar pan/tune.
     No sliders remain in the companion.
  4. MCP discoverability on the Settings page (see MCP line at
     the top of this file): status check, installer zip served
     by the unit, copy-paste client config with the unit address.
  5. Phase 3 features, model/service/companion/MCP:
     - F04 Track View selection, loop, note fades.
     - F05 rec quantize, humanize (deterministic seed), spread.
     - F17 sequences and song chain.
     - F18 mutes stored per sequence, recalled on switch.
     - F19 global metronome whenever playback is triggered
       (pads / sequence / song): kick on odd beats, snare on
       even beats, count-in 1 or 2 bars. The click is
       monitor-only and must stay out of USB/line recordings;
       routing it into a recording is refused in the model.
     - F23 automation points and erasing automation by range.
     - 29 new MCP tools, 81 total; destructive ones need
       `confirm: true`.
     - `.wmqol` sidecar persists the Phase 3 model (unknown
       fields preserved).
- Every stock-facing Phase 3 / page-sync change reports
  `applied: false` with a per-feature unpinned reason. Model
  changes are not unit changes until proven on hardware.

### Install steps (later, only after the go-ahead)

1. Re-read the warnings at the top and the Phase 2 warnings.
2. Confirm firmware is still **1.4.0.8**.
3. Package the card (`tools/package-card.sh <output-folder>`),
   keeping your existing `settings.conf`. The package now also
   carries `WingmanQOL/companion/` and `WingmanQOL/mcp-pc/`
   (installer zip + scripts).
4. Copy `autorun.sh` + `WingmanQOL/` to the card as in Step 3.
5. Boot with a **throwaway project**, answer **Yes**.
6. Open `https://192.168.155.1:7443/`:
   - Sidebar pages switch; inspector follows the page.
   - Settings page: run the MCP status check, download
     `wingman-mcp-pc.zip` from the unit, follow its README
     (guided installer, type `INSTALL`, merge config yourself).
   - MCP client should list 81 `wingman-qol` tools.
7. Exercise Phase 3 in the throwaway project, recording the
   envelope each time (`applied: false` = model only):
   selection/loop/fades, quantize/humanize/spread, sequences/
   song, mutes recall, metronome schedule + count-in,
   automation erase, page selection.
8. Power off normally; send logs + checklist results.

### Hardware exit criteria

1. Boot Yes: stock UI within seconds; companion loads.
2. Sidebar page selection updates the model and the banner
   honestly reports page sync `applied: false` until pinned;
   any unit-screen following is observed, not assumed.
3. Knobs: wheel, Shift-fine, drag, double-click reset and
   keyboard all work; no slider is left anywhere.
4. Settings MCP download serves the zip from the unit; the
   guided installer works on the PC; client lists 81 tools.
5. Each Phase 3 group exercised with envelopes recorded;
   metronome click routing checked against recordings
   (click must not appear in a USB/line recording) before
   any click is claimed working on the unit.
6. Destructive Phase 3 tools refused without `confirm: true`.
7. Rollback unchanged: No at boot / card out = stock.

## Rollback

- Card out, or answer No: stock. Nothing else to undo.
- To remove WingmanQOL: delete `autorun.sh` and the
  `WingmanQOL/` folder from the card.
- `.wmqol` sidecars can be deleted; stock ignores them.

## What to report back

1. Firmware version shown on the unit.
2. `WingmanQOL/logs/capture.txt` from the Yes boot
   (Step 4, capture v2) — this carries the stock app
   path, service, hash, build-id, gadget and audio
   results, and whether the stock process was seen.
3. `WingmanQOL/logs/supervisor.log` and `wingman.log`.
4. `WingmanQOL/logs/last-exit.log` if anything exited early.
5. Exactly what the screen showed at each boot answer.


## MIDI-control build 0.4.0 (13 Dec 2026)

1. Set these on the unit itself (Settings -> MIDI). They are
   stock settings and keep working standalone without the
   companion:
   - MIDI Port: USB
   - Pad MIDI In: On
   - MIDI Sync In: MIDI Clock
   - Receive Program Change: Sequence
   - (Pad MIDI Out: Always if you also want pad notes out;
     MIDI Thru: Off; MIDI Sync Out: Off.)
2. In companion Settings, confirm the four checklist items.
   WingmanQOL detects the ALSA route to stock's input port
   automatically but cannot read stock settings back; the
   checklist is persisted in `WingmanQOL/settings.conf`.
3. Verify in a throwaway project:
   - Companion pad tap triggers the pad (applied: true).
   - Companion Play starts the sequence following MIDI clock;
     Stop ends it. Flagged standalone exception: closing the
     companion does not stop clock playback — Stop first.
   - Companion sequence select changes the stock sequence
     (Program Change = sequence-1).
4. MCP is now 83 tools (added `get_midi_status`,
   `set_midi_settings`); play/stop/trigger_pad/select_sequence
   return the full applied envelope in unit mode.
5. Standalone principle audit: see README. Companion-only
   items (knob wheel, inspector mirror, PC MCP/Node
   installer) change no unit state.
