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

if [ "$failures" -gt 0 ]; then
  echo "$failures supervisor test failures"
  exit 1
fi
echo "supervisor tests passed"
