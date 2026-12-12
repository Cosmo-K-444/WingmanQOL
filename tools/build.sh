#!/bin/sh
# WingmanQOL build. Uses an aarch64 cross compiler when one is present
# (aarch64-linux-gnu-g++ or zig), otherwise builds for the host with a
# clear warning. Never downloads a toolchain.
set -eu
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
JOBS=${JOBS:-2}

if command -v aarch64-linux-gnu-g++ >/dev/null 2>&1; then
  echo "build: aarch64 cross build with aarch64-linux-gnu-g++"
  cmake -S "$ROOT/mod" -B "$ROOT/build-aarch64" \
    -DCMAKE_SYSTEM_NAME=Linux -DCMAKE_SYSTEM_PROCESSOR=aarch64 \
    -DCMAKE_CXX_COMPILER=aarch64-linux-gnu-g++ \
    -DCMAKE_C_COMPILER=aarch64-linux-gnu-gcc
  cmake --build "$ROOT/build-aarch64" -j"$JOBS"
  echo "build: mod library at build-aarch64/libwingmanqol.so"
elif command -v zig >/dev/null 2>&1; then
  echo "build: aarch64 cross build with zig c++"
  cmake -S "$ROOT/mod" -B "$ROOT/build-aarch64" \
    -DCMAKE_SYSTEM_NAME=Linux -DCMAKE_SYSTEM_PROCESSOR=aarch64 \
    -DCMAKE_CXX_COMPILER="zig;c++;-target;aarch64-linux-gnu" \
    -DCMAKE_C_COMPILER="zig;cc;-target;aarch64-linux-gnu"
  cmake --build "$ROOT/build-aarch64" -j"$JOBS"
  echo "build: mod library at build-aarch64/libwingmanqol.so"
else
  echo "WARNING: no aarch64 cross compiler found (aarch64-linux-gnu-g++ or zig)."
  echo "WARNING: building for the host only. This build CANNOT run on the unit."
  echo "WARNING: host build is for unit tests and the mock service."
  cmake -S "$ROOT/mod" -B "$ROOT/build-host"
  cmake --build "$ROOT/build-host" -j"$JOBS"
  echo "build: running unit tests"
  "$ROOT/build-host/wingman-tests"
  sh "$ROOT/tests/mod/test_supervisor.sh"
  echo "build: host build and tests passed"
fi
