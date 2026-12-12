#!/bin/sh
# WingmanQOL supervisor (Phase 0 skeleton): capture fast, identify
# firmware, verify pins, then RELAUNCH STOCK and exit non-blocking.
#
# Why relaunch: card boot (Developer Mode Yes / SampleBoot) stops
# ac50.service; if the supervisor holds boot or execs the stock
# binary directly, the screen stays blank. Stock must come back via
# systemctl start ac50.service (ExecStart=/usr/bin/launch-ac50).
# No LD_PRELOAD yet: that waits for hook pinning. Every path below,
# including errors, ends in wm_relaunch_stock.
set -u

CARD_ROOT=${WINGMAN_CARD_ROOT:-}
MOD_DIR="$CARD_ROOT/WingmanQOL"
SCRIPT_DIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
# shellcheck disable=SC1091
. "$SCRIPT_DIR/supervisor-lib.sh"

# Defaults captured on unit 12 Dec 2026; supervisor.conf overrides.
STOCK_APP="/usr/bin/MPC Sample"
STOCK_SERVICE="ac50.service"
STOCK_LAUNCHER="/usr/bin/launch-ac50"
STOCK_WAIT_SECONDS=30
CAPTURE_WAIT_SECONDS=0
if [ -f "$MOD_DIR/supervisor.conf" ]; then
  # shellcheck disable=SC1091
  . "$MOD_DIR/supervisor.conf"
fi

if [ -z "$CARD_ROOT" ] || [ ! -d "$MOD_DIR" ]; then
  echo "supervisor: WINGMAN_CARD_ROOT unset or WingmanQOL folder missing; stock only" >&2
  exit 0
fi

# 0. Capture-on-boot, fast: no stock wait (stock is stopped during
# card boot; waiting only blanks the screen). Failure never blocks.
WINGMAN_CAPTURE_WAIT_SECONDS=${WINGMAN_CAPTURE_WAIT_SECONDS:-$CAPTURE_WAIT_SECONDS}
export WINGMAN_CAPTURE_WAIT_SECONDS
if wm_capture_identity "$MOD_DIR"; then
  wm_log "$MOD_DIR" "capture written: WingmanQOL/logs/capture.txt"
else
  wm_log "$MOD_DIR" "capture failed; continuing to stock relaunch"
fi

# 1. Firmware identification by stock binary hash against pins.
STOCK_HASH=$(wm_stock_binary_hash "$STOCK_APP" || echo "")
FIRMWARE=$(wm_classify_firmware "$STOCK_HASH" "$MOD_DIR/firmware-pins.conf")
wm_log "$MOD_DIR" "stock hash=${STOCK_HASH:-unreadable} firmware=$FIRMWARE"

# 2. Badge toggle proof + splash marker + token (WingmanQOL only).
mkdir -p "$MOD_DIR/logs"
printf 'WingmanQOL starting, firmware %s\n' "$FIRMWARE" > "$MOD_DIR/splash.marker"
badge=$(sed -n 's/^overlay\.badge=//p' "$MOD_DIR/settings.conf" 2>/dev/null)
wm_log "$MOD_DIR" "overlay badge ${badge:-true}"
if [ "$FIRMWARE" = "1.4.0.8" ] && wm_verify_mod_pins "$MOD_DIR" "$MOD_DIR/mod-pins.conf"; then
  wm_log "$MOD_DIR" "firmware 1.4.0.8 pinned, mod pins ok; skeleton: no preload yet"
  if [ ! -s "$MOD_DIR/token.txt" ] && [ "${WINGMAN_DRY_RUN:-0}" != "1" ]; then
    head -c 32 /dev/urandom 2>/dev/null | sha256sum | cut -d' ' -f1 > "$MOD_DIR/token.txt"
    wm_log "$MOD_DIR" "generated companion token (WingmanQOL/token.txt)"
  fi
else
  wm_log "$MOD_DIR" "unknown firmware or pin check failed; mod off"
fi

# 3. Companion service (Phase 1): non-blocking, failure never blocks stock.
svc_enabled=$(grep '^service.enabled=' "$MOD_DIR/settings.conf" 2>/dev/null | cut -d= -f2)
svc_port=$(grep '^service.port=' "$MOD_DIR/settings.conf" 2>/dev/null | cut -d= -f2)
svc_bind=$(grep '^service.bind=' "$MOD_DIR/settings.conf" 2>/dev/null | cut -d= -f2)
if [ "$svc_enabled" = "true" ] && [ -s "$MOD_DIR/token.txt" ] && [ -x "$MOD_DIR/wingman-service" ] && [ "${WINGMAN_DRY_RUN:-0}" != "1" ]; then
  if [ -f "$MOD_DIR/logs/service.pid" ]; then kill "$(cat "$MOD_DIR/logs/service.pid" 2>/dev/null)" 2>/dev/null || true; fi
  cp "$MOD_DIR/wingman-service" /tmp/wingman-service 2>/dev/null && chmod +x /tmp/wingman-service
  nohup /tmp/wingman-service "$CARD_ROOT" "$(cat "$MOD_DIR/token.txt")" "${svc_port:-7411}" "${svc_bind:-0.0.0.0}" >> "$MOD_DIR/logs/service.log" 2>&1 &
  echo $! > "$MOD_DIR/logs/service.pid"
  wm_log "$MOD_DIR" "companion service started pid=$! port=${svc_port:-7411}"
else
  wm_log "$MOD_DIR" "companion service not started (enabled=${svc_enabled:-false})"
fi

# 4. Always hand stock back, then exit so the boot launcher finishes.
wm_relaunch_stock "$MOD_DIR" "$STOCK_SERVICE" "$STOCK_LAUNCHER" "$STOCK_WAIT_SECONDS"
exit 0
