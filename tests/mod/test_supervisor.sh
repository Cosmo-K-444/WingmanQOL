#!/bin/sh
# Supervisor logic tests: fallback counting, firmware classification,
# pin verification, write guard. Sources the library only; launches
# nothing and touches only a temp directory.
set -u
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
# shellcheck disable=SC1091
. "$ROOT/mod/scripts/supervisor-lib.sh"

failures=0
check() {  # check <description> <expected> <actual>
  if [ "$2" != "$3" ]; then
    echo "FAIL: $1 (expected '$2', got '$3')"
    failures=$(( failures + 1 ))
  else
    echo "ok: $1"
  fi
}

# Short-run counting and fallback after 2 short runs.
count=0
count=$(wm_next_short_count "$count" 30 120)
check "one short run counts 1" 1 "$count"
if wm_should_fallback "$count" 2; then fb=yes; else fb=no; fi
check "no fallback after 1 short run" no "$fb"
count=$(wm_next_short_count "$count" 45 120)
check "two short runs count 2" 2 "$count"
if wm_should_fallback "$count" 2; then fb=yes; else fb=no; fi
check "fallback after 2 short runs" yes "$fb"
count=$(wm_next_short_count "$count" 600 120)
check "long run resets count" 0 "$count"

# Firmware classification against pins.
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
printf '# comment\n1.4.0.8 aaaa1111\n' > "$TMP/firmware-pins.conf"
check "known hash classifies" "1.4.0.8" \
  "$(wm_classify_firmware aaaa1111 "$TMP/firmware-pins.conf")"
check "unknown hash is unknown" "unknown" \
  "$(wm_classify_firmware bbbb2222 "$TMP/firmware-pins.conf")"
check "missing pins file is unknown" "unknown" \
  "$(wm_classify_firmware aaaa1111 "$TMP/nope.conf")"
check "empty hash is unknown" "unknown" \
  "$(wm_classify_firmware '' "$TMP/firmware-pins.conf")"

# Mod pin verification.
mkdir -p "$TMP/WingmanQOL"
printf 'library-bytes' > "$TMP/WingmanQOL/libwingmanqol.so"
pin=$(sha256sum "$TMP/WingmanQOL/libwingmanqol.so" | awk '{print $1}')
printf '%s  libwingmanqol.so\n' "$pin" > "$TMP/mod-pins.conf"
if wm_verify_mod_pins "$TMP/WingmanQOL" "$TMP/mod-pins.conf"; then r=ok; else r=bad; fi
check "good pin verifies" ok "$r"
printf 'tampered' > "$TMP/WingmanQOL/libwingmanqol.so"
if wm_verify_mod_pins "$TMP/WingmanQOL" "$TMP/mod-pins.conf"; then r=ok; else r=bad; fi
check "tampered file fails pin" bad "$r"

# Write guard.
if wm_write_allowed /card /card/WingmanQOL/logs/x.log; then r=yes; else r=no; fi
check "WingmanQOL write allowed" yes "$r"
if wm_write_allowed /card /card/Projects/song.wmqol; then r=yes; else r=no; fi
check "sidecar write allowed" yes "$r"
if wm_write_allowed /card /card/Projects/song.xpj; then r=yes; else r=no; fi
check "project write refused" no "$r"
if wm_write_allowed /card /card/WingmanQOL/../autorun.sh; then r=yes; else r=no; fi
check "traversal write refused" no "$r"

# Dry-run supervisor + gadget script change nothing.
mkdir -p "$TMP/card/WingmanQOL/scripts"
cp "$ROOT/mod/scripts/supervisor.sh" "$ROOT/mod/scripts/supervisor-lib.sh" \
  "$TMP/card/WingmanQOL/scripts/"
out=$(WINGMAN_CARD_ROOT="$TMP/card" WINGMAN_DRY_RUN=1 \
  sh "$TMP/card/WingmanQOL/scripts/supervisor.sh" 2>&1)
case "$out" in
  *"dry-run"*) r=yes ;;
  *) r=no ;;
esac
check "supervisor dry-run with unknown firmware falls back" yes "$r"
out=$(sh "$ROOT/mod/scripts/usb-gadget.sh" 2>&1)
case "$out" in
  *"dry-run: nothing changed"*) r=yes ;;
  *) r=no ;;
