# WingmanQOL Companion

Phase 1 companion for the WingmanQOL mod for the Akai MPC Sample.
A DAW-like web app plus an MCP server, so the unit gets a big-screen
editor and Muse can control it through the companion.

- React + Vite + TypeScript + Zustand.
- Responsive, dockable panels. No fixed layout positions.
  - Windows first, then Mac, then phone browser (stacked layout).
- Served from the unit, reached over network-over-USB at
  `http://192.168.155.1:7411/`. It connects automatically on open.
- No auth: reachable only via the USB network link; anyone with USB
  access to the unit can use the API.
- If no unit is reachable, the app falls back to mock mode
  (simulated state), so the whole UI can be tried anywhere.

## Open the mock preview

```sh
cd companion
npm install
npm run dev
```

Then open the printed URL (usually `http://localhost:5173/`).
No unit or account is needed — mock mode loads if no unit answers.

Production build and preview:

```sh
npm run build
npm run preview   # usually http://localhost:4173/
```

## What's in the UI

- Top transport bar
  - Play / stop, BPM, sequence select.
  - Metronome on/off, click volume, count-in (off / 1 / 2 bars).
  - Connection and MCP status, unit URL, mock switch.
  - Panel toggles for Browser, Mixer, and the bottom panels.
- Left browser panel
  - File tree, sample upload (mock uploads land in `/Samples`).
- Centre
  - Timeline canvas: track rows, bar ruler, placeholder clips,
    animated playhead. Click a row to select, click the grid to seek.
  - 16-pad grid. Clicking a pad triggers it; in mock mode you hear a
    simple browser preview sound, and the metronome previews as kick
    on odd beats, snare on even beats.
- Right inspector / mixer
  - Selected track volume, pan, mute, solo; all-track volume strips;
    selected pad volume.
- Bottom tabs
  - **Screen Mirror** — unit screenshot plus remote tap buttons.
    Mock mode shows a placeholder screen.
  - **Audinaut Routing** — control panel only. The audio engine stays
    in a native helper on the computer. The panel checks for the
    helper, explains the installer download if it is missing (you run
    the installer and approve the system prompt yourself — nothing is
    installed silently), takes a one-time pairing code, and only then
    unlocks direction, buffer, and preset controls. Both-ways routing
    is refused because it can feed back.
  - **MCP** — tool list, status, and a copyable endpoint.
- Panels collapse from the transport bar and resize by dragging the
  dividers. On a phone everything stacks into one column.

## Connecting to a unit

Just open `http://192.168.155.1:7411/` — the companion is served by
the unit and connects automatically, nothing to enter. (Unit URL in
the transport bar can be changed for other setups.) The app then:

- `GET /api/state` — initial snapshot, no auth.
- `WS /api/events` — pushed state updates.
- `POST /api/command` — `{ "type": ... }` for play, pads, mixer, etc.
- `GET /api/files?path=`, `POST /api/upload?path=`,
  `GET /api/download?path=` — file transfer.
- `GET /api/screenshot` — screen mirror frame.

If the connection fails, the app stays in mock mode and says why.

## MCP server

In `mcp-server/` — see its README for run modes, safety rules, and a
Muse connection example. Quick check:

```sh
npm run test:mcp
```

## Phase 1 limits

- Timeline clips are placeholders derived from track ids; real note
  data arrives with the step/track phases.
- Screen mirror is a refreshable frame, not a video stream, until the
  unit-side frame rate is proven on hardware.
- The Audinaut helper installer link is a placeholder until the first
  signed helper build; the helper health endpoint and pairing flow are
  UI-side contracts for that build.
- The MCP server is a dependency-free JSON-RPC implementation of the
  MCP tool surface (`initialize`, `tools/list`, `tools/call`) over
  stdio and HTTP, rather than an SDK build, so it runs offline with
  plain Node.
