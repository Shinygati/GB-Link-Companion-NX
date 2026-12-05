#!/bin/bash
# Builds build-switch1/switch/mgba.nro, GB-Link Companion for Switch 1 (Atmosphere homebrew, libnx),
# with devkitPro in DEVKITPRO. Arguments are passed on to make.
set -euo pipefail
cd "$(dirname "$0")/../../.."
export DEVKITPRO=${DEVKITPRO:-/opt/devkitpro}
build=${BUILD_DIR:-build-switch1}
if [ ! -f "$build/Makefile" ]; then
    cmake -S . -B "$build" -DCMAKE_TOOLCHAIN_FILE=src/platform/switch/CMakeToolchain-gblink.txt \
        -DCMAKE_POLICY_VERSION_MINIMUM=3.5 -DCMAKE_BUILD_TYPE=Release
fi
make -C "$build" -j"$(sysctl -n hw.ncpu 2>/dev/null || nproc)" "$@"
