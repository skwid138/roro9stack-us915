#!/usr/bin/env bash
# Builds the firmware with ESP-IDF 5.5.5 in Espressif's own image (idf/README.md).
# Usage: idf/build.sh [idf.py arguments]     default: build
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
"$ROOT/idf/fetch_sources.sh"
docker run --rm \
    -u "$(id -u):$(id -g)" -e HOME=/tmp \
    -e IDF_COMPONENT_CACHE_PATH=/cache \
    -v roro9stack-idf-cache:/cache \
    -v "$ROOT:/project" -w /project/idf \
    espressif/idf:v5.5.5 \
    bash -c 'git config --global --add safe.directory "*" && idf.py "$@"' idf.py "${@:-build}"
