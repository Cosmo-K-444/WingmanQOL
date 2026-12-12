# WingmanQOL

A quality-of-life mod plus DAW-like companion app for the Akai MPC Sample.
Stock workflow stays in charge; WingmanQOL rides alongside it.

- Firmware target: **1.4.0.8**
- Project sidecar extension: `.wmqol`
- Companion transport: network-over-USB at `192.168.155.1:7411`, no auth
  (USB link only; anyone with USB access to the unit can use the API)
- MCP server in the companion, high priority from Phase 1

## Status: Phase 0 + 1 skeleton

1. Phase 0 foundations and safety: supervisor, settings, sidecar,
   safety net, fail-closed mod library skeleton.
2. Phase 1 companion link + MCP: on-unit HTTP/WebSocket service,
   React companion with mock mode, MCP server with 34 v1 tools.
3. Stock-facing features stay off until pinned on real hardware.
   Unknown firmware build = mod off, stock runs. By design.
4. Nothing is flashed. Card out = stock. "No" at boot = stock.

## Layout

1. `mod/` — on-unit mod library (C++17) and supervisor scripts.
2. `companion/` — React + Vite + TypeScript + Zustand companion,
   plus the MCP server in `companion/mcp-server/`.
3. `shared/` — protocol and USB gadget design shared by both sides.
4. `tools/` — build and card packaging scripts.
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
