# WingmanQOL companion protocol

On-unit HTTP/WebSocket service, Phase 1 skeleton + Phase 2 model/DSP
+ companion redesign page state + Phase 3 model.
Shared by the mod service and the companion app.

Phase 2 is a testable model + pure DSP only:

- Exploded 16-track model, track ops, step/piano-roll notes,
  per-pad sample settings, chop assign/nudge, tuner/key analysis,
  `.wmqol` sidecar persistence, multi-track stock-save warning.
- Stock dispatch is still unpinned: stock-facing commands return
  `applied: false` with a precise per-feature reason (below).
  No stock addresses are fabricated anywhere.
- mDNS is a pure packet builder/parser only, **untested on unit**;
  no socket responder runs yet.
- Phase 3 is a model only, same rule: F04 Track View
  selection/loop/fades, F05 rec quantize/humanize/spread, F17
  sequences/song, F18 per-sequence mutes, F19 global metronome
  schedule, F23 automation erase, plus shared page state.
  Stock-facing commands return `applied: false` with precise
  per-feature unpinned reasons.

## Transport

- Network over USB: CDC NCM/ECM (Mac, Linux), RNDIS (Windows).
  - See `shared/usb-gadget.md`.
- Address: `wingman.local` by mDNS, fallback `192.168.155.1`.
  - Both are config values on the card, not constants.
  - The mDNS A-record response builder/parser exists in the mod
    core (`buildMdnsResponse` / `parseMdnsResponse`), labelled
    untested on unit; state reports it under `mod.mdns`.
- Transport: HTTPS only, 7443 by default (`service.https_port` in
  settings). 0.3.35 removed HTTP 7411 completely; the service binds
  no port when HTTPS is unavailable (no fallback).
- Auth: none. The service is reachable only via the USB network
  link (192.168.155.1); anyone with USB access to the unit can
  use the API. Path guards and destructive-confirm gates remain.

## State

`GET /api/state` returns the state snapshot.
`WS /api/events` — WebSocket upgrade, no auth.
and after every command.

```json
{
  "unit": {"firmware": "1.4.0.8", "modVersion": "0.1.0-phase0-1",
           "connected": true},
  "transport": {"playing": false, "bpm": 120, "sequence": 1, "bars": 4},
  "sequence": {"id": 1, "bars": 4, "stepsPerBar": 16,
               "ticksPerQuarter": 96, "ticksPerStep": 24,
               "totalSteps": 64, "totalTicks": 1536},
  "tracks": [{
    "id": 1, "index": 0, "name": "Track 1", "volume": 0.8, "pan": 0,
    "mute": false, "solo": false, "color": "#e74c3c", "sample": "",
    "hasSample": false, "noteCount": 1,
    "notes": [{"id": 1, "pad": 1, "step": 0, "startTick": 0,
               "lengthTicks": 24, "velocity": 100}]
  }],
  "pads": [{
    "id": 1, "name": "Pad 1", "volume": 0.8, "color": "#e74c3c",
    "sample": "kick.wav",
    "sampleState": {"path": "kick.wav", "hasSample": true,
                    "start": 0, "end": 0, "loop": false,
                    "reverse": false, "normalize": false,
                    "gainDb": 0, "tuneSemitones": 0,
                    "sliceIndex": -1, "peak": 0, "rms": 0}
  }],
  "pianoRoll": {"sequence": 1, "bars": 4, "stepsPerBar": 16,
                "ticksPerQuarter": 96, "ticksPerStep": 24,
                "totalSteps": 64, "totalTicks": 1536,
                "tracks": [{"trackId": 1, "name": "Track 1",
                            "color": "#e74c3c", "notes": ["..."]}]},
  "metronome": {"on": false, "volume": 0.5, "countInBars": 1,
                "global": true,
                "sources": {"pads": true, "sequence": true, "song": true},
                "oddBeatSound": "kick", "evenBeatSound": "snare",
                "routing": "monitor-only",
                "excludeFromRecordings": true},
  "companionPage": "tracks", "mpcPage": "tracks",
  "page": {"companionPage": "tracks", "mpcPage": "tracks",
           "pages": [{"id": "tracks", "label": "Tracks"}, "..."],
           "syncApplied": false, "syncReason": "..."},
  "sequences": [{"id": 1, "name": "Sequence 1", "bars": 4,
                 "current": true, "mutes": {"1": false}}],
  "song": {"steps": [{"id": 1, "sequence": 1, "repeats": 2}],
           "totalBars": 8, "playing": false},
  "trackView": {"track": 1, "startTick": 0, "endTick": 384,
                "loop": {"enabled": false, "startTick": 0,
                         "endTick": 384},
                "fadeInTicks": 0, "fadeOutTicks": 0,
                "selectedNoteIds": []},
  "quantize": {"recQuantizeEnabled": false, "gridTicks": 24,
               "strength": 1, "swing": 0, "humanizeTicks": 6,
               "humanizeVelocity": 8, "humanizeSeed": 1},
  "routing": {"direction": "unit-to-computer", "channels": 2,
              "buffer": 256, "preset": "default",
              "loopbackGuard": true},
  "jobs": []
}
```

