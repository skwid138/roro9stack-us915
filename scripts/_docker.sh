# Shared helper: run a command in one of the two build containers. No toolchain is needed on the host.
#   run_in_container   the host tests' image (docker/Dockerfile): PlatformIO and gcc, the checkout at /work,
#                      PlatformIO's packages in the roro9stack-pio volume.
#   run_in_idf         Espressif's ESP-IDF image: the firmware's build, its tools (esptool, the monitor,
#                      addr2line, GDB, esp-coredump, pyserial); the checkout at /project, the component
#                      manager's downloads and ccache in the roro9stack-idf-cache volume.
# With RORO_NO_DOCKER set, the caller is in such a container already (a CI job): the command runs
# right here, in the checkout.
# The callers set DOCKER_EXTRA (an array) for docker run's options of their own.
IMAGE=roro9stack-build
IDF_IMAGE=espressif/idf:v6.1.1
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"

# The Debug Console token of the developer's device (ADR 0010): made once, kept with the OTA key, never
# committed and never compiled in. scripts/flash.sh --debug gives it to a device over USB, and
# scripts/rdbg.py answers the device's challenge with it.
DEBUG_TOKEN_FILE="$HOME/.config/roro9stack/debug-token"
if [ ! -s "$DEBUG_TOKEN_FILE" ]; then
    mkdir -p "$(dirname "$DEBUG_TOKEN_FILE")"
    (umask 077 && od -An -tx1 -N16 /dev/urandom | tr -d ' \n' > "$DEBUG_TOKEN_FILE")
fi

run_in_container() {
    if [ -n "${RORO_NO_DOCKER:-}" ]; then
        (cd "$ROOT" && RORO_DEBUG_TOKEN="$(cat "$DEBUG_TOKEN_FILE")" "$@")
        return
    fi
    docker build -q -t "$IMAGE" "$ROOT/docker" >/dev/null
    docker run --rm \
        -u "$(id -u):$(id -g)" -e HOME=/tmp \
        -e RORO_DEBUG_TOKEN="$(cat "$DEBUG_TOKEN_FILE")" \
        -v "$ROOT:/work" \
        -v roro9stack-pio:/pio \
        "${DOCKER_EXTRA[@]}" \
        "$IMAGE" "$@"
}

# ESP-IDF's environment (export.sh) set up as the image's entrypoint does, its report shown only if it
# fails: it would mix with what the command prints. A CI job in that image does it once.
run_in_idf() {
    if [ -n "${RORO_NO_DOCKER:-}" ]; then
        (cd "$ROOT" && RORO_DEBUG_TOKEN="$(cat "$DEBUG_TOKEN_FILE")" "$@")
        return
    fi
    docker run --rm \
        -u "$(id -u):$(id -g)" -e HOME=/tmp \
        -e RORO_DEBUG_TOKEN="$(cat "$DEBUG_TOKEN_FILE")" \
        -e IDF_COMPONENT_CACHE_PATH=/cache/components \
        -e IDF_CCACHE_ENABLE=1 -e CCACHE_DIR=/cache/ccache \
        -v "$ROOT:/project" -w /project \
        -v roro9stack-idf-cache:/cache \
        "${DOCKER_EXTRA[@]}" \
        --entrypoint bash "$IDF_IMAGE" \
        -c '. "$IDF_PATH/export.sh" >/tmp/export.log 2>&1 || { cat /tmp/export.log >&2; exit 1; }; exec "$@"' bash "$@"
}
