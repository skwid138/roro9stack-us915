#!/usr/bin/env bash
# Local CI: run the host unit tests (PlatformIO, `native`), then build the firmware (ESP-IDF, idf/build.sh).
# Usage: scripts/ci.sh [tests|builds]   one half only; both by default
set -euo pipefail
source "$(dirname "$0")/_docker.sh"
DOCKER_EXTRA=()

tests() { run_in_container bash -c 'git config --global --add safe.directory "$PWD" && pio test -e native'; }
builds() { "$ROOT/idf/build.sh"; }

case "${1:-all}" in
    tests) tests ;;
    builds) builds ;;
    all) tests && builds ;;
    *) echo "Usage: scripts/ci.sh [tests|builds]" >&2; exit 1 ;;
esac