- F01: 16 tracks by default (ids 1–16), each exploded with
  `id/index/name/volume/pan/mute/solo/color/sample/hasSample/notes`.
- F03: notes are `{id, pad, step, startTick, lengthTicks, velocity}`;
  `step` is the 16th-note index derived from `startTick`
  (24 ticks/step, 96 ticks/quarter). `pianoRoll` mirrors the same
  notes per track for piano-roll rendering.
- F09: each pad carries `sampleState`
  `{path, start, end, loop, reverse, normalize, gainDb,
  tuneSemitones, sliceIndex, peak, rms}`.
  `end: 0` means "to end of file". Trim is in samples, end exclusive.
- Extra fields may appear (`selection`, `knobFx`, `mod`).
  Clients must ignore fields they do not know.
- `mod.features` reports each stock-facing feature as
  `{"enabled": bool, "reason": string}` — fail-closed status,
  so the companion can show why a control is inert.
- Notes also carry `fadeInTicks`/`fadeOutTicks` (F04, 0 = none);
  tracks carry `automation[]` points `{id, param, tick, value}`
  (F23).
- `companionPage` / `mpcPage` are the shared sidebar page state.
  Pages: `tracks`, `step-edit`, `sample`, `chop`, `mixer`,
  `browser`, `tuner-key`, `metronome`, `routing`, `mirror`,
  `settings`. `page.syncApplied` is `false` until the unit page
  dispatch/input hooks are pinned.
- `mod.phase2Applied` / `mod.phase3Applied` are `false` with
  reasons until stock hooks are pinned. `mod.stockSave` carries the live
  multi-track save assessment; `mod.mdns` labels mDNS status.

## Commands

`POST /api/command` with a JSON body:

```json
{"command": "set_bpm", "bpm": 128}
```

Response:

```json
{"ok": true, "command": "set_bpm", "applied": false,
 "modelUpdated": true,
 "reason": "model only: transport play-stop hook unpinned, ...",
 "state": { "...": "full state after the command" }}
```

- `applied: true` means the change reached the unit.
- `applied: false` with `modelUpdated: true` means the service
  model changed but stock dispatch is still pending hook evidence.
  - Reasons are precise per feature, e.g.
    `F03 model only: stock sequence/step dispatch hook unpinned,
    no hardware evidence yet; not applied to unit`.
  - Clients must not present model-only changes as unit changes.
- Pure DSP analysis commands return `applied: false`,
  `modelUpdated: false`, and a `result` object.
- Some commands return `result` detail (new track/note ids,
  assigned slice counts, save assessment) and/or a `warning`
  string (multi-track save, slices that did not fit).
- Every write returns the resulting state, so callers verify
  instead of assuming.
- Destructive commands require `"confirm": true` in the body.
  Without it: `ok: false` and nothing changes.

### Transport / selection / mixer

