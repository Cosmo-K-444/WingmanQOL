# WingmanQOL Companion

Phase 3 companion (sidebar redesign) for the WingmanQOL mod for the Akai MPC Sample.
A DAW-like web app plus an MCP server, so the unit gets a big-screen
editor and Muse can control it through the companion.

- React + Vite + TypeScript + Zustand.
- Sidebar pages + main page area + contextual right inspector.
  - Windows first, then Mac, then phone browser (sidebar collapses
    to a horizontal page strip, inspector stacks underneath).
- Knobs everywhere, no sliders: own arc+pointer component,
  45px standard / 35px small, mouse wheel, Shift-fine, vertical
  drag, double-click reset, keyboard arrows, bipolar pan/tune.
- Served from the unit over HTTPS at
  `https://192.168.155.1:7443/` (0.3.35 removed HTTP 7411; the unit
  binds HTTPS only). It connects automatically on open.
- No auth: reachable only via the USB network link; anyone with USB
  access to the unit can use the API.
- If no unit is reachable, the app falls back to mock mode
  (simulated state), so the whole UI can be tried anywhere.
- **Honest applied status:** every command shows a banner with the
  service's verdict. `applied: false` means the change is in the
  companion/service model only and was **not** applied to the unit;
  the banner gives the reason (mock mode, unpinned stock hook,
  rejection, or network failure). Model-only changes are never
  presented as unit changes.

## Open the mock preview

```sh
cd companion
npm install
npm run dev
```

Then open the printed URL (usually `http://localhost:5173/`).
No unit or account is needed — mock mode loads if no unit answers.
Mock state includes 16 tracks with notes, pad sample trim, chop
slices, sequences/song, automation and a model tuner/key reading,
so every page works.

Production build and preview:

```sh
npm run build
npm run preview   # usually http://localhost:4173/
```

## What's in the UI

- Slim transport bar
  - Play / stop, BPM knob, sequence select, metronome toggle.
  - Connection badge, page-sync applied badge, status line.
  - Applied/model-only banner under the transport (see above).
- Left sidebar pages (shared page state with the unit model)
  - Tracks, Step Edit, Sample, Chop, Mixer, Browser, Tuner/Key,
    Metronome, Routing, Mirror, Settings.
  - Selecting a page updates the shared model
    (`set_companion_page`); the unit screen following stays
    `applied: false` until the page hooks are pinned. A dot marks
    the unit's page (`mpcPage`) when it differs.
  - Phone: the sidebar becomes a horizontal page strip.
- Right inspector, contextual to the page
  - Track pages: selected track volume/pan knobs, mute/solo.
  - Pad pages: selected pad volume and sample summary.
  - Metronome/Settings/other pages: matching summary.
  - Always shows companion page, unit page and sync status.
- Pages
  - **Tracks** — timeline canvas, exploded 16-track list with
    small volume knobs, note lanes (drag or tap-to-move),
    Track View selection/loop/fades (F04), sequences/song/mutes
    (F17/F18), 16-pad grid.
  - **Step Edit** — pads × steps grid, folding, pencil, zoom
    knob; selection/loop/fades; rec quantize / humanize
    (deterministic seed) / spread (F05); automation add/erase
    (F23).
  - **Sample (F09)** — trim/gain/tune knobs (bipolar tune),
    loop/reverse/normalize, pad grid.
  - **Chop (F10)** — sensitivity/min-slice knobs, Detect,
    slice map/list, audition placeholder, nudge, assign.
  - **Mixer** — one strip per track, small volume + bipolar
    pan knobs, mute/solo.
  - **Browser** — file tree, sample upload (Choose-file control
    constrained to panel width, wraps on phones).
  - **Tuner/Key (F13)** — note/cents/key labelled by source
    (model placeholder, browser mic, unit-reported).
  - **Metronome (F19)** — global click whenever playback is
    triggered (pads/sequence/song toggles), count-in 1/2 bars,
    click-volume knob, kick-odd/snare-even schedule preview.
    Monitor-only: the click stays out of recordings.
  - **Routing** — routing control panel; engine stays in a
    native helper on the computer, guided install + pairing,
    both-ways routing refused (feedback).
  - **Mirror** — live screen mirror with automatic login: the
    unit service reads the Remote Screen credential from the
    stock settings file in memory only (never stored, logged, or
    sent to the browser), logs in to Akai Remote Screen on the
    unit itself, and relays compact binary tile updates to the
    canvas. No password is typed. View-only; the upstream
    connection opens only while a mirror page is polling and
    closes when polling stops. Labelled placeholder until the
    first real frame; live pixels hardware verify pending.
    Protocol facts follow the MIT-licensed SampleScope protocol
    documentation (bmarcinb/SampleScope); independent
    implementation. Deviation from the Reference-mod method: Reference-mod
    captures the framebuffer and needs no Akai password, while
    this route depends on Akai Dev Enhancements, Remote Screen
    being on, firmware 1.4.0.8, and the stock settings key.
    Plus remote tap buttons.
  - **Settings** — unit connection, page-sync status, and MCP:
    explanation, live connection-status check (local MCP HTTP
    probe + unit `/api/mcp/status`; stdio clients are honestly
    reported as not visible), installer zip download served by
    the unit, copy-paste client config with the unit address,
    full tool list.

