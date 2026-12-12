#!/usr/bin/env python3
"""WingmanQOL screen-mirror probe for the stock service on port 7447.

Prepared on the VM from captured evidence only. Run it later, by
hand, from the computer connected to the unit by USB, after the
go-ahead for mirror probing. It never runs by itself.

What captured evidence says so far (firmware 1.4.0.8):
  - No /dev/fb* framebuffer device exists on the unit.
  - The display path is DRM over SPI.
  - The stock remote-screen service (az0x-webserver) listens on
    TCP port 7447 and is not plain HTTP.
  - So the WingmanQOL screenshot stays a labelled placeholder
    until this probe (or other hardware evidence) pins the real
    frame source.

What this probe does, per attempt, on a fresh TCP connection:
  1. passive   - connect, send nothing, record any first bytes.
  2. http      - one plain HTTP GET, record the response head.
  3. websocket - one WebSocket upgrade handshake, record the reply.
  4. tls       - only with --tls: attempt a TLS handshake, record
                 the outcome and certificate subject if one is sent.

It sends no credentials, no binary payloads, no writes, and does
not brute-force paths. Received bytes are capped and saved as hex
in a JSON report plus a short text summary, so the report can be
sent back for analysis exactly as captured.

Python 3 standard library only. No dependencies.
"""

import argparse
import base64
import hashlib
import json
import os
import socket
import ssl
import sys
import time
from datetime import datetime, timezone

MAX_BYTES = 4096          # cap per attempt; first bytes are what matter
HEX_PREVIEW_BYTES = 512   # hex recorded in the report per attempt


def printable_preview(data):
    return "".join(chr(b) if 32 <= b < 127 else "." for b in data[:200])


def recv_capped(sock, timeout):
    """Read until timeout/close/cap. Returns (bytes, note)."""
    sock.settimeout(timeout)
    chunks = []
    total = 0
    note = "timeout waiting for more data"
    while total < MAX_BYTES:
        try:
            chunk = sock.recv(min(1024, MAX_BYTES - total))
        except socket.timeout:
            break
        except OSError as exc:
            note = "recv error: %s" % exc
            break
        if not chunk:
            note = "peer closed the connection"
            break
        chunks.append(chunk)
        total += len(chunk)
        # First bytes captured; a short grace read is enough.
        sock.settimeout(min(timeout, 0.5))
    if total >= MAX_BYTES:
        note = "stopped at %d-byte cap" % MAX_BYTES
    return b"".join(chunks), note


def describe(data, note):
    return {
        "bytes_received": len(data),
        "sha256_of_received": hashlib.sha256(data).hexdigest() if data else None,
        "hex_first_%d_bytes" % HEX_PREVIEW_BYTES: data[:HEX_PREVIEW_BYTES].hex(),
        "ascii_preview": printable_preview(data),
        "note": note,
    }


def attempt(host, port, timeout, payload=None, label=""):
    """One fresh connection. payload=None means passive listen."""
    result = {"attempt": label, "sent_bytes": 0 if payload is None else len(payload)}
    started = time.monotonic()
    try:
        with socket.create_connection((host, port), timeout=timeout) as sock:
            result["connected"] = True
            result["peer"] = "%s:%d" % sock.getpeername()[:2]
            if payload is not None:
                sock.sendall(payload)
            data, note = recv_capped(sock, timeout)
            result.update(describe(data, note))
    except OSError as exc:
        result["connected"] = False
        result["error"] = "%s: %s" % (type(exc).__name__, exc)
    result["elapsed_seconds"] = round(time.monotonic() - started, 3)
    return result


def attempt_tls(host, port, timeout):
    result = {"attempt": "tls", "sent_bytes": None}
    started = time.monotonic()
    context = ssl.SSLContext(ssl.PROTOCOL_TLS_CLIENT)
    context.check_hostname = False
    context.verify_mode = ssl.CERT_NONE  # probe only; identity comes later
    try:
        with socket.create_connection((host, port), timeout=timeout) as raw:
            result["connected"] = True
            with context.wrap_socket(raw, server_hostname=host) as tls:
                result["tls_version"] = tls.version()
                result["cipher"] = tls.cipher()
                cert = tls.getpeercert(binary_form=True)
                result["cert_der_sha256"] = (
                    hashlib.sha256(cert).hexdigest() if cert else None
                )
                data, note = recv_capped(tls, timeout)
                result.update(describe(data, note))
    except (OSError, ssl.SSLError) as exc:
        result["connected"] = result.get("connected", False)
        result["error"] = "%s: %s" % (type(exc).__name__, exc)
    result["elapsed_seconds"] = round(time.monotonic() - started, 3)
    return result


def http_payload(host, port, path):
    return (
        "GET %s HTTP/1.1\r\nHost: %s:%d\r\nUser-Agent: wingman-mirror-probe\r\n"
        "Connection: close\r\n\r\n" % (path, host, port)
    ).encode("ascii")


