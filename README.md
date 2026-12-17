# WingmanQOL

<p align="center"><img src="assets/wingmanqol-icon-512.png" alt="WingmanQOL logo" width="420" /></p>

A quality-of-life mod plus DAW-like companion app for the Akai MPC Sample.
Stock workflow stays in charge; WingmanQOL rides alongside it.

- Firmware target: **1.4.0.8**
- Project sidecar extension: `.wmqol`
- Companion transport: network-over-USB HTTPS at `192.168.155.1:7443`
  (0.3.35 removed HTTP 7411 completely; the service binds HTTPS only),
  no auth (USB link only; anyone with USB access to the unit can use
  the API)
- `wingman.local` (mDNS) is planned / in the service-side code
  path but **untested on the unit**. The fallback IP
  `192.168.155.1` is the reliable address; use the name only
  once mDNS is proven on hardware, and fall back to the IP
  if it does not resolve.
- MCP server in the companion, high priority from Phase 1

## Status: Phase 0-3 installed on unit/PC 13 Dec 2026; MIDI-control build 0.4.0 (see below)

1. Phase 0 foundations and safety: supervisor, settings, sidecar,
   safety net, fail-closed mod library skeleton.
2. Phase 1 companion link + MCP: on-unit HTTP/WebSocket service,
   React companion with mock mode, MCP server (34 v1 tools).
   Verified on hardware 12 Dec 2026 (firmware 1.4.0.8).
3. Phase 2 (installed 13 Dec 2026):
   - 18 more MCP tools (tracks, notes, chop, tuner, key,
     sample trim; 52 total), destructive ones confirm-gated,
     mapping to same-named service commands.
   - Permanent MCP-on-PC package in `tools/mcp-pc/`
     (guided installer, no silent install).
   - Screen-mirror probe tooling in `tools/mirror-probe/`
     (evidence: no `/dev/fb*`, DRM over SPI, stock
     `az0x-webserver` on port 7447, not plain HTTP;
     screenshot placeholder stays).
   - Install steps and hardware exit criteria:
     [docs/INSTALL.md](docs/INSTALL.md), Phase 2 section.
4. Companion redesign + Phase 3 + final logo (installed
   13 Dec 2026):
   - Sidebar pages (Tracks, Step Edit, Sample, Chop, Mixer,
     Browser, Tuner/Key, Metronome, Routing, Mirror, Settings),
     slim transport, contextual right inspector, phone collapse.
   - Shared page state (`companionPage` / `mpcPage`); sidebar
     selection updates the model, unit-screen sync stays
     `applied: false` until the page hooks are pinned.
   - Own knob component (arc + pointer, 45px / 35px small):
     wheel, Shift-fine, vertical drag, double-click reset,
     keyboard arrows, bipolar pan/tune. No sliders remain.
   - Settings page MCP section: explanation, connection-status
     check, installer zip download served by the unit
     (`/api/mcp-pc/wingman-mcp-pc.zip`), copy-paste client config.
   - Phase 3 model/service/companion/MCP (83 tools total with
     the MIDI build below):
     F04 Track View selection/loop/fades, F05 rec
     quantize/humanize (deterministic seed)/spread, F17
     sequences/song, F18 per-sequence mutes, F19 global
     metronome (kick odd / snare even, count-in 1/2 bars,
     monitor-only click kept out of recordings), F23 erasing
     automation. Sidecar persistence included.
   - Stock-facing changes stay `applied: false` with unpinned
     reasons until hardware evidence pins the hooks.
5. Other stock-facing features stay off until pinned on real
   hardware. Unknown firmware build = mod off, stock runs.

