#!/usr/bin/env bash
# Build and flash the firmware over USB, then open the serial monitor (ESP-IDF's: Ctrl+] leaves it).
# Usage: scripts/flash.sh [--debug] [port]   USB (default: the first Espressif device found)
#        scripts/flash.sh --ota [host]       Wi-Fi: build, sign and push a Firmware Update
#                                            (host: the device's IP from Settings > System > Firmware, or $RORO_OTA_HOST)
# RORO_VARIANT=airtime-test: the 0.1% cap, development only (idf/CMakeLists.txt, M5, Q305).
# --debug (USB only): once flashed, switches the Debug Console on and gives it the token in
#   ~/.config/roro9stack/debug-token, over the serial port (ADR 0010, Q192), so scripts/rdbg.py works
#   at once. The settings survive later updates: it is needed once for a device, not at each flash.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
VARIANT=()
BUILD=build
case "${RORO_VARIANT:-dev}" in
    dev) ;;
    airtime-test) VARIANT=(--airtime-test); BUILD=build-airtime-test ;;
    *) echo "flash.sh: RORO_VARIANT is dev or airtime-test (a release is built by CI)" >&2; exit 1 ;;
esac
PROVISION=
if [ "${1:-}" = "--debug" ]; then
    PROVISION=1
    shift
fi

if [ "${1:-}" = "--ota" ]; then
    [ -z "$PROVISION" ] || echo "flash.sh: --debug does nothing over Wi-Fi: the console's setting stays as it is on the device" >&2
    HOST="${2:-${RORO_OTA_HOST:-}}"
    [ -n "$HOST" ] || { echo "Usage: scripts/flash.sh --ota <device IP> (or set RORO_OTA_HOST)" >&2; exit 1; }
    "$ROOT/idf/build.sh" "${VARIANT[@]}" | tail -3
    VERSION="$(git -C "$ROOT" describe --tags --always --dirty)"
    OUT="$ROOT/idf/$BUILD/roro9stack-$VERSION.ota"
    "$ROOT/scripts/make_ota.py" "$ROOT/idf/$BUILD/roro9stack.bin" "$VERSION" "$OUT"
    exec "$ROOT/scripts/ota_push.py" "$OUT" "$HOST"
fi
PORT="${1:-$(readlink -f /dev/serial/by-id/*Espressif* 2>/dev/null | head -1)}"
[ -n "$PORT" ] || { echo "No Cardputer found on USB (is it plugged in / attached to the VM?)" >&2; exit 1; }
docker rm -f roro9stack-serial >/dev/null 2>&1 || true  # a serial log would hold the port
GROUP="$(stat -c %g "$PORT")"

if [ -z "$PROVISION" ]; then
    RORO_IDF_DOCKER_EXTRA="--device $PORT --group-add $GROUP -it" "$ROOT/idf/build.sh" "${VARIANT[@]}" -p "$PORT" flash monitor
    exit
fi
RORO_IDF_DOCKER_EXTRA="--device $PORT --group-add $GROUP" "$ROOT/idf/build.sh" "${VARIANT[@]}" -p "$PORT" flash
# The token is read from the environment inside the container (_docker.sh passes it), so it is on no
# command line of the host; serial_log.py prints what the device says, not what it sends. It finds the
# port by its name, and follows it when the device re-enumerates after the flash.
source "$ROOT/scripts/_docker.sh"
DOCKER_EXTRA=(--group-add "$GROUP" --privileged -v /dev:/dev)
run_in_idf bash -c 'python scripts/serial_log.py 8 sleep:4 "debug token $RORO_DEBUG_TOKEN" "debug on"'
RORO_IDF_DOCKER_EXTRA="--device $PORT --group-add $GROUP -it" "$ROOT/idf/build.sh" "${VARIANT[@]}" -p "$PORT" monitor
