# WingmanQOL

<p align="center"><img src="assets/wingmanqol-logo-wordmark.png" alt="WingmanQOL logo" width="420" /></p>

A quality-of-life mod plus DAW-like companion app for the Akai MPC Sample.
Stock workflow stays in charge; WingmanQOL rides alongside it.

- Firmware target: **1.4.0.8**
- Project sidecar extension: `.wmqol`
- Companion transport: network-over-USB at `192.168.155.1:7411`, no auth
  (USB link only; anyone with USB access to the unit can use the API)
- `wingman.local` (mDNS) is planned / in the service-side code
  path but **untested on the unit**. The fallback IP
  `192.168.155.1` is the reliable address; use the name only
  once mDNS is proven on hardware, and fall back to the IP
  if it does not resolve.
- MCP server in the companion, high priority from Phase 1

## Status: Phase 0 + 1 skeleton; Phase 2 + redesign/Phase 3 + final logo prepared on VM — unit/PC install DEFERRED, not installed

1. Phase 0 foundations and safety: supervisor, settings, sidecar,
   safety net, fail-closed mod library skeleton.
2. Phase 1 companion link + MCP: on-unit HTTP/WebSocket service,
   React companion with mock mode, MCP server (34 v1 tools).
   Verified on hardware 12 Dec 2026 (firmware 1.4.0.8).
3. Phase 2 is built/prepared on the VM only and **not
   installed** on the unit or the PC:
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
     Nothing Phase 2 runs anywhere until the go-ahead.
4. Companion redesign + Phase 3 + final logo are built/prepared
   on the VM only and **not installed** on the unit or the PC
   (install deferred 13 Dec 2026 until Kramer says go; card
   package `wingman-qol-card.zip` is ready on the VM):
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
   - Phase 3 model/service/companion/MCP (81 tools total):
     F04 Track View selection/loop/fades, F05 rec
     quantize/humanize (deterministic seed)/spread, F17
     sequences/song, F18 per-sequence mutes, F19 global
     metronome (kick odd / snare even, count-in 1/2 bars,
     monitor-only click kept out of recordings), F23 erasing
     automation. Sidecar persistence included.
   - Stock-facing changes stay `applied: false` with unpinned
     reasons until hardware evidence pins the hooks.
5. Stock-facing features stay off until pinned on real hardware.
   Unknown firmware build = mod off, stock runs. By design.
6. Nothing is flashed. Card out = stock. "No" at boot = stock.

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