## Connecting to a unit

Just open `https://192.168.155.1:7443/` — the companion is served by
the unit and connects automatically, nothing to enter. (Unit URL in
the transport bar can be changed for other setups.) The app then:

- `GET /api/state` — initial snapshot, no auth. Phase 1, Phase 2
  and Phase 3 snapshots are accepted and normalised to the full
  shape (page state, sequences/song, track view, quantize,
  automation included):
  16+ tracks with `notes[]`, 16 pads with sample trim
  (`sampleState` frames ⇄ normalised trim), chop slices and
  tuner/key. Fields a snapshot omits keep local model values.
- `WS /api/events` — pushed state updates, merged the same way.
- `POST /api/command` — `{ "command": ..., "type": ... }`. Commands
  include the Phase 2 set (track ops, notes, sample, chop) plus
  Phase 3/page commands: `set_companion_page` / `set_mpc_page`,
  `set_track_selection`, `set_selection_loop`,
  `apply_selection_fades` (confirm), `set_rec_quantize`,
  `quantize_notes` / `humanize_notes` / `spread_notes` (confirm),
  sequence/song commands, `set_mutes`, `get_metronome_schedule`,
  automation add/erase (erase confirm). Responses carry `ok`, `applied`, `modelUpdated`,
  `reason`/`error`/`warning`, optional `result`, and the full state;
  a JSON 400 is shown in the banner, not swallowed.
- Chop Detect, when connected, downloads the source sample
  (`GET /api/files/download?path=`), decodes it in the browser and
  sends mono samples to `chop_analyze` for measured slices. If the
  sample cannot be fetched or decoded, it still sends the command
  and shows clearly-labelled model slices.
- `GET /api/files?path=`, `POST /api/upload?path=` — file transfer.
- `GET /api/mirror/status` — auto-login mirror status (never
  opens the upstream connection by itself).
- `GET /api/mirror/frame?viewer=<id>&since=<generation>` —
  compact binary relay batch (full frame or changed tiles,
  BGRA); polling is the viewer lease.
- `GET /api/screenshot` — labelled placeholder SVG only; the
  live mirror is the binary tile relay above.

If the connection fails, the app stays in mock mode and says why.
Mock data is never presented as unit state: on first connect the
mock model is replaced by the unit snapshot (with defaults for
fields the service does not report yet).

## MCP server

In `mcp-server/` — see its README for run modes, safety rules, and a
Muse connection example. Quick check:

```sh
npm run test:mcp
```

## Limits (Phase 2 + Phase 3)

- Stock-facing commands are model-only (`applied: false`) until the
  matching stock hooks are pinned with hardware evidence; the banner
  states the per-feature reason from the service.
- Slice audition and pencil note preview are WebAudio placeholders,
  not sample playback. Tuner/key values are model placeholders unless
  the optional browser microphone is running or the unit reports
  them; key estimation from track notes is a local model.
- Chop settings (sensitivity, minimum slice, source pad) and
  tuner/key readings are companion-side; unassigning a slice and
  nudging an unassigned slice are local-model only and the banner
  says so.
- Screen mirror relays changed tiles as compact binary batches
  (no per-frame PNG re-encode); picture rate, unit CPU, viewer
  coexistence, and audio stability still need hardware proof.
- The Audinaut helper installer link is a placeholder until the first
  signed helper build; the helper health endpoint and pairing flow are
  UI-side contracts for that build.
- Page sync, Phase 3 features and the audible metronome click are
  model-only until their unit hooks are pinned; schedules and
  page state are real model data, not unit behaviour yet.
- The MCP server is a dependency-free JSON-RPC implementation of the
  MCP tool surface (`initialize`, `tools/list`, `tools/call`) over
  stdio and HTTP, rather than an SDK build, so it runs offline with
  plain Node.
