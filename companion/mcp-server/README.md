# WingmanQOL MCP server

Companion-only MCP server for WingmanQOL Phase 1. It lets an MCP client
(such as Muse) read and control the unit through the companion, over the
trusted network-over-USB link.

- Plain Node 18+, no dependencies.
- Minimal MCP JSON-RPC: `initialize`, `ping`, `tools/list`, `tools/call`.
- Transports: stdio (default) and HTTP `POST /mcp`.
- 34 v1 tools: state, transport, pads, mixer, metronome, files, projects,
  routing, and background jobs.

## Safety rules

- Destructive calls need `confirm: true`:
  - `load_project`
  - `save_project`
  - `upload_sample` when it would overwrite an existing file
- Routing refuses both-ways / loopback combinations, with an explanation,
  because they can feed the output back into the input.
- Pad and parameter calls are rate-limited. `stop` is always allowed.
- Every write returns the resulting state, so the caller can verify.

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

Covers `tools/list` (exact v1 list), `get_state`, `trigger_pad`,
`set_bpm`, destructive-call refusal, the routing loopback guard, jobs,
and the HTTP transport — all against mock state.
