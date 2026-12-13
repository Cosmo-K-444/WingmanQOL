#!/bin/sh
# WingmanQOL supervisor, Reference-mod method (Kramer rule 13 Dec 2026,
# no deviation unless confirmed): autorun copies supervisor to
# /run and starts it as a systemd unit; firmware hash selects
# helper; helper copied to /tmp; stock service stopped; stock
# launched directly with LD_PRELOAD; restart with helper on exit;
# two short runs fall back to plain stock; crash logs on card.
# Deviations flagged in docs/PINNING-EVIDENCE-PLAN.md.
set -u

CARD_ROOT=${WINGMAN_CARD_ROOT:-}
MOD_DIR="$CARD_ROOT/WingmanQOL"
SCRIPT_DIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
# shellcheck disable=SC1091
. "$SCRIPT_DIR/supervisor-lib.sh"

# Defaults captured on unit 12 Dec 2026; supervisor.conf overrides.
STOCK_APP="/usr/bin/MPC Sample"
STOCK_SERVICE="ac50.service"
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

# 2. Badge toggle proof + splash marker (WingmanQOL only).
mkdir -p "$MOD_DIR/logs"
printf 'WingmanQOL starting, firmware %s\n' "$FIRMWARE" > "$MOD_DIR/splash.marker"
badge=$(wm_setting_value "$MOD_DIR/settings.conf" 'overlay\.badge')
wm_log "$MOD_DIR" "overlay badge ${badge:-true}"
PINS_OK=no
if [ "$FIRMWARE" = "1.4.0.8" ] && wm_verify_mod_pins "$MOD_DIR" "$MOD_DIR/mod-pins.conf"; then
  PINS_OK=yes
  wm_log "$MOD_DIR" "firmware 1.4.0.8 pinned, mod pins ok; helper capture preload eligible"
else
  wm_log "$MOD_DIR" "unknown firmware or pin check failed; mod off, plain stock"
fi

# 2b. Gadget MAC stability, Reference-mod scheme method: early, once,
# before stock launch and companion start. Stock is stopped
# first (gadget script refuses while the app runs). Failure
# returns to the stock scheme and never blocks stock.
if [ "$PINS_OK" = "yes" ] && [ "${WINGMAN_DRY_RUN:-0}" != "1" ]; then
  wm_stop_stock_wait "$MOD_DIR" "$STOCK_SERVICE" "$STOCK_WAIT_SECONDS" \
    || wm_log "$MOD_DIR" "WARNING stock still seen before gadget setup"
  wm_gadget_mac_stabilize "$MOD_DIR" \
    || wm_log "$MOD_DIR" "gadget MAC stability inactive/failed; stock scheme fallback, continuing to stock launch"
elif [ "${WINGMAN_DRY_RUN:-0}" = "1" ]; then
  echo "dry-run: would stop stock, bind-mount modified gadget scheme with fixed dev_addr, restart gadget once, verify identities, fallback stock scheme"
  wm_log "$MOD_DIR" "dry-run: gadget MAC stability plan; identities $(wm_gadget_identities)"
else
  wm_log "$MOD_DIR" "gadget MAC stability skipped (unknown firmware or pins); identities $(wm_gadget_identities)"
fi

# 3. Companion service (Phase 1): non-blocking, failure never blocks stock.
svc_enabled=$(wm_setting_value "$MOD_DIR/settings.conf" 'service\.enabled')
svc_port=$(wm_setting_value "$MOD_DIR/settings.conf" 'service\.port')
svc_bind=$(wm_setting_value "$MOD_DIR/settings.conf" 'service\.bind')
if [ "$svc_enabled" = "true" ] && [ -x "$MOD_DIR/wingman-service" ] && [ "${WINGMAN_DRY_RUN:-0}" != "1" ]; then
  if [ -f "$MOD_DIR/logs/service.pid" ]; then kill "$(cat "$MOD_DIR/logs/service.pid" 2>/dev/null)" 2>/dev/null || true; fi
  cp "$MOD_DIR/wingman-service" /tmp/wingman-service 2>/dev/null && chmod +x /tmp/wingman-service
  nohup /tmp/wingman-service "$CARD_ROOT" "${svc_port:-7411}" "${svc_bind:-0.0.0.0}" >> "$MOD_DIR/logs/service.log" 2>&1 &
  echo $! > "$MOD_DIR/logs/service.pid"
  wm_log "$MOD_DIR" "companion service started pid=$! port=${svc_port:-7411}"
else
  wm_log "$MOD_DIR" "companion service not started (enabled=${svc_enabled:-false})"
fi

# 4. Reference-mod method: stop stock, direct launch with helper,
# restart on exit, two short runs fallback plain stock.
if [ "$(wm_helper_should_preload "$MOD_DIR" "$FIRMWARE" "$PINS_OK")" = "yes" ]; then
  HELPER_LIB=$(wm_select_helper_library "$MOD_DIR" "$FIRMWARE" || echo "")
  PRELOAD_PATH=""
  [ -n "$HELPER_LIB" ] && PRELOAD_PATH=$(wm_prepare_helper_preload "$MOD_DIR" "$HELPER_LIB" || echo "")
  if [ -n "$PRELOAD_PATH" ]; then
    wm_rotate_capture_log "$MOD_DIR"
    wm_log "$MOD_DIR" "helper selected by firmware $FIRMWARE lib=$HELPER_LIB preload=$PRELOAD_PATH"
    if [ "${WINGMAN_DRY_RUN:-0}" = "1" ]; then
      echo "dry-run: would stop $STOCK_SERVICE, splash, temp decoy protection, direct bare stock binary setarch -R with LD_PRELOAD=$PRELOAD_PATH, restart on exit, two short runs fallback plain stock"
      wm_log "$MOD_DIR" "dry-run: Reference-mod direct-launch plan"
      exit 0
    fi
    wm_supervise_stock_loop "$MOD_DIR" "$STOCK_SERVICE" "$STOCK_APP" "$STOCK_WAIT_SECONDS" "$PRELOAD_PATH" "$MOD_DIR/logs/surface-capture.log" "$FIRMWARE" "$STOCK_HASH"
    exit $?
  fi
  wm_log "$MOD_DIR" "helper select/prepare failed; falling back to plain stock"
else
  wm_log "$MOD_DIR" "helper preload off (switch, firmware or pins); plain stock"
fi
wm_supervise_plain_stock "$MOD_DIR" "$STOCK_APP"
exit 0
