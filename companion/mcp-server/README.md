# WingmanQOL MCP server

Companion-only MCP server for WingmanQOL (Phase 1 + 2 + 3 tools).
It lets an MCP client
(such as Muse) read and control the unit through the companion, over the
trusted network-over-USB link.

- Plain Node 18+, no dependencies.
- Minimal MCP JSON-RPC: `initialize`, `ping`, `tools/list`, `tools/call`.
- Transports: stdio (default) and HTTP `POST /mcp`.
- 83 tools: 34 v1 tools (state, transport, pads, mixer, metronome,
  files, projects, routing, background jobs), 18 Phase 2 tools,
  and 29 Phase 3 / page-sync tools (below).
- Permanent PC install package (prepared, not installed):
  `tools/mcp-pc/` in the repo — guided installer, no silent install.
  The card package also serves it from the unit at
  `/api/mcp-pc/wingman-mcp-pc.zip`; the companion Settings page
  links the download and shows a copy-paste client config.
  - If the PC has no Node 18+ (PATH or portable copy), the
    installer offers a guided choice: download the official
    Node LTS portable zip from nodejs.org into
    `%LOCALAPPDATA%\WingmanQOL\node` (URL shown, typed
    confirmation, SHA256-verified), open the official download
    page and stop, or abort. With a portable copy, the written
    client config's `command` is that `node.exe` full path
    instead of plain `node`.

## Safety rules

- Destructive calls need `confirm: true`, refused before any
  unit traffic, in both modes:
  - `load_project`, `save_project`, `assign_sample_to_pad`
  - `upload_sample` when it would overwrite an existing file
  - Phase 2: `duplicate_track`, `clear_track`, `delete_note`,
    `clear_notes`, `chop_sample`, `apply_sample_trim`
  - Phase 3: `apply_selection_fades`, `quantize_notes`,
    `humanize_notes`, `spread_notes`, `delete_sequence`,
    `clear_song`, `erase_automation`, `clear_automation`
- Routing refuses both-ways / loopback combinations, with an explanation,
  because they can feed the output back into the input.
- Pad and parameter calls are rate-limited. `stop` is always allowed.
- Every write returns the resulting state, so the caller can verify.

## Phase 2 tools

1. Tracks: `rename_track`, `set_track_pan`,
   `duplicate_track` (confirm), `clear_track` (confirm).
2. Notes: `get_notes`, `add_note`, `delete_note` (confirm),
   `clear_notes` (confirm).
3. Chop: `get_chops`, `chop_sample` (confirm; replaces the
   chop map), `set_chop_point`.
4. Tuner: `get_tuner`, `set_tuner_reference` (400-480 Hz).
5. Key: `get_key`, `set_key` (root + scale, optional lock).
6. Sample trim: `get_sample_trim`, `set_sample_trim`
   (metadata only), `apply_sample_trim` (confirm; trims the
   sample itself).

## Phase 3 + page-sync tools

1. Page: `get_page`, `set_companion_page`, `set_mpc_page`
   (sidebar pages; unit-screen sync `applied: false` until pinned).
2. F04 Track View: `get_track_view`, `set_track_selection`,
   `set_selection_loop`, `apply_selection_fades` (confirm).
3. F05: `set_rec_quantize`, `quantize_notes` (confirm),
   `humanize_notes` (confirm, deterministic seed),
   `spread_notes` (confirm).
4. F17 sequences/song: `create_sequence`, `rename_sequence`,
   `duplicate_sequence`, `delete_sequence` (confirm),
   `set_song_chain`, `add_song_step`, `remove_song_step`,
   `move_song_step`, `clear_song` (confirm), `play_song`.
   `get_sequences` returns sequences + song + current.
5. F18 mutes: `get_mutes`, `set_mutes`, `clear_mutes`
   (stored per sequence, recalled on `select_sequence`).
6. F19 metronome: `get_metronome_schedule` (count-in first,
   kick odd beats, snare even, monitor-only click kept out of
   recordings); `set_metronome` also takes `global` and
   per-source toggles.
7. F23 automation: `get_automation`, `add_automation_point`,
   `erase_automation` (confirm), `clear_automation` (confirm).

Mapping to the unit: in unit mode each Phase 2/3 tool posts a
same-named service command to `POST /api/command`
(`{"command": "<tool>", ...}`) and returns the full service
envelope — `ok`, `applied`, `modelUpdated`, `reason`, `state` —
so a model-only change (`applied: false`) is never presented
as applied on the unit. Until a Phase 2/3 service is installed
on the unit (separate go-ahead; built on the VM only), the unit
refuses these as unknown commands and the MCP server surfaces
that error instead of faking success. Mock mode exercises all
of them against in-memory state.

## Run it

Mock mode (no unit needed, in-memory state):

```sh
MOCK=1 node index.mjs            # stdio
MOCK=1 node index.mjs --http     # http://127.0.0.1:47822/mcp
```

Against a real unit:

```sh
UNIT_URL=http://192.168.155.1:7411 node index.mjs --http
```

Environment:

- `MOCK=1` — force mock state (also the default when `UNIT_URL` is unset)
- `UNIT_URL` — unit base URL, e.g. `http://192.168.155.1:7411`
  - `192.168.155.1` is the USB-network fallback IP and the
    reliable address. `wingman.local` (mDNS) is planned / in
    the service-side code path but untested on the unit;
    use `http://wingman.local:7411` only once mDNS is proven
    on hardware, and fall back to the IP if it does not resolve.
- No auth anywhere: the unit API is reachable only via the USB
  network link, and the MCP HTTP endpoint binds 127.0.0.1 only.
  Anyone with USB access to the unit can use the unit API.
- `MCP_HTTP_PORT` — HTTP port, default `47822`

## Connect Muse (example)

Stdio, mock mode — adjust the path to where this folder lives on your
computer.

```json
{
  "mcpServers": {
    "wingman-qol": {
      "command": "node",
      "args": ["/path/to/wingman-qol/companion/mcp-server/index.mjs"],
      "env": { "MOCK": "1" }
    }
  }
}
```

Against a unit, replace the env with:

```json
"env": {
  "UNIT_URL": "http://192.168.155.1:7411"
}
```

HTTP mode: start the server with `--http`, then point the client at
`http://127.0.0.1:47822/mcp`. No auth header needed.

## Test

```sh
npm run test:mcp   # from companion/
```

Covers `tools/list` (exact v1 + Phase 2 + Phase 3 + MIDI list, 83
tools), `get_state`, `trigger_pad`, `set_bpm`, destructive-call
refusal (including Phase 2/3 confirm gates), the routing
loopback guard, jobs, all Phase 2 tool groups, Phase 3 page
sync / F04 / F05 / F17 / F18 / F19 / F23, and the HTTP
transport — all against mock state.
