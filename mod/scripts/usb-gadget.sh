#!/bin/sh
# WingmanQOL USB gadget setup skeleton.
#
# DRY-RUN BY DEFAULT: prints the configfs plan and changes nothing.
# Applying requires --apply AND WINGMAN_GADGET_APPLY=1 AND root AND an
# existing configfs gadget tree on the unit. Never run --apply until
# the stock gadget layout has been captured on the unit (see
# shared/usb-gadget.md).
#
# Goal: keep stock USB audio + MIDI functions exactly as they are and
# add a network function (CDC ECM/NCM for Mac/Linux, RNDIS for
# Windows) so the companion can reach the on-unit service.
set -u

APPLY=0
[ "${1:-}" = "--apply" ] && APPLY=1
GADGET_ROOT=${WINGMAN_GADGET_ROOT:-/sys/kernel/config/usb_gadget}
USB_NET_ADDRESS=${USB_NET_ADDRESS:-192.168.155.1}
USB_NET_PREFIX=${USB_NET_PREFIX:-24}
MDNS_NAME=${MDNS_NAME:-wingman.local}

plan() { echo "plan: $*"; }

plan "inspect existing gadget under $GADGET_ROOT (read-only first)"
plan "record stock functions: audio (UAC2) and MIDI must stay untouched"
plan "add network function: ncm.usb0 (preferred), ecm.usb0 fallback"
plan "add rndis.usb0 for Windows hosts, with OS descriptors"
plan "link network functions into the existing configuration"
plan "assign $USB_NET_ADDRESS/$USB_NET_PREFIX to the gadget net interface"
plan "advertise mDNS name $MDNS_NAME pointing at $USB_NET_ADDRESS"
plan "service stays token-authenticated regardless of network route"

if [ "$APPLY" != "1" ]; then
  echo "dry-run: nothing changed. Re-run with --apply only on the unit,"
  echo "after capturing the stock gadget layout. See shared/usb-gadget.md."
  exit 0
fi

if [ "${WINGMAN_GADGET_APPLY:-0}" != "1" ]; then
  echo "refusing: set WINGMAN_GADGET_APPLY=1 to confirm" >&2
  exit 1
fi
if [ "$(id -u)" != "0" ]; then
  echo "refusing: must run as root on the unit" >&2
  exit 1
fi
if [ ! -d "$GADGET_ROOT" ]; then
  echo "refusing: no configfs gadget tree at $GADGET_ROOT" >&2
  exit 1
fi

# --- apply path: only ever exercised on the unit, after capture ---
# The steps below are deliberately conservative: they create the
# network functions if missing and link them into the first existing
# configuration. They never remove or reconfigure stock functions.
GADGET=$(ls -d "$GADGET_ROOT"/*/ 2>/dev/null | head -n 1)
if [ -z "$GADGET" ]; then
  echo "refusing: no existing gadget found; stock layout unknown" >&2
  exit 1
fi
echo "gadget: $GADGET"
ls "$GADGET/functions" 2>/dev/null || true
for fn in ncm.usb0 rndis.usb0; do
  if [ ! -d "$GADGET/functions/$fn" ]; then
    mkdir "$GADGET/functions/$fn" || echo "warn: could not create $fn"
  fi
done
CONFIG=$(ls -d "$GADGET/configs"/*/ 2>/dev/null | head -n 1)
if [ -n "$CONFIG" ]; then
  for fn in ncm.usb0 rndis.usb0; do
    [ -e "$CONFIG/$fn" ] || ln -s "$GADGET/functions/$fn" "$CONFIG/$fn" || true
  done
fi
echo "network functions linked; re-enumeration and address assignment"
echo "still need unit-side verification. See shared/usb-gadget.md."
