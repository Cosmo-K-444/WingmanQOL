#!/bin/sh
# Build the card layout into an output folder. Copies files only;
# never writes to a card or device directly.
# Usage: tools/package-card.sh <output-folder> [build-dir]
set -eu
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
OUT=${1:?usage: package-card.sh <output-folder> [build-dir]}
BUILD=${2:-$ROOT/build-aarch64}

if [ ! -f "$BUILD/libwingmanqol.so" ]; then
  echo "error: $BUILD/libwingmanqol.so not found." >&2
  echo "Run tools/build.sh with an aarch64 cross compiler first." >&2
  echo "A host build cannot run on the unit; refusing to package it" >&2
  echo "unless WINGMAN_PACKAGE_HOST_BUILD=1 (layout check only)." >&2
  if [ "${WINGMAN_PACKAGE_HOST_BUILD:-0}" = "1" ] && [ -f "$ROOT/build-host/libwingmanqol.so" ]; then
    BUILD="$ROOT/build-host"
    echo "warning: packaging HOST build for layout check only"
  else
    exit 1
  fi
fi

mkdir -p "$OUT/WingmanQOL/scripts" "$OUT/WingmanQOL/logs" "$OUT/WingmanQOL/companion"
cp "$ROOT/mod/scripts/autorun.sh" "$OUT/autorun.sh"
cp "$ROOT/docs/INSTALL.md" "$OUT/READ-FIRST.md"
cp "$ROOT/mod/scripts/supervisor.sh" "$ROOT/mod/scripts/supervisor-lib.sh" \
   "$ROOT/mod/scripts/usb-gadget.sh" "$OUT/WingmanQOL/scripts/"
cp "$BUILD/libwingmanqol.so" "$OUT/WingmanQOL/libwingmanqol.so"
cp "$BUILD/wingman-service" "$OUT/WingmanQOL/wingman-service"
if [ -d "$ROOT/companion/dist" ]; then cp -R "$ROOT/companion/dist/." "$OUT/WingmanQOL/companion/"; fi
cp "$ROOT/mod/config/settings.conf.example" "$OUT/WingmanQOL/settings.conf"
cp "$ROOT/mod/config/supervisor.conf.example" "$OUT/WingmanQOL/supervisor.conf"
cp "$ROOT/mod/config/firmware-pins.conf.example" "$OUT/WingmanQOL/firmware-pins.conf"
cp "$ROOT/mod/config/hook-points.conf.example" "$OUT/WingmanQOL/hook-points.conf"

# Hash pins for mod files, checked by the supervisor before launch.
( cd "$OUT/WingmanQOL" && sha256sum libwingmanqol.so wingman-service \
    scripts/supervisor.sh scripts/supervisor-lib.sh scripts/usb-gadget.sh \
    > mod-pins.conf )

echo "card layout written to $OUT"
echo "next: copy to the card, Yes boot: capture fast, stock relaunched"
echo "via ac50.service, stock UI within seconds (docs/INSTALL.md Step 5)."