def websocket_payload(host, port, path):
    key = base64.b64encode(os.urandom(16)).decode("ascii")
    return (
        "GET %s HTTP/1.1\r\nHost: %s:%d\r\nUpgrade: websocket\r\n"
        "Connection: Upgrade\r\nSec-WebSocket-Key: %s\r\n"
        "Sec-WebSocket-Version: 13\r\nUser-Agent: wingman-mirror-probe\r\n"
        "\r\n" % (path, host, port, key)
    ).encode("ascii")


def summarise(report):
    lines = [
        "WingmanQOL mirror probe report",
        "When (UTC): %s" % report["when_utc"],
        "Target: %s:%d" % (report["host"], report["port"]),
        "Evidence baseline: no /dev/fb*, DRM over SPI, "
        "az0x-webserver on 7447, not plain HTTP.",
        "Screenshot placeholder stays until a frame source is pinned.",
        "",
    ]
    for item in report["attempts"]:
        lines.append("Attempt: %s" % item["attempt"])
        if not item.get("connected"):
            lines.append("  not connected: %s" % item.get("error", "unknown"))
        else:
            lines.append("  connected, received %d bytes (%s)"
                         % (item.get("bytes_received", 0), item.get("note", "")))
            if item.get("ascii_preview"):
                lines.append("  ascii: %s" % item["ascii_preview"][:120])
            hex_key = "hex_first_%d_bytes" % HEX_PREVIEW_BYTES
            if item.get(hex_key):
                lines.append("  hex: %s" % item[hex_key][:128])
            if item.get("error"):
                lines.append("  error after connect: %s" % item["error"])
        lines.append("")
    lines.append("Send the .json report back as-is; do not edit the hex.")
    return "\n".join(lines) + "\n"


def main(argv=None):
    parser = argparse.ArgumentParser(
        description="Probe the stock remote-screen service (default "
                    "192.168.155.1:7447) and save a report. "
                    "Read-only handshakes only; no credentials, "
                    "no binary payloads, no writes.")
    parser.add_argument("--host", default="192.168.155.1",
                        help="unit address (default 192.168.155.1, the "
                             "USB-network fallback IP; wingman.local "
                             "only once mDNS is proven)")
    parser.add_argument("--port", type=int, default=7447)
    parser.add_argument("--path", default="/",
                        help="path for the HTTP/WebSocket attempts "
                             "(default /; one path only, no scanning)")
    parser.add_argument("--timeout", type=float, default=3.0,
                        help="seconds per connect/read (default 3)")
    parser.add_argument("--tls", action="store_true",
                        help="also attempt one TLS handshake")
    parser.add_argument("--out-dir", default="mirror-probe-reports",
                        help="report folder (default ./mirror-probe-reports)")
    parser.add_argument("--dry-run", action="store_true",
                        help="print the plan and exit; connect to nothing")
    args = parser.parse_args(argv)

    plan = ["passive (send nothing, record first bytes)",
            "http GET %s" % args.path,
            "websocket upgrade GET %s" % args.path]
    if args.tls:
        plan.append("tls handshake")
    print("Mirror probe plan for %s:%d" % (args.host, args.port))
    for step in plan:
        print("  - %s" % step)
    print("Reports go to %s/ (JSON + text summary)." % args.out_dir)
    if args.dry_run:
        print("Dry run: nothing connected, nothing written.")
        return 0

    attempts = [
        attempt(args.host, args.port, args.timeout, None, "passive"),
        attempt(args.host, args.port, args.timeout,
                http_payload(args.host, args.port, args.path), "http"),
        attempt(args.host, args.port, args.timeout,
                websocket_payload(args.host, args.port, args.path), "websocket"),
    ]
    if args.tls:
        attempts.append(attempt_tls(args.host, args.port, args.timeout))

    report = {
        "tool": "wingman-mirror-probe",
        "when_utc": datetime.now(timezone.utc).isoformat(),
        "host": args.host,
        "port": args.port,
        "path": args.path,
        "evidence_baseline": [
            "no /dev/fb* framebuffer device on the unit",
            "display path is DRM over SPI",
            "stock remote-screen service az0x-webserver on TCP 7447",
            "port 7447 is not plain HTTP (captured evidence)",
            "WingmanQOL screenshot placeholder stays until pinned",
        ],
        "attempts": attempts,
    }

    os.makedirs(args.out_dir, exist_ok=True)
    stamp = datetime.now().strftime("%Y%m%d-%H%M%S-%f")
    json_path = os.path.join(args.out_dir, "mirror-probe-%s.json" % stamp)
    text_path = os.path.join(args.out_dir, "mirror-probe-%s.txt" % stamp)
    with open(json_path, "w", encoding="utf-8") as handle:
        json.dump(report, handle, indent=2)
        handle.write("\n")
    with open(text_path, "w", encoding="utf-8") as handle:
        handle.write(summarise(report))

    print("")
    print(summarise(report))
    print("Saved: %s" % json_path)
    print("Saved: %s" % text_path)
    if not any(item.get("connected") for item in attempts):
        print("No attempt connected. Check: unit on, USB connected, "
              "stock UI up, address correct (fallback 192.168.155.1).")
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
