#!/usr/bin/env bash
# The 10% cap can't be changed in a release (M5, Q305): lib/lora/src/airtime_cap.h refuses to compile
# with RORO_RELEASE_BUILD (scripts/release_build.sh) and any other cap, or a MeshCore factor of its own.
# CI runs this, so a change that weakened the guard fails before anything is signed.
set -euo pipefail
cd "$(dirname "$0")/.."
H=lib/lora/src/airtime_cap.h
compiles() { echo '#include "airtime_cap.h"' | g++ -std=gnu++17 -fsyntax-only -I lib/lora/src -x c++ - "$@" 2>/dev/null; }

compiles -DRORO_RELEASE_BUILD || { echo "airtime guard: a release with the 10% cap doesn't compile"; exit 1; }
compiles -DMESH_AIRTIME_CAP_PERMILLE=1 || { echo "airtime guard: a development build can't set another cap"; exit 1; }
for flags in "-DMESH_AIRTIME_CAP_PERMILLE=1" "-DMESH_AIRTIME_CAP_PERMILLE=500" "-DMESH_AIRTIME_FACTOR=1"; do
    if compiles -DRORO_RELEASE_BUILD $flags; then echo "airtime guard: a release compiled with $flags"; exit 1; fi
done
echo "airtime guard: a release transmits at most 10% of the time ($H)"