6. MIDI-control build 0.4.0 (13 Dec 2026):
   - Knob mouse-wheel fixed (non-passive handler; wheel turns
     the knob, never scrolls the page).
   - Mirror as its own section in the right inspector (B1-B3
     on top, screen fit to inspector width, K1-K3 + encoder
     below), always visible beside the contextual inspector.
   - MCP installer handles missing Node: detects Node 18+
     (PATH or portable), otherwise offers a guided official
     portable Node download (user confirmation first) instead
     of stopping. Settings states the Node 18+ prerequisite.
   - Unit-side MIDI pads/transport/sequence: the service sends
     via the ALSA sequencer to stock's own MIDI input. Pads =
     channel 1 notes 36-51, transport = Start/Clock/Stop,
     sequence select = Program Change (sequence-1). These
     report `applied: true` only when the route is found.
   - Settings detection: route detection is automatic; the
     four stock settings cannot be read back, so Settings has
     an honest confirm checklist, persisted in
     `WingmanQOL/settings.conf` on the card.

## Card layouts and boot prompts (0.3.16)

- `autorun.sh` sits at the card root in both layouts:
  `WingmanQOL/` at the root, or `autorun/WingmanQOL/`.
- A complete layout wins; a stray root `WingmanQOL/` with
  only `logs/`/`tls/` never shadows a complete
  `autorun/WingmanQOL/`. If both are complete, the root
  layout wins. See docs/INSTALL.md for the manual
  stray-folder migration (nothing is auto-deleted).
- Answer Yes to the first boot prompt. If a second prompt
  appears, answer No: stock is already running and the
  duplicate guard refuses a second launch.

## Standalone principle

Whatever changes in the companion should be usable standalone
without the companion, unless absolutely necessary.

Audit of this build:

1. MIDI settings are set on the unit itself (MIDI Port USB,
   Pad MIDI In On, MIDI Sync In MIDI Clock, Receive Program
   Change Sequence) and keep working standalone; the
   companion checklist only records confirmation, persisted
   on the card so it survives companion/service restarts.
2. Pad triggers and sequence select are plain stock MIDI
   behaviour; the result is visible/usable on the unit with
   no companion attached.
3. Flagged exception: companion/MCP Play makes the unit
   follow MIDI clock generated by the WingmanQOL service on
   the unit. Closing the companion does not stop it; press
   Stop in the companion/MCP, or power-cycle / No-boot for
   pure stock. Standalone PLAY on the unit is stock sync
   behaviour while Sync In is MIDI Clock.
4. Companion-only by nature (no standalone equivalent
   needed): knob wheel behaviour, inspector mirror layout,
   MCP/Node installer on the PC. None of these change unit
   state, so nothing is stranded when the companion closes.
5. Model-only features (tracks/notes/etc.) still report
   `applied: false`; they never claimed a standalone change.
6. 0.5.0 refinements audit: double-tap Stop sends plain MIDI
   stop-all (standalone device behaviour); SHIFT combos and
   remote taps stay `applied: false` until dispatch pins;
   sequence flash is companion-only interim (flagged, device
   flash pending Remote Screen evidence); Chop assignment
   preview/bank overflow is model-only; connection badge and
   auto-reconnect change no unit state.

7. Nothing is flashed. Card out = stock. "No" at boot = stock.

## Layout

1. `mod/` — on-unit mod library (C++17) and supervisor scripts.
2. `companion/` — React + Vite + TypeScript + Zustand companion,
   plus the MCP server in `companion/mcp-server/`.
3. `shared/` — protocol and USB gadget design shared by both sides.
4. `tools/` — build and card packaging scripts, plus the
   prepared `mcp-pc/` installer package and `mirror-probe/`
   tooling (both VM-only until the go-ahead).
5. `docs/` — install and test instructions.
6. `tests/` — unit tests and mock fixtures.

## Quick start

Companion mock preview, no unit needed:

```sh
cd companion
npm install
npm run dev
```

Open `http://localhost:5173/` — mock mode loads automatically.

MCP server against mock state:

```sh
cd companion
npm run test:mcp
npm run mcp
```

Mod host build and tests:

```sh
tools/build.sh
```

An aarch64 cross compiler (`aarch64-linux-gnu-g++` or `zig`) is
needed for a unit build; without one the script builds for the host
only and says so. It never downloads a toolchain.

Card test: read [docs/INSTALL.md](docs/INSTALL.md) fully first.
Update the unit to firmware 1.4.0.8 before any card test, and test
with a throwaway project only.
