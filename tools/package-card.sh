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

mkdir -p "$OUT/WingmanQOL/scripts" "$OUT/WingmanQOL/logs" "$OUT/WingmanQOL/companion" "$OUT/WingmanQOL/mcp-pc"
cp "$ROOT/mod/scripts/autorun.sh" "$OUT/autorun.sh"
cp "$ROOT/docs/INSTALL.md" "$OUT/READ-FIRST.md"
cp "$ROOT/mod/scripts/supervisor.sh" "$ROOT/mod/scripts/supervisor-lib.sh" \
   "$ROOT/mod/scripts/usb-gadget.sh" "$OUT/WingmanQOL/scripts/"
cp "$BUILD/libwingmanqol.so" "$OUT/WingmanQOL/libwingmanqol.so"
cp "$BUILD/wingman-service" "$OUT/WingmanQOL/wingman-service"
# Helper capture ships in package; supervisor preloads it for
# surface-byte logging only, synthetic off, off switch in
# settings (helper.capture=false) or WingmanQOL/helper.off.
cp "$BUILD/libwingman-helper.so" "$OUT/WingmanQOL/libwingman-helper.so"
cp "$BUILD/libwingman-helper.so" "$OUT/WingmanQOL/libwingman-helper-1408.so"
cp "$ROOT/mod/assets/wingman-splash.png" "$OUT/WingmanQOL/wingman-splash.png"
mkdir -p "$OUT/WingmanQOL/splash-frames"
cp "$ROOT/mod/assets/splash-frames/"frame-*.png "$OUT/WingmanQOL/splash-frames/"
# Temp decoy asset ships only when an independently created valid
# empty stock project exists; never package a third-party decoy.
if [ -f "$ROOT/mod/assets/wingman-decoy.xpj" ]; then cp "$ROOT/mod/assets/wingman-decoy.xpj" "$OUT/WingmanQOL/wingman-decoy.xpj"; fi
if [ -d "$ROOT/companion/dist" ]; then cp -R "$ROOT/companion/dist/." "$OUT/WingmanQOL/companion/"; fi
cp "$ROOT/mod/config/settings.conf.example" "$OUT/WingmanQOL/settings.conf"
cp "$ROOT/mod/config/supervisor.conf.example" "$OUT/WingmanQOL/supervisor.conf"
cp "$ROOT/mod/config/firmware-pins.conf.example" "$OUT/WingmanQOL/firmware-pins.conf"
cp "$ROOT/mod/config/hook-points.conf.example" "$OUT/WingmanQOL/hook-points.conf"

# MCP-on-PC installer package, served by the unit at
# /api/mcp-pc/wingman-mcp-pc.zip (Settings page download). The zip
# keeps the layout the guided installer expects: tools/mcp-pc/ next
# to companion/mcp-server/. Individual files sit beside the zip for
# browsing on the card. Nothing here installs anything.
cp "$ROOT/tools/mcp-pc/install-mcp-pc.ps1" \
   "$ROOT/tools/mcp-pc/uninstall-mcp-pc.ps1" \
   "$ROOT/tools/mcp-pc/README.md" "$OUT/WingmanQOL/mcp-pc/"
python3 - "$ROOT" "$OUT/WingmanQOL/mcp-pc/wingman-mcp-pc.zip" <<'PYEOF'
import pathlib, sys, zipfile
root = pathlib.Path(sys.argv[1])
out = pathlib.Path(sys.argv[2])
files = [
    "tools/mcp-pc/install-mcp-pc.ps1",
    "tools/mcp-pc/uninstall-mcp-pc.ps1",
    "tools/mcp-pc/README.md",
    "companion/mcp-server/index.mjs",
    # 0.3.35: mock-state.mjs was removed with 0.3.34; do not list it
    # here or packaging fails on a missing source file.
    "companion/mcp-server/test.mjs",
    "companion/mcp-server/package.json",
    "companion/mcp-server/README.md",
]
with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED) as z:
    for rel in files:
        info = zipfile.ZipInfo(rel, date_time=(2026, 12, 13, 0, 0, 0))
        info.external_attr = 0o644 << 16
        z.writestr(info, (root / rel).read_bytes())
print(f"mcp-pc installer zip written to {out}")
PYEOF

# Hash pins for mod files, checked by the supervisor before launch.
( cd "$OUT/WingmanQOL" && sha256sum libwingmanqol.so libwingman-helper.so libwingman-helper-1408.so wingman-service wingman-splash.png \
    scripts/supervisor.sh scripts/supervisor-lib.sh scripts/usb-gadget.sh \
    splash-frames/frame-*.png > mod-pins.conf )

if [ -f "$OUT/WingmanQOL/wingman-decoy.xpj" ]; then ( cd "$OUT/WingmanQOL" && sha256sum wingman-decoy.xpj >> mod-pins.conf ); fi
sh "$ROOT/tools/check-version-labels.sh" "$OUT"
echo "card layout written to $OUT"
echo "next: copy to card, Yes boot: supervisor /run, direct stock launch with helper (docs/INSTALL.md)."
