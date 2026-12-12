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
UNIT_URL=http://wingman.local WINGMAN_TOKEN=<unit-token> MCP_TOKEN=<mcp-token> node index.mjs --http
```

Environment:

- `MOCK=1` — force mock state (also the default when `UNIT_URL` is unset)
- `UNIT_URL` — unit base URL, e.g. `http://wingman.local`
- `WINGMAN_TOKEN` — Bearer token for the unit API
- `MCP_TOKEN` — Bearer token clients must send to the HTTP endpoint
- `MCP_HTTP_PORT` — HTTP port, default `47822`

## Connect Muse (example)

Stdio, mock mode — adjust the path to where this folder lives on your
computer. No real tokens in this example; keep yours out of shared files.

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
  "UNIT_URL": "http://wingman.local",
  "WINGMAN_TOKEN": "<unit-token>"
}
```

HTTP mode: start the server with `--http`, then point the client at
`http://127.0.0.1:47822/mcp` with header
`Authorization: Bearer <mcp-token>`.

## Test

```sh
npm run test:mcp   # from companion/
```

Covers `tools/list` (exact v1 list), `get_state`, `trigger_pad`,
`set_bpm`, destructive-call refusal, the routing loopback guard, jobs,
and HTTP token auth — all against mock state.