| Command | Fields | Confirm |
| --- | --- | --- |
| `play` | — | no |
| `stop` | — | no |
| `trigger_pad` | `pad` 1–16 | no |
| `set_bpm` | `bpm` 20–300 | no |
| `select_sequence` | `sequence` id (must exist; bars+mutes recall) | no |
| `select_track` | `track` id | no |
| `select_pad` | `pad` 1–16 | no |
| `set_parameter` | `name`, `value` | no |
| `set_track_volume` | `track`, `volume` 0–1 | no |
| `set_track_pan` | `track`, `pan` −1..1 | no |
| `set_track_color` | `track`, `color` `#rrggbb` | no |
| `set_pad_volume` | `pad`, `volume` 0–1 | no |
| `set_mute` | `track`, `mute` | no |
| `set_solo` | `track`, `solo` | no |
| `set_knob_fx` | `fx` object, or `name` + `value` | no |
| `set_metronome` | `on`, `volume`, `countInBars` 0–2, `global`, `sources{pads,sequence,song}` (routing monitor-only only) | no |
| `set_routing` | `routing` object, loopback guard enforced | no |

### F02 track ops

| Command | Fields | Confirm |
| --- | --- | --- |
| `add_track` | `name?`, `color?`, `sample?` (max 64 tracks) | no |
| `remove_track` | `track` (last track cannot be removed) | yes |
| `duplicate_track` | `track`, `name?` (notes copied, fresh note ids) | no |
| `rename_track` | `track`, `name` 1–64 chars | no |
| `move_track` | `track`, `toIndex` 0-based (or `toPosition` 1-based) | no |
| `clear_track` | `track` (clears notes + track sample) | yes |
| `assign_sample_to_track` | `track`, `sample` path | yes |

### F03 steps / piano roll

| Command | Fields | Confirm |
| --- | --- | --- |
| `add_note` | `track`, `pad` 1–16, `step` or `startTick`, `lengthTicks`/`lengthSteps?`, `velocity` 1–127 | no |
| `remove_note` | `track`, `noteId` | no |
| `set_note_velocity` | `track`, `noteId`, `velocity` 1–127 | no |
| `move_note` | `track`, `noteId`, `toTrack?`, `step`/`startTick?`, `pad?` (drag-drop) | no |
| `clear_steps` | `track` | yes |
| `set_sequence_bars` | `bars` 1–64 (refused if it would orphan notes) | no |

### F09 sample page

| Command | Fields | Confirm |
| --- | --- | --- |
| `assign_sample_to_pad` | `pad`, `sample` path | yes |
| `set_sample_trim` | `pad`, `start`/`startSample`, `end`/`endSample` (samples, end exclusive, 0 = EOF) | no |
| `set_sample_loop` | `pad`, `loop` bool | no |
| `set_sample_reverse` | `pad`, `reverse` bool | no |
| `set_sample_normalize` | `pad`, `normalize` bool | no |
| `set_sample_gain` | `pad`, `gainDb` −60..24 | no |
| `set_sample_tune` | `pad`, `tuneSemitones` −24..24 | no |
| `set_sample` | `pad`, `sample` object (whole sampleState) | no |
| `clear_pad_sample` | `pad` | yes |

Invalid values (trim `end <= start`, out-of-range gain/tune, …)
are refused with `ok: false` and nothing changes.

### F10 chop

| Command | Fields | Confirm |
| --- | --- | --- |
| `chop_analyze` | `samples` mono floats, `sampleRate?`, `sensitivity` 0–1, `minSliceMs` | no |
| `chop_assign` | `sample` path, `slices[]`, `startPad?`, `track?` | yes |
| `nudge_slice` | `pad`, `deltaSamples` and/or `startDeltaSamples`, `endDeltaSamples` | no |

- `chop_analyze` is pure DSP (energy/onset transient detection):
  `result.slices[]` is `{index, startSample, endSample, peak, rms}`,
  end exclusive. Nothing is modelled or applied.
- `chop_assign` auto-assigns slices to pads from `startPad`
  (default 1), at most to pad 16; `result` reports
  `assigned`/`dropped`, with a `warning` when slices did not fit.
  Each pad's `sampleState` records path, trim, `sliceIndex`,
  `peak`, `rms`. Confirm is required: it overwrites pads.
- `nudge_slice` shifts a pad's slice; moving the whole slice
  left past 0 clamps at 0 keeping its length. A nudge that would
  empty the slice is refused.

### F13 tuner / key (pure DSP)

