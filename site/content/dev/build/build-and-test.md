+++
title = "Build, test and release"
description = "Docker is the only tool you need. How the firmware is built, how the host tests run, and what CI does on a pull request and on a tag."
weight = 1

[extra]
docs = true
source = "README.md"
tag = "Build"
+++
## Requirements

Only **Docker** is needed. The firmware is built by **ESP-IDF 6.1.1** in Espressif's own image (`espressif/idf:v6.1.1`, about 13 GB on disk once pulled), with no Arduino (ADR 0013); the host tests run with PlatformIO in a small image of ours (`docker/`). Their downloads are kept in the `roro9stack-idf-cache` and `roro9stack-pio` Docker volumes.

## Build and test (local CI)

```sh
scripts/ci.sh
```

This runs the host-side unit tests (`test/`, `native` environment), then builds the firmware (`idf/build.sh`). The output is `idf/build/roro9stack.bin`, the image a Firmware Update carries; `idf/build.sh merge-bin` joins it with the bootloader and partition table into one image for USB. `idf/README.md` says how the build is put together, and what each part of `src/platform/` stands in for.

`scripts/make_icons.py` turns the Launcher's icons (`assets/icons/<App id>.png`, and `folder-<id>.png` for its folders, 16 × 16, one colour, drawn at 2x or 3x) into the arrays in `src/ui/icons.cpp`; run it after changing a picture. CI fails when the two don't match.

`scripts/coverage.sh` runs the same tests with coverage counters and writes a line-by-line report to `.pio/coverage/index.html`. The badge above is its figure for `main`: the share of the lines of `lib/` that the host tests run. `lib/` is the logic that compiles on a PC; `src/` (the Apps, the Services, everything that needs the device) has no host tests and isn't in that figure.

ESP-IDF's settings are `idf/sdkconfig.defaults`, each with its reason; the build fails on one that Kconfig doesn't apply. The first build after a fresh checkout takes a few minutes; later builds take seconds when little has changed. `idf/build.sh --release` builds a release (its radio capped at 10% of the time, M5) in `idf/build-release/`.

## CI and releases

Gitea Actions (`.gitea/workflows/ci.yml`, docs/milestones/R1.md) runs the host tests on every push to `main`, and on a pull request also builds the firmware: changes reach `main` through pull requests. Pushing a tag `v*` runs all of it and publishes a release on Gitea with:

- `roro9stack-<version>.ota`, the signed Update File;
- `roro9stack-<version>-factory.bin`, the whole flash image for a first install over USB;
- `roro9stack-<version>.elf.gz`, to decode crash reports from that build;
- `SHA256SUMS`.

The release's text is the tag's message, then the files and the commits since the tag before. Its first line is what a device says when it finds the release. Make the tag annotated and verbatim: `git tag -a v0.31.0 --cleanup=verbatim -F notes.md`. Without `--cleanup=verbatim`, git drops every line that starts with `#`, so a Markdown heading disappears; v0.31.0's lost all of them, and its release text was put back on Gitea by hand.

CI signs with the project's key, held as a repository secret (ADR 0008). There is one firmware: the Debug Console is in every build, switched off until its owner switches it on (ADR 0010).

`scripts/ota_verify.py <file.ota>` checks an Update File on a PC the way a device does. `scripts/release_build.sh` and `scripts/release_publish.py` are what the workflow runs; they work the same by hand.
