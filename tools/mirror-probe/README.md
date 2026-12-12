# Screen mirror probe — prepared tooling

Status: **prepared on the VM only, from captured evidence.
Not run against the unit.** Run it later, by hand, from the
computer connected to the unit by USB, after the go-ahead
for mirror probing.

## Captured evidence this is built on

1. No `/dev/fb*` framebuffer device exists on the unit
   (firmware 1.4.0.8), so there is no framebuffer file
   for WingmanQOL to read.
2. The display path is **DRM over SPI**.
3. The stock remote-screen service is `az0x-webserver`,
   listening on **TCP port 7447**.
4. Port 7447 is **not plain HTTP** (captured evidence) —
   an ordinary HTTP request does not get an HTTP reply.
5. Until a real frame source is pinned with hardware
   evidence, the WingmanQOL screenshot stays the labelled
   placeholder (`X-Wingman-Placeholder: true`). The
   placeholder is never presented as the unit screen.

Nothing beyond those points is claimed. In particular, the
wire format on 7447 is unknown: it could be a custom binary
protocol, a WebSocket variant, TLS, or something else. That
is what the probe records evidence about — it does not guess.

## What the probe does

`probe_mirror.py` (Python 3, standard library only) makes
one fresh TCP connection per attempt to `192.168.155.1:7447`:

1. **Passive** — connects, sends nothing, records any first
   bytes the service volunteers (a banner or greeting would
   show up here).
2. **HTTP** — sends one plain `GET /` and records the reply.
   Expected, from evidence: no valid HTTP response. The
   exact bytes still matter.
3. **WebSocket** — sends one standard WebSocket upgrade
   handshake (`GET /` with `Upgrade: websocket`) and records
   the reply, including any first frame bytes after a `101`.
4. **TLS** (only with `--tls`) — attempts one TLS handshake
   and records the outcome and certificate hash if offered.

Safety limits, by design:

- No credentials, no binary payloads, no writes to the unit.
- One path only (`/`, or a single `--path` you choose).
  No path scanning, no brute force.
- Received bytes are capped (4 KB per attempt); the report
  keeps the first 512 bytes as hex, an ASCII preview, the
  byte count, and a SHA256 of what was received.

## Exact run steps (later, after go-ahead)

1. Unit on, stock UI up, USB connected to the computer.
   Use a throwaway project; do not open a project you
   care about for probing.
2. Preview the plan first — connects to nothing:

   ```sh
   python3 tools/mirror-probe/probe_mirror.py --dry-run
   ```

3. Run the probe:

   ```sh
   python3 tools/mirror-probe/probe_mirror.py
   ```

   - Default target is the fallback IP `192.168.155.1:7447`.
   - `wingman.local` (mDNS) is untested on the unit; use
     `--host wingman.local` only after mDNS is proven.
   - Add `--tls` only if asked for a second pass.
4. It writes `mirror-probe-reports/mirror-probe-<time>.json`
   and a matching `.txt` summary, and prints the summary.
5. Send the `.json` report back exactly as written.
   Do not edit the hex — the first bytes are the evidence.
6. Note alongside it: what the stock screen showed during
   the probe, and whether the stock UI stayed responsive.

## How to read the result (cautiously)

- Passive bytes arriving unprompted suggest a server-first
  protocol; the hex header is the first clue.
- An HTTP status line would contradict the captured
  evidence and would need a second look, not celebration.
- A WebSocket `101` plus frame bytes would pin the
  transport; the frame payload format would still be open.
- A TLS handshake completing would mean the next probe
  speaks TLS first, then repeats the attempts inside it.
- Silence or an immediate close on every attempt is also
  evidence: the service may expect a specific first message
  (for example from the official remote-screen client),
  and the next step would be capturing that client's
  handshake, not guessing harder.

No result from this probe alone turns the placeholder into
a real mirror. That needs the frame format pinned and
verified against the stock screen.