esac
check "gadget script dry-run by default" yes "$r"

# Capture-on-boot against a fake root: read-only, one output file.
FAKE="$TMP/fakeroot"
mkdir -p "$FAKE/usr/bin" "$FAKE/etc/systemd/system" \
  "$FAKE/sys/kernel/config/usb_gadget/g1/functions" \
  "$FAKE/sys/class/udc" "$FAKE/proc/asound" "$TMP/stubbin" \
  "$TMP/capmod/logs"
printf 'stock-binary-bytes' > "$FAKE/usr/bin/MPC Sample"
printf 'helper-bytes' > "$FAKE/usr/bin/akai-helper"
printf 'unrelated' > "$FAKE/usr/bin/unrelated-tool"
printf 'ID=fakeos\nVERSION_ID=1.4.0.8\n' > "$FAKE/etc/os-release"
printf 'ac50.service\n' > "$FAKE/etc/systemd/system/ac50.service"
printf ' 0 [Sample ]: USB-Audio\n' > "$FAKE/proc/asound/cards"
printf '/dev/mmcblk0p1 /card exfat rw 0 0\n' > "$FAKE/proc/mounts"
# Stub tools so capture output is deterministic on any host.
for tool in ps systemctl ip; do
  printf '#!/bin/sh\necho "stub-%s output"\n' "$tool" > "$TMP/stubbin/$tool"
  chmod +x "$TMP/stubbin/$tool"
done
printf '#!/bin/sh\necho "    Build ID: abc123fake"\n' > "$TMP/stubbin/readelf"
chmod +x "$TMP/stubbin/readelf"
if PATH="$TMP/stubbin:$PATH" wm_capture_identity "$TMP/capmod" "$FAKE"; then r=ok; else r=bad; fi
check "capture succeeds on fake root" ok "$r"
cap=$(cat "$TMP/capmod/logs/capture.txt")
want_hash=$(head -c 4096 "$FAKE/usr/bin/MPC Sample" | sha256sum | awk '{print $1}')
for needle in "=== WingmanQOL capture ===" "--- date" "--- uname" \
    "ID=fakeos" "stub-ps output" "MPC Sample" "akai-helper" \
    "$want_hash" "Build ID: abc123fake" "ac50.service" \
    "usb_gadget" "stub-ip output" "USB-Audio" "mmcblk0p1" \
    "--- capture done"; do
  case "$cap" in
    *"$needle"*) r=yes ;;
    *) r=no ;;
  esac
  check "capture contains: $needle" yes "$r"
done
case "$cap" in
  *"unrelated-tool"*) r=yes ;;
  *) r=no ;;
esac
check "capture skips unrelated /usr/bin files" no "$r"
# Capture writes only capture.txt inside the mod folder.
written=$(find "$TMP/capmod" -type f | sort)
check "capture writes only logs/capture.txt" \
  "$TMP/capmod/logs/capture.txt" "$written"
# Capture failure (logs path blocked) returns non-zero, never hangs.
mkdir -p "$TMP/blockedmod"
printf 'x' > "$TMP/blockedmod/logs"
if wm_capture_identity "$TMP/blockedmod" "$FAKE" 2>/dev/null; then r=ok; else r=bad; fi
check "blocked capture returns non-zero" bad "$r"
# Supervisor integration: dry-run Yes boot writes capture, still stock.
out=$(WINGMAN_CARD_ROOT="$TMP/card" WINGMAN_DRY_RUN=1 \
  WINGMAN_CAPTURE_ROOT="$FAKE" \
  sh "$TMP/card/WingmanQOL/scripts/supervisor.sh" 2>&1)
case "$out" in
  *"dry-run"*) r=yes ;;
  *) r=no ;;
esac
check "supervisor dry-run still falls back after capture" yes "$r"
if [ -s "$TMP/card/WingmanQOL/logs/capture.txt" ]; then r=yes; else r=no; fi
check "supervisor Yes boot writes logs/capture.txt" yes "$r"

if [ "$failures" -gt 0 ]; then
  echo "$failures supervisor test failures"
  exit 1
fi
echo "supervisor tests passed"
