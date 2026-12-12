# WingmanQOL MCP server

Companion-only MCP server for WingmanQOL (Phase 1 + Phase 2 tools).
It lets an MCP client
(such as Muse) read and control the unit through the companion, over the
trusted network-over-USB link.

- Plain Node 18+, no dependencies.
- Minimal MCP JSON-RPC: `initialize`, `ping`, `tools/list`, `tools/call`.
- Transports: stdio (default) and HTTP `POST /mcp`.
- 52 tools: 34 v1 tools (state, transport, pads, mixer, metronome,
  files, projects, routing, background jobs) plus 18 Phase 2 tools
  (below).
- Permanent PC install package (prepared, not installed):
  `tools/mcp-pc/` in the repo — guided installer, no silent install.

## Safety rules

- Destructive calls need `confirm: true`, refused before any
  unit traffic, in both modes:
  - `load_project`, `save_project`, `assign_sample_to_pad`
  - `upload_sample` when it would overwrite an existing file
  - Phase 2: `duplicate_track`, `clear_track`, `delete_note`,
    `clear_notes`, `chop_sample`, `apply_sample_trim`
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

Mapping to the unit: in unit mode each Phase 2 tool posts a
same-named service command to `POST /api/command`
(`{"command": "<tool>", ...}`) and returns the full service
envelope — `ok`, `applied`, `modelUpdated`, `reason`, `state` —
so a model-only change (`applied: false`) is never presented
as applied on the unit. Until a Phase 2 service is installed
on the unit (separate go-ahead; Phase 2 is built on the VM
only), the unit refuses these as unknown commands and the MCP
server surfaces that error instead of faking success. Mock
mode exercises all 18 against in-memory state.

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

Covers `tools/list` (exact v1 + Phase 2 list, 52 tools),
`get_state`, `trigger_pad`, `set_bpm`, destructive-call refusal
(including every Phase 2 confirm gate), the routing loopback
guard, jobs, all Phase 2 tool groups, and the HTTP transport —
all against mock state.