| Command | Fields | Confirm |
| --- | --- | --- |
| `tuner_analyze` (alias `detect_pitch`) | `samples`, `sampleRate?` | no |
| `key_analyze` (alias `detect_key`) | `samples`, `sampleRate?` | no |

- Tuner: autocorrelation pitch.
  `result` = `{voiced, frequencyHz, midiNote, noteName, cents,
  confidence}`; silence/no confident pitch gives `voiced: false`.
- Key: chroma histogram vs major/minor key profiles.
  `result` = `{valid, tonic, tonicPitchClass, mode, minor,
  correlation, chroma[12]}` (pitch classes C first).
- `samples` is a mono float array (max 2,000,000 entries);
  `sampleRate` defaults to 44100, range 1000–384000.

### Page sync (sidebar redesign)

| Command | Fields | Confirm |
| --- | --- | --- |
| `get_page` | — | no |
| `set_companion_page` | `page` (sidebar page id) | no |
| `set_mpc_page` | `page` (unit page report; companion follows) | no |
| `set_page` | `page`, `origin` `companion`/`mpc` | no |

- Also `GET /api/page` and `POST /api/page`
  `{"page": "...", "origin": "companion"|"mpc"}`.
- Companion selection updates the shared model only:
  `applied: false`, reason names the unpinned MPC screen
  dispatch hook. A unit page report updates `mpcPage` and the
  companion follows in the model; the input hook is likewise
  unpinned. Page changes are pushed on `/api/events` as state.

### F04 Track View selection / loop / fades

| Command | Fields | Confirm |
| --- | --- | --- |
| `get_track_view` | — | no |
| `set_track_selection` | `track?`, `startTick`/`startStep`, `endTick`/`endStep` | no |
| `set_selection_loop` | `enabled?`, `startTick?`, `endTick?`, `useSelection?` | no |
| `apply_selection_fades` | `track?`, range?, `fadeInTicks`, `fadeOutTicks` | yes |

### F05 rec quantize / humanize / spread

| Command | Fields | Confirm |
| --- | --- | --- |
| `set_rec_quantize` | `enabled`, `gridTicks` or `grid` (`1/4`..`1/32`), `strength` 0–1, `swing` 0–0.75, `humanizeTicks`, `humanizeVelocity`, `seed` | no |
| `quantize_notes` | `track`, range?, grid/strength/swing overrides | yes |
| `humanize_notes` | `track`, range?, `humanizeTicks`, `humanizeVelocity`, `seed` | yes |
| `spread_notes` | `track`, `startTick`, `endTick` | yes |

- Quantize moves a tick towards the nearest grid slot by
  `strength`; swing delays odd grid slots by `swing * gridTicks`.
  Rec quantize applies the same math to `add_note` while enabled.
- Humanize offsets are deterministic in `(seed, noteId)`:
  same seed, same result, on every platform. Timing and
  velocity offsets are bounded by the configured amounts.
- Spread redistributes notes in range evenly across the range,
  keeping order; the first note lands on `startTick`.
- Results report `notesConsidered`, `notesChanged`, `seed`,
  and per-note `moves[]` (`noteId`, `fromTick`, `toTick`).

### F17 sequences / song, F18 mutes

| Command | Fields | Confirm |
| --- | --- | --- |
| `get_sequences` | — (sequences + song + current) | no |
| `create_sequence` | `name?`, `bars?`, `select?` | no |
| `rename_sequence` | `sequence`, `name` | no |
| `duplicate_sequence` | `sequence`, `name?` | no |
| `delete_sequence` | `sequence` (song steps removed too) | yes |
| `set_song_chain` | `steps[]` of `{sequence, repeats}` | no |
| `add_song_step` | `sequence`, `repeats?`, `index?` | no |
| `remove_song_step` | `songStepId` | no |
| `move_song_step` | `songStepId`, `toIndex` | no |
| `clear_song` | — | yes |
| `play_song` | — (F19 schedule in result when click on) | no |
| `get_mutes` | — | no |
| `set_mutes` | `mutes` object track id → bool | no |
| `clear_mutes` | — | no |

- Mutes (and bars) are stored per sequence: `set_mute`,
  `set_mutes` and `set_sequence_bars` update the current
  sequence entry; `select_sequence` recalls the target's.

### F19 global metronome + count-in

