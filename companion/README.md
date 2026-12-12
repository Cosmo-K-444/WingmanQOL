# WingmanQOL Companion

Phase 2 companion for the WingmanQOL mod for the Akai MPC Sample.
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
slices and a model tuner/key reading, so every Phase 2 panel works.

Production build and preview:

```sh
npm run build
npm run preview   # usually http://localhost:4173/
```

## What's in the UI

- Top transport bar
  - Play / stop, BPM, sequence select.
  - Metronome on/off, click volume, count-in (off / 1 / 2 bars).
  - Connection status, unit URL, mock switch.
  - Panel toggles for Browser, Mixer, and the bottom panels.
  - Applied/model-only banner under the transport (see above).
- Left browser panel
  - File tree, sample upload (mock uploads land in `/Samples`).
  - The Choose-file control is constrained to the panel width and
    wraps on phone widths instead of overlapping.
- Centre
  - Timeline canvas: track rows, bar ruler, real notes from state,
    animated playhead. Click a row to select, click the grid to seek.
  - **Tracks (F01/F02)** — exploded list of all 16 tracks (more after
    duplicating) with per-track volume, mute and solo; prev/next and
    dropdown switching. The selected track expands into pad note
    lanes: drag notes to move them between steps/pads (or tap a note,
    then tap its destination, for touch), plus rename, duplicate
    (inserts a new track after the source) and clear-track buttons.
  - **Step Edit (F03)** — 16 pads × steps grid for the selected
    track, with piano-roll folding (only pad rows with notes, with a
    toggle for all 16), pencil mode (click adds/removes a note;
    pencil off auditions the pad), sequence-bars and steps-shown
    selectors, and a zoom control. New notes preview with a browser
    tone placeholder.
  - 16-pad grid. Clicking a pad triggers it; in mock mode you hear a
    simple browser preview sound, and the metronome previews as kick
    on odd beats, snare on even beats.
  - **Sample (F09)** — per-pad sample page: trim start/end sliders
    with a trim-region bar, loop / reverse / normalize toggles, gain,
    tune (semitones + cents) and pad volume.
  - **Chop (F10)** — source pad, sensitivity and minimum-slice
    controls, Detect slices, slice map and list with per-slice
    audition, start nudge (±1/±10 ms), pad assignment and
    auto-assign from a chosen pad. Audition is a labelled WebAudio
    click/tone placeholder, not the sample audio.
  - **Tuner / Key (F13)** — note, cents meter, frequency, key/scale
    and confidence from state, labelled by source: model placeholder,
    browser microphone (optional; measured locally, nothing sent to
    the unit), or unit-reported. Includes estimate-key-from-track-
    notes (model), a reference tone, and manual key setting.
- Right inspector / mixer
  - Selected track volume, pan, mute, solo; all-track volume strips;
    selected pad volume and sample summary.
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
  dividers. On a phone everything stacks into one column, track rows
  wrap their volume slider underneath, and step/note grids scroll
  horizontally inside their panels.

## Connecting to a unit

Just open `http://192.168.155.1:7411/` — the companion is served by
the unit and connects automatically, nothing to enter. (Unit URL in
the transport bar can be changed for other setups.) The app then:

- `GET /api/state` — initial snapshot, no auth. Phase 1 and Phase 2
  snapshots are both accepted and normalised to the Phase 2 shape:
  16+ tracks with `notes[]`, 16 pads with sample trim
  (`sampleState` frames ⇄ normalised trim), chop slices and
  tuner/key. Fields a snapshot omits keep local model values.
- `WS /api/events` — pushed state updates, merged the same way.
- `POST /api/command` — `{ "command": ..., "type": ... }`. Phase 2
  commands include `rename_track`, `duplicate_track`, `clear_track`
  (confirm), `add_note` / `remove_note` / `move_note`,
  `set_sequence_bars`, `set_sample_trim` / `set_sample_loop` /
  `set_sample_reverse` / `set_sample_normalize` / `set_sample_gain` /
  `set_sample_tune`, `chop_analyze`, `chop_assign` (confirm) and
  `nudge_slice`. Responses carry `ok`, `applied`, `modelUpdated`,
  `reason`/`error`/`warning`, optional `result`, and the full state;
  a JSON 400 is shown in the banner, not swallowed.
- Chop Detect, when connected, downloads the source sample
  (`GET /api/files/download?path=`), decodes it in the browser and
  sends mono samples to `chop_analyze` for measured slices. If the
  sample cannot be fetched or decoded, it still sends the command
  and shows clearly-labelled model slices.
- `GET /api/files?path=`, `POST /api/upload?path=` — file transfer.
- `GET /api/screenshot` — screen mirror frame.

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

## Phase 2 limits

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
- Screen mirror is a refreshable frame, not a video stream, until the
  unit-side frame rate is proven on hardware.
- The Audinaut helper installer link is a placeholder until the first
  signed helper build; the helper health endpoint and pairing flow are
  UI-side contracts for that build.
- The MCP server is a dependency-free JSON-RPC implementation of the
  MCP tool surface (`initialize`, `tools/list`, `tools/call`) over
  stdio and HTTP, rather than an SDK build, so it runs offline with
  plain Node.
