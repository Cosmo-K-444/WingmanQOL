# WingmanQOL companion protocol

On-unit HTTP/WebSocket service, Phase 1 skeleton.
Shared by the mod service and the companion app.

## Transport

- Network over USB: CDC NCM/ECM (Mac, Linux), RNDIS (Windows).
  - See `shared/usb-gadget.md`.
- Address: `wingman.local` by mDNS, fallback `192.168.155.1`.
  - Both are config values on the card, not constants.
- Port: 7411 by default, `service.port` in settings.
- Auth: `Authorization: Bearer <token>` on every `/api` route.
  - Token lives in `WingmanQOL/token.txt` on the card.
  - Compared in constant time. No token file = no service.
  - WebSocket may pass `?token=` instead, because browser
    WebSocket clients cannot always set headers.
- Wrong or missing token: `401 {"ok":false,"error":"unauthorized"}`.

## State

`GET /api/state` returns the state snapshot.
`WS /api/events` pushes `{"type":"state","state":{...}}` on connect
and after every command.

```json
{
  "unit": {"firmware": "1.4.0.8", "modVersion": "0.1.0-phase0-1",
           "connected": true},
  "transport": {"playing": false, "bpm": 120, "sequence": 1},
  "tracks": [{"id": 1, "name": "Track 1", "volume": 0.8, "pan": 0,
              "mute": false, "solo": false}],
  "pads": [{"id": 1, "name": "Pad 1", "volume": 0.8}],
  "metronome": {"on": false, "volume": 0.5, "countInBars": 1},
  "routing": {"direction": "unit-to-computer", "channels": 2,
              "buffer": 256, "preset": "default",
              "loopbackGuard": true},
  "jobs": []
}
```

Extra fields may appear (`selection`, `knobFx`, `mod`).
Clients must ignore fields they do not know.
`mod.features` reports each stock-facing feature as
`{"enabled": bool, "reason": string}` — fail-closed status,
so the companion can show why a control is inert.

## Commands

`POST /api/command` with a JSON body:

```json
{"command": "set_bpm", "bpm": 128}
```

Response:

```json
{"ok": true, "command": "set_bpm", "applied": false,
 "modelUpdated": true, "reason": "stock dispatch pending: ...",
 "state": { "...": "full state after the command" }}
```

- `applied: true` means the change reached the unit.
- `applied: false` with `modelUpdated: true` means the service
  model changed but stock dispatch is still pending hook evidence.
  - This is the Phase 0/1 skeleton state for stock-facing commands.
  - Clients must not present model-only changes as unit changes.
- Every write returns the resulting state, so callers verify
  instead of assuming.
- Destructive commands require `"confirm": true` in the body.
  Without it: `400` and nothing changes.

| Command | Fields | Confirm |
| --- | --- | --- |
| `play` | — | no |
| `stop` | — | no |
| `trigger_pad` | `pad` 1–16 | no |
| `set_bpm` | `bpm` 20–300 | no |
| `select_sequence` | `sequence` 1–128 | no |
| `select_track` | `track` 1–16 | no |
| `select_pad` | `pad` 1–16 | no |
| `set_parameter` | `name`, `value` | no |
| `set_track_volume` | `track`, `volume` 0–1 | no |
| `set_pad_volume` | `pad`, `volume` 0–1 | no |
| `set_mute` | `track`, `mute` | no |
| `set_solo` | `track`, `solo` | no |
| `set_knob_fx` | `fx` object, or `name` + `value` | no |
| `set_metronome` | `on`, `volume`, `countInBars` 0–2 | no |
| `set_routing` | `routing` object, loopback guard enforced | no |
| `assign_sample_to_pad` | `pad`, `sample` path | yes |
| `load_project` | `path` | yes |
| `save_project` | `path` | yes |

Special case: `set_parameter` with `name: "overlay.badge"` and a
boolean value is the harmless mod-side toggle. It applies for real
(`applied: true`) because it needs no stock hook.

Rate guidance for clients: pad and parameter spam should be
throttled client-side; `stop` is always allowed.

## Files

- `GET /api/files?path=<relative>` — list a folder on the card.
  - Response: `{"path": "...", "entries": [{"name", "directory",
    "size"}]}`.
  - Reads are confined to the card root.
- `GET /api/files/download?path=<relative>` — raw bytes.
- `POST /api/files/upload?path=<relative>` — raw body bytes.
  - Writes are confined to `WingmanQOL/` and `*.wmqol` sidecars.
  - Anything else: `403`, nothing written.
  - Overwriting snapshots the old file first
    (`WingmanQOL/snapshots/`); if the snapshot fails, the
    upload is aborted.
- Path traversal (`..`, absolute paths, symlink escapes) is
  refused on every route.

## Screenshot

`GET /api/screenshot` returns a placeholder frame until the
framebuffer source is pinned with hardware evidence:

- Header `X-Wingman-Placeholder: true`.
- Body is a labelled placeholder image, never unit pixels.
- Clients must show it as a placeholder, not as the screen.

## Events

`WS /api/events` — WebSocket upgrade, token as header or `?token=`.

- Server pushes state events as above.
- Client pings are answered with pongs.
- No client-to-server commands over the socket in v1;
  use `POST /api/command`.
