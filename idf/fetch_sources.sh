#!/usr/bin/env bash
# The sources of the libraries built by our own components/ (their CMakeLists.txt), at the versions
# we pin, into idf/third_party/ (git ignores it).
set -euo pipefail
cd "$(dirname "$0")"
mkdir -p third_party

# Our fixes to a library, if it has any, are patches/<name>/*.patch, applied in order after the clone. A clone
# remembers which it has (.roro-patches, their checksum): a new or changed patch makes a fresh one.
shopt -s nullglob
fetch() {  # name repository tag
    local want sum="" patches=(patches/"$1"/*.patch)
    if (( ${#patches[@]} )); then sum=$(cat "${patches[@]}" | sha256sum | cut -c1-16); fi
    want="$3 $sum"
    if [ -d "third_party/$1" ]; then
        [ "$(cat "third_party/$1/.roro-patches" 2>/dev/null)" = "$want" ] && return
        rm -rf "third_party/$1"
    fi
    git -c advice.detachedHead=false clone -q --depth 1 --branch "$3" "$2" "third_party/$1"
    for patch in "${patches[@]}"; do
        git -C "third_party/$1" apply "$(pwd)/$patch"
    done
    echo "$want" > "third_party/$1/.roro-patches"
}

fetch RadioLib https://github.com/jgromes/RadioLib.git 7.8.1
fetch libssh https://gitlab.com/libssh/libssh-mirror.git libssh-0.12.2
fetch wireguard https://github.com/esphome-libs/wireguard.git v0.4.8
# M5GFX and M5Unified are used in place (main/idf_component.yml, override_path): asked for by git tag,
# the component manager still took M5GFX 0.3.0 from the registry for M5Unified's ">=0.2.31".
fetch m5stack__m5gfx https://github.com/m5stack/M5GFX.git 0.2.33
fetch m5stack__m5unified https://github.com/m5stack/M5Unified.git 0.2.26
