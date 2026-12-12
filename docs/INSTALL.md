# WingmanQOL install — Phase 0/1 skeleton

Read this fully before the first card test.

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
  keep `settings.conf` and `token.txt`.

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
   Boot with Yes. The supervisor creates
   `WingmanQOL/token.txt` if missing/empty, copies the
   service binary to `/tmp` (card mount is noexec), starts
   it non-blocking, and still relaunches stock.
2. Companion page, served from the unit:
   - Open `http://192.168.155.1:7411/` on the computer
     connected by USB. Expect the WingmanQOL Companion.
   - Enter the token from `WingmanQOL/token.txt` when the
     companion asks. Keep the token private.
3. API checks, with header `Authorization: Bearer <token>`:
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
   - `/api/events` is a WebSocket; token via `?token=`.
4. No token, or a wrong token, must return `401`.
5. Stock UI/process must keep running throughout.

Unit quirks found 12 Dec 2026: `head` in a pipeline and
`od -An -tx1` fail on the unit; the supervisor avoids both.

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
