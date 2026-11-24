#!/usr/bin/env bash
# Builds the firmware with ESP-IDF 6.1.1, in Espressif's image (idf/README.md).
# Usage: idf/build.sh [--release|--airtime-test] [idf.py arguments]     default: build
#   --release        a release: its radio can't be built to transmit more than 10% of the time (M5, Q305)
#   --airtime-test   development only: the cap at 0.1% of the hour, to see it reached (idf/CMakeLists.txt)
# Each kind builds in a folder of its own: idf/build, idf/build-release, idf/build-airtime-test, each
# with its resolved sdkconfig. Out: roro9stack.bin (what make_ota.py signs), roro9stack.elf, and the
# bootloader and partition table that `idf.py merge-bin` joins into one image for USB.
# The version (`git describe`) is written before each build; each build's ELF is kept in idf/elves/,
# named by version and the first 16 hex digits of its SHA-256 (the core dump names the crashed firmware
# by the same digest), so a crash can be decoded after later builds (scripts/decode_backtrace.sh).
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
VARIANT=dev
case "${1:-}" in
    --release) VARIANT=release; shift ;;
    --airtime-test) VARIANT=airtime-test; shift ;;
esac
BUILD=build
[ "$VARIANT" = dev ] || BUILD="build-$VARIANT"

source "$ROOT/scripts/_docker.sh"
DOCKER_EXTRA=(${RORO_IDF_DOCKER_EXTRA:-})  # flash.sh: the serial port
"$ROOT/idf/fetch_sources.sh"

# Written only when it changes: one file reads it (lib/version/src/version.cpp), and an unchanged version
# rebuilds nothing (issue #74).
VERSION="$(git -C "$ROOT" describe --tags --always --dirty 2>/dev/null || echo unknown)"
HEADER="$ROOT/lib/version/src/version_generated.h"
TEXT="#define RORO_VERSION \"$VERSION\""
[ "$(cat "$HEADER" 2>/dev/null)" = "$TEXT" ] || echo "$TEXT" > "$HEADER"

# ESP-IDF reads sdkconfig.defaults only to make a build folder's sdkconfig, when there is none: changed,
# the sdkconfig is made again from it (and checked, idf/CMakeLists.txt).
USED="$ROOT/idf/$BUILD/sdkconfig.defaults.used"
FRESH=()
if ! cmp -s "$ROOT/idf/sdkconfig.defaults" "$USED"; then
    rm -f "$ROOT/idf/$BUILD/sdkconfig"
    FRESH=(reconfigure)
fi
run_in_idf bash -c 'git config --global --add safe.directory "*" && cd idf && idf.py -B "$0" -D SDKCONFIG="$PWD/$0/sdkconfig" -D RORO_VARIANT="$1" "${@:2}"' \
    "$BUILD" "$VARIANT" "${FRESH[@]}" "${@:-build}"
cp "$ROOT/idf/sdkconfig.defaults" "$USED"

ELF="$ROOT/idf/$BUILD/roro9stack.elf"
if [ -f "$ELF" ]; then
    DIGEST="$(sha256sum "$ELF" | cut -c1-16)"
    mkdir -p "$ROOT/idf/elves"
    [ -f "$ROOT/idf/elves/$VERSION.$DIGEST.elf" ] || cp "$ELF" "$ROOT/idf/elves/$VERSION.$DIGEST.elf"
fi
