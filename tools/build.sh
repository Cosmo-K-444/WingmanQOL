#!/bin/sh
# WingmanQOL build. Uses an aarch64 cross compiler when one is present
# (aarch64-linux-gnu-g++, zig on PATH, $ZIG, or a zig tarball extracted
# under ~/workspace/tools/zig-*/), otherwise builds for the host with a
# clear warning. Never downloads a toolchain.
# Toolchain used for the first card package: official Zig 0.17.1
# x86_64-linux tarball from ziglang.org, sha256 verified against the
# published index, extracted to ~/workspace/tools/.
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
else
  ZIG_BIN=${ZIG:-}
  if [ -z "$ZIG_BIN" ] && command -v zig >/dev/null 2>&1; then ZIG_BIN=zig; fi
  if [ -z "$ZIG_BIN" ]; then
    for cand in "$HOME"/workspace/tools/zig-*/zig; do
      if [ -x "$cand" ]; then ZIG_BIN=$cand; break; fi
    done
  fi
  if [ -n "$ZIG_BIN" ]; then
    echo "build: aarch64 cross build with zig c++ ($ZIG_BIN)"
    # Pin an older glibc so the .so loads on the unit's older userland.
    cmake -S "$ROOT/mod" -B "$ROOT/build-aarch64" \
      -DCMAKE_SYSTEM_NAME=Linux -DCMAKE_SYSTEM_PROCESSOR=aarch64 \
      -DCMAKE_CXX_COMPILER="$ZIG_BIN;c++;-target;aarch64-linux-gnu.2.31" \
      -DCMAKE_C_COMPILER="$ZIG_BIN;cc;-target;aarch64-linux-gnu.2.31"
    cmake --build "$ROOT/build-aarch64" -j"$JOBS"
    echo "build: mod library at build-aarch64/libwingmanqol.so"
    echo "build: running host unit tests"
    cmake -S "$ROOT/mod" -B "$ROOT/build-host" >/dev/null
    cmake --build "$ROOT/build-host" -j"$JOBS"
    "$ROOT/build-host/wingman-tests"
    sh "$ROOT/tests/mod/test_supervisor.sh"
    sh "$ROOT/tests/mod/test_helper_capture.sh" "$ROOT/build-host/libwingman-helper.so"
    echo "build: cross build and host tests passed"
    exit 0
  fi
  echo "WARNING: no aarch64 cross compiler found (aarch64-linux-gnu-g++ or zig)."
  echo "WARNING: building for the host only. This build CANNOT run on the unit."
  echo "WARNING: host build is for unit tests and the mock service."
  cmake -S "$ROOT/mod" -B "$ROOT/build-host"
  cmake --build "$ROOT/build-host" -j"$JOBS"
  echo "build: running unit tests"
  "$ROOT/build-host/wingman-tests"
  sh "$ROOT/tests/mod/test_supervisor.sh"
  sh "$ROOT/tests/mod/test_helper_capture.sh" "$ROOT/build-host/libwingman-helper.so"
  echo "build: host build and tests passed"
fi
