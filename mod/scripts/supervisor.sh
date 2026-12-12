#!/bin/sh
# WingmanQOL supervisor: identify firmware, verify pins, launch the
# stock app with the mod library, restart on exit, fall back to plain
# stock after repeated short runs.
#
# Safety rules:
#   - Unknown firmware or a failed pin = plain stock, no mod.
#   - Writes go only to <card>/WingmanQOL/ (logs, splash marker, token).
#   - Card out or Developer Mode "No" at boot = this never runs = stock.
#   - WINGMAN_DRY_RUN=1 prints the plan and launches nothing.
set -u

CARD_ROOT=${WINGMAN_CARD_ROOT:-}
MOD_DIR="$CARD_ROOT/WingmanQOL"
SCRIPT_DIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
# shellcheck disable=SC1091
. "$SCRIPT_DIR/supervisor-lib.sh"

# Defaults; overridden by WingmanQOL/supervisor.conf (verify on unit).
STOCK_APP="/usr/bin/MPC Sample"
STOCK_SERVICE="ac50.service"
SHORT_RUN_SECONDS=120
MAX_SHORT_RUNS=2
MAX_RESTARTS=10
# Capture v2 waits up to this long for the stock app process to
# appear before capturing the process list (boot launcher route
# starts capture before stock). Capped, never indefinite; 0 skips.
CAPTURE_WAIT_SECONDS=60
if [ -f "$MOD_DIR/supervisor.conf" ]; then
  # shellcheck disable=SC1091
  . "$MOD_DIR/supervisor.conf"
fi

launch_stock_plain() {
  wm_log "$MOD_DIR" "launching plain stock: $*"
  if [ "${WINGMAN_DRY_RUN:-0}" = "1" ]; then
    echo "dry-run: would launch plain stock app: $STOCK_APP"
    return 0
  fi
  exec "$STOCK_APP"
}

if [ -z "$CARD_ROOT" ] || [ ! -d "$MOD_DIR" ]; then
  echo "supervisor: WINGMAN_CARD_ROOT unset or WingmanQOL folder missing; stock only" >&2
  exit 0
fi

# 0. Capture-on-boot: read-only identity capture to
# WingmanQOL/logs/capture.txt, before any mod activation, so the
# build identity can be read off the card with no network needed.
# Capture failure never blocks stock. Dry-run never waits.
if [ "${WINGMAN_DRY_RUN:-0}" = "1" ] && [ -z "${WINGMAN_CAPTURE_WAIT_SECONDS:-}" ]; then
  WINGMAN_CAPTURE_WAIT_SECONDS=0
else
  WINGMAN_CAPTURE_WAIT_SECONDS=${WINGMAN_CAPTURE_WAIT_SECONDS:-$CAPTURE_WAIT_SECONDS}
fi
export WINGMAN_CAPTURE_WAIT_SECONDS
if wm_capture_identity "$MOD_DIR"; then
  wm_log "$MOD_DIR" "capture written: WingmanQOL/logs/capture.txt"
else
  wm_log "$MOD_DIR" "capture failed; continuing to stock"
fi

# 1. Firmware identification by stock binary hash against config pins.
STOCK_HASH=$(wm_stock_binary_hash "$STOCK_APP" || echo "")
FIRMWARE=$(wm_classify_firmware "$STOCK_HASH" "$MOD_DIR/firmware-pins.conf")
wm_log "$MOD_DIR" "stock hash=${STOCK_HASH:-unreadable} firmware=$FIRMWARE"
if [ "$FIRMWARE" != "1.4.0.8" ]; then
  wm_log "$MOD_DIR" "unknown or unsupported firmware; mod off, stock runs"
  launch_stock_plain "unknown firmware"
  exit 0
fi

# 2. Hash pins for mod files.
if ! wm_verify_mod_pins "$MOD_DIR" "$MOD_DIR/mod-pins.conf"; then
  wm_log "$MOD_DIR" "mod pin check failed; mod off, stock runs"
  launch_stock_plain "pin check failed"
  exit 0
fi

# 3. Splash marker + token (WingmanQOL folder only).
mkdir -p "$MOD_DIR/logs"
printf 'WingmanQOL starting, firmware %s\n' "$FIRMWARE" > "$MOD_DIR/splash.marker"
if [ ! -s "$MOD_DIR/token.txt" ]; then
  # Token for the companion service, generated on the unit, kept on card.
  dd if=/dev/urandom bs=24 count=1 2>/dev/null | od -An -tx1 | tr -d ' \n' > "$MOD_DIR/token.txt"
  wm_log "$MOD_DIR" "generated companion token (WingmanQOL/token.txt)"
fi

if [ "${WINGMAN_DRY_RUN:-0}" = "1" ]; then
  echo "dry-run: firmware=$FIRMWARE pins=ok"
  echo "dry-run: would stop $STOCK_SERVICE (if present), then launch:"
  echo "dry-run:   LD_PRELOAD=$MOD_DIR/libwingmanqol.so $STOCK_APP"
  echo "dry-run: restart loop, fallback to stock after $MAX_SHORT_RUNS short runs (<${SHORT_RUN_SECONDS}s)"
  exit 0
fi

# 4. Stop the stock service if it manages the app, then relaunch with mod.
if command -v systemctl >/dev/null 2>&1; then
  systemctl stop "$STOCK_SERVICE" 2>/dev/null || true
fi

short_count=0
restarts=0
while [ "$restarts" -lt "$MAX_RESTARTS" ]; do
  start=$(date +%s)
  wm_log "$MOD_DIR" "launching stock app with mod (restart $restarts)"
  WINGMAN_CARD_ROOT="$CARD_ROOT" \
  WINGMAN_FIRMWARE="$FIRMWARE" \
  WINGMAN_STOCK_BINARY_HASH="$STOCK_HASH" \
  LD_PRELOAD="$MOD_DIR/libwingmanqol.so" \
    "$STOCK_APP"
  status=$?
  end=$(date +%s)
  duration=$(( end - start ))
  wm_log "$MOD_DIR" "stock app exited status=$status after ${duration}s"
  printf 'exit status=%s duration=%ss\n' "$status" "$duration" > "$MOD_DIR/logs/last-exit.log"
  short_count=$(wm_next_short_count "$short_count" "$duration" "$SHORT_RUN_SECONDS")
  if wm_should_fallback "$short_count" "$MAX_SHORT_RUNS"; then
    wm_log "$MOD_DIR" "$short_count short runs in a row; falling back to plain stock"
    launch_stock_plain "short-run fallback"
    exit 0
  fi
  restarts=$(( restarts + 1 ))
done
wm_log "$MOD_DIR" "restart cap reached; falling back to plain stock"
launch_stock_plain "restart cap"
