#!/usr/bin/env bash
# The sources of the libraries built by our own components/ (their CMakeLists.txt), at the versions
# platformio.ini pins, into idf/third_party/ (git ignores it).
set -euo pipefail
cd "$(dirname "$0")"
mkdir -p third_party

fetch() {  # name repository tag
    if [ -d "third_party/$1" ]; then
        [ "$(git -C "third_party/$1" describe --tags --exact-match 2>/dev/null)" = "$3" ] && return
        rm -rf "third_party/$1"
    fi
    git -c advice.detachedHead=false clone -q --depth 1 --branch "$3" "$2" "third_party/$1"
}

fetch RadioLib https://github.com/jgromes/RadioLib.git 7.8.1
fetch M5Cardputer https://github.com/m5stack/M5Cardputer.git 1.1.1
fetch LibSSH-ESP32 https://github.com/ewpa/LibSSH-ESP32.git 5.10.0
fetch wireguard https://github.com/esphome-libs/wireguard.git v0.4.8
