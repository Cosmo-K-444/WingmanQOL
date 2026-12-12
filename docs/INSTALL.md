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
  firmware-pins.conf        <- filled in at Step 4
  mod-pins.conf             <- generated at packaging time
  scripts/
    supervisor.sh
    supervisor-lib.sh
    usb-gadget.sh
  logs/                     <- created automatically
                               (capture.txt lands here)
```

- `tools/package-card.sh <output-folder>` builds this layout.
- Do not rename the `WingmanQOL` folder.
- Settings survive updates: replace scripts and library,
  keep `settings.conf` and `token.txt`.

## Step 4: capture the build identity

The mod stays off until the 1.4.0.8 identity is captured
from the unit itself. Never copy these values from elsewhere.
No network or developer shell is needed: capture happens
on the card at boot.

Primary route — capture-on-boot:

1. Copy the card layout (Step 3) to the card root.
   - Keep your existing `autorun` folder and other card
     content as they are; this adds `autorun.sh` at the
     root plus the `WingmanQOL/` folder.
   - If an `autorun.sh` already exists at the card root,
     stop and report back before overwriting it.
2. Card in the unit, power on, answer **Yes** to run
   the card script.
   - Before any mod activation, the supervisor runs a
     read-only capture and writes only
     `WingmanQOL/logs/capture.txt`.
   - Capture covers: date, uname, os-release, process
     list, stock app candidates in `/usr/bin`
     (mpc/sample/akai), service listing, first-4096
     sha256 of each candidate, build-id if exposed,
     USB gadget config, network addresses, audio cards,
     mounts.
   - Nothing outside `WingmanQOL/` is written, stock is
     not modified, and a capture failure still boots
     stock. Until identity is pinned, expect the log to
     say "unknown firmware" and stock to run unchanged.
     That is the expected first result, not a failure.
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
  `head -c 4096 "<stock-app-path>" | sha256sum`,
  plus USB gadget listing and the audio channel count
  the computer sees (F34 probe, see
  `shared/usb-gadget.md`).
- This is optional. Capture-on-boot above is the
  primary route and needs no network at all.

## Step 5: first boot test

Use a throwaway project. Then:

1. Card in, boot, answer **Yes**.
   - Expect: `WingmanQOL/logs/capture.txt` refreshed,
     splash marker written, stock UI unchanged.
   - Check `WingmanQOL/logs/supervisor.log` and
     `WingmanQOL/logs/wingman.log` afterwards.
2. Toggle the badge:
   - Set `overlay.badge=false` in `settings.conf`, reboot, Yes.
   - Set it back to `true`, reboot, Yes.
   - The log line `overlay badge on/off` is the Phase 0 proof
     until the drawing path is pinned.
3. Answer **No** at boot: fully stock, no new log lines.
4. Card out: fully stock.
5. Crash behaviour: if the app exits twice within
   120 seconds each time, the supervisor falls back to
   plain stock. Check `WingmanQOL/logs/last-exit.log`.

## Step 6: companion service test (optional, Phase 1)

1. Set `service.enabled=true` in `settings.conf`.
2. Boot with Yes. The supervisor creates
   `WingmanQOL/token.txt` if missing.
3. From the computer, with the token:
   - `GET http://wingman.local:7411/api/state`
   - or the fallback address from `supervisor.conf`.
   - Header: `Authorization: Bearer <token>`.
4. Expect state JSON, and `applied:false` on commands.
   - That is correct for the skeleton.
5. No token, or a wrong token, must return `401`.

## Rollback

- Card out, or answer No: stock. Nothing else to undo.
- To remove WingmanQOL: delete `autorun.sh` and the
  `WingmanQOL/` folder from the card.
- `.wmqol` sidecars can be deleted; stock ignores them.

## What to report back

1. Firmware version shown on the unit.
2. `WingmanQOL/logs/capture.txt` from the Yes boot
   (Step 4) — this carries the stock app path, service,
   hash, build-id, gadget and audio results.
3. `WingmanQOL/logs/supervisor.log` and `wingman.log`.
4. `WingmanQOL/logs/last-exit.log` if anything exited early.
5. Exactly what the screen showed at each boot answer.
