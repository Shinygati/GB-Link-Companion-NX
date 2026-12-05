#!/bin/bash
# Builds build-hen/switch/mgba.nro, mGBA for Switch 2 homebrew, with the devkit
# in DEVKITPRO. Arguments are passed on to make. BUILD_DIR names another build
# folder.
set -euo pipefail
cd "$(dirname "$0")/../../.."
export DEVKITPRO=${DEVKITPRO:-/opt/devkitpro}
[ -f "$DEVKITPRO/libounce/switch2_rules" ] || { echo "The devkit (libounce) isn't in $DEVKITPRO" >&2; exit 1; }
build=${BUILD_DIR:-build-hen}

if [ ! -f "$build/Makefile" ]; then
    # CMake 4 refuses projects that declare a minimum below 3.5 (mGBA says 3.1)
    cmake -S . -B "$build" -DCMAKE_TOOLCHAIN_FILE=src/platform/switch/CMakeToolchain-hen.txt \
        -DCMAKE_POLICY_VERSION_MINIMUM=3.5 -DCMAKE_BUILD_TYPE=Release
fi
make -C "$build" -j"$(sysctl -n hw.ncpu 2>/dev/null || nproc)" "$@"
