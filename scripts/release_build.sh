#!/usr/bin/env bash
# Builds what a release publishes, from a checkout of the repository at a tag (docs/milestones/R1.md).
# Usage: scripts/release_build.sh <checkout> <out folder>
#   <checkout>   a clone with its tags, at the commit to release: its own sources are built, by its own
#                build (idf/build.sh), and signed with this copy's tools.
# The signing key is read from $RORO_OTA_KEY (a file), as scripts/make_ota.py does.
# Out: roro9stack-<version>.ota (signed, checked), -factory.bin (USB), .elf.gz (to decode crashes),
#      SHA256SUMS, and notes.md for the release's text.
set -euo pipefail
SRC="$(cd "$1" && pwd)"
mkdir -p "$2"
OUT="$(cd "$2" && pwd)"
TOOLS="$(cd "$(dirname "$0")" && pwd)"

VERSION="$(git -C "$SRC" describe --tags --always --dirty)"
case "$VERSION" in
    *-dirty) echo "release: $SRC has uncommitted changes ($VERSION)" >&2; exit 1 ;;
esac
git -C "$SRC" describe --tags --exact-match >/dev/null 2>&1 || { echo "release: $VERSION is not a tag" >&2; exit 1; }

# The firmware is built by the checkout's own build (idf/build.sh, ADR 0013). A tag from before it was
# built with PlatformIO: release it with the tools of its time (a checkout of v0.30.0's scripts/).
[ -x "$SRC/idf/build.sh" ] || { echo "release: $VERSION has no idf/build.sh: it predates the ESP-IDF build (ADR 0013)" >&2; exit 1; }
# --release: RORO_RELEASE_BUILD, a release may only transmit 10% of the time; any other cap doesn't
# compile (M5, Q305). The checkout is fresh: its build folder starts from nothing.
"$SRC/idf/build.sh" --release build
"$SRC/idf/build.sh" --release merge-bin -o roro9stack.factory.bin

BUILD="$SRC/idf/build-release"
NAME="roro9stack-$VERSION"
"$TOOLS/make_ota.py" "$BUILD/roro9stack.bin" "$VERSION" "$OUT/$NAME.ota"
# A wrong key must stop the release here, not on a device: checked against the public key the
# sources being built carry.
"$TOOLS/ota_verify.py" "$OUT/$NAME.ota" "$SRC/keys/ota-public.pem"
cp "$BUILD/roro9stack.factory.bin" "$OUT/$NAME-factory.bin"
gzip -9 -c "$BUILD/roro9stack.elf" > "$OUT/$NAME.elf.gz"
(cd "$OUT" && sha256sum "$NAME.ota" "$NAME-factory.bin" "$NAME.elf.gz" > SHA256SUMS)

# The release's text: what the tag says, then what went in since the tag before. The tag is made with
# --cleanup=verbatim, or git drops its Markdown headings as comments (v0.31.0's did).
PREVIOUS="$(git -C "$SRC" describe --tags --abbrev=0 "$VERSION^" 2>/dev/null || true)"
{
    git -C "$SRC" tag -l --format='%(contents)' "$VERSION" | sed -e '/^-----BEGIN PGP/,$d'
    echo
    echo "## Files"
    echo
    echo "- \`$NAME.ota\`: the signed Update File. Copy it to \`/updates\` on the SD card and install it from Settings > System > Firmware or the Storage App, or push it over Wi-Fi with \`scripts/ota_push.py\`."
    echo "- \`$NAME-factory.bin\`: the whole flash image, for a first install over USB at offset 0."
    echo "- \`$NAME.elf.gz\`: the symbols, to decode a crash report from this build."
    echo "- \`SHA256SUMS\`: checksums of the three."
    if [ -n "$PREVIOUS" ]; then
        echo
        echo "## Changes since $PREVIOUS"
        echo
        git -C "$SRC" log --no-merges --format='- %s' "$PREVIOUS..$VERSION"
    fi
} > "$OUT/notes.md"
echo "$VERSION" > "$OUT/version"
ls -l "$OUT"