| Command | Fields | Confirm |
| --- | --- | --- |
| `set_metronome` | see transport table | no |
| `get_metronome_schedule` | `bars?`, `countInBars?` 0–2, `bpm?`, `trigger?` | no |

- Schedule model: count-in bars first (`countIn: true`, bar
  numbers negative), then playback bars. Kick on odd beats
  (1, 3), snare on even beats (2, 4). Events carry
  `{bar, beat, tick, timeSec, sound, countIn}`.
- Whenever playback is triggered — `play` (sequence),
  `trigger_pad` (pads), `play_song` (song) — the result carries
  `metronomeSchedule` when the click is on, global, and that
  source is enabled.
- The click is **monitor-only** and must stay out of USB/line
  recordings (`excludeFromRecordings: true`). Asking for any
  other routing, or to include the click in recordings, is
  refused. Audible click on the unit is unpinned: schedule is
  model data, `applied: false`.

### F23 erasing automation

| Command | Fields | Confirm |
| --- | --- | --- |
| `get_automation` | `track`, `param?` | no |
| `add_automation_point` | `track`, `param`, `tick`/`step`, `value` 0–1 | no |
| `erase_automation` | `track`, `param?`, `startTick`, `endTick` | yes |
| `clear_automation` | `track`, `param?` | yes |

- Erase range is `[startTick, endTick)`; results report
  `pointsErased` / `pointsRemaining` and the remaining points.

### MCP status + installer download

- `GET /api/mcp/status` — what the unit can honestly report:
  `serviceReachable`, `unitAddress`, companion event client
  count, installer paths. `mcpClientConnected` is `null` with
  `mcpClientStatus: "unknown from unit: ..."` — the MCP server
  runs on the computer, so its clients are not visible here.
- `GET /api/mcp-pc/wingman-mcp-pc.zip` — MCP-on-PC installer
  package served by the unit (packaged under
  `WingmanQOL/mcp-pc/` on the card), `Content-Disposition:
  attachment`. `install-mcp-pc.ps1`, `uninstall-mcp-pc.ps1`
  and `README.md` are served beside it. Basename whitelist
  only; anything else is `404`.

### Project save/load + multi-track warning

| Command | Fields | Confirm |
| --- | --- | --- |
| `load_project` | `path` | yes |
| `save_project` | `path?`, `safetySnapshot?` | yes |

Stock save is the risky path for a multi-track project: when
more than one track carries samples (track sample, or notes
whose pads have samples), `save_project`:

1. Returns a `warning` plus `result`
   `{warning, tracksWithSamples, trackIds, requiresConfirm,
   requiresSafetySnapshot, safetySnapshot}`.
2. Is refused (`ok: false`) unless the body carries both
   `"confirm": true` and `"safetySnapshot": true` (the caller
   asserting a safety snapshot was taken first).
3. Even then stays `applied: false` — the stock save/load hook
   is unpinned, so nothing is written to the unit yet.

With at most one sampled track, `confirm: true` alone suffices.
The live assessment is always in state at `mod.stockSave`.

Special case: `set_parameter` with `name: "overlay.badge"` and a
boolean value is the harmless mod-side toggle. It applies for real
(`applied: true`) because it needs no stock hook.

Rate guidance for clients: pad and parameter spam should be
throttled client-side; `stop` is always allowed.

## Sidecar (`.wmqol`)

The Phase 2 model persists under the `phase2` key
(`{phase2Version, bpm, sequence, sequenceBars, selection,
tracks[], pads[]}`, tracks including note fades + automation),
and the Phase 3 model under `phase3`
(`{phase3Version, companionPage, mpcPage, sequences[], song,
trackView, quantize, metronome, next*Id}`).

- Writing touches only `phase2`/`phase3`; unknown sidecar
  fields are preserved verbatim, and unknown fields inside
  each phase object are preserved across a load/rewrite cycle.
- Loading validates everything before changing the model;
  an invalid phase object is refused and the model is unchanged.
  A sidecar with only `phase2` (older) still loads.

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

`WS /api/events` — WebSocket upgrade, no auth.

- Server pushes state events as above.
- Client pings are answered with pongs.
- No client-to-server commands over the socket in v1;
  use `POST /api/command`.
