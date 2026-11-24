+++
title = "What it is built on"
description = "The framework and the libraries under the firmware, which versions are pinned and why, how they depend on one another, and where the fragile parts are."
weight = 4
[extra]
tag = "Build"
diagrams = true
+++

The firmware is built by **ESP-IDF 6.1.1**, Espressif's own framework, with **no Arduino** ([ADR 0013](/dev/decisions/0013-esp-idf-without-arduino/)): **six libraries** built from source at pinned tags, **two pieces of code kept in the repository**, and **our own layer** over ESP-IDF where Arduino used to be. Everything that goes into the firmware is pinned: ESP-IDF and its toolchain by the Docker image's tag, the libraries by [`idf/fetch_sources.sh`](https://git.twis.la/twisla/roro9stack/src/branch/main/idf/fetch_sources.sh) and [`idf/main/idf_component.yml`](https://git.twis.la/twisla/roro9stack/src/branch/main/idf/main/idf_component.yml), each at an exact version. A fresh checkout builds the firmware from the same sources as the last release. Only the host tests' tools are unpinned: PlatformIO, installed at its latest, and its Unity.

{{ diagram(src="layers.svg", min_width=580, caption="The layers, top to bottom. Our code goes through src/platform/ for most of what Arduino did, and calls ESP-IDF directly elsewhere.") }}

## The framework

ESP-IDF 6.1.1 comes in **Espressif's Docker image**, `espressif/idf:v6.1.1`, with the **Xtensa GCC 15.2 toolchain**, CMake, Ninja, esptool, GDB and the serial monitor. [`idf/build.sh`](https://git.twis.la/twisla/roro9stack/src/branch/main/idf/build.sh) runs `idf.py` in it, so building needs nothing but Docker. The firmware uses, among others: FreeRTOS tasks and semaphores, the heap, `esp_ota_ops` and `esp_partition` (the update slots), `esp_core_dump` (crash reports), lwIP (sockets, DNS, interfaces, SNTP), `esp_wifi` and `esp_netif`, mbedTLS 3.6.6 (TLS, certificates, the updates' signatures), NimBLE (Bluetooth), the HTTP server (Web Share), FatFs over the SD-over-SPI driver, NVS, and the drivers for SPI, GPIO, the UART, the ADC, RMT (the LED), the temperature sensor and the USB serial port.

### Our layer in Arduino's place

What Arduino gave is in [`src/platform/`](https://git.twis.la/twisla/roro9stack/src/branch/main/src/platform), about 3,500 lines of ours, each module small and over one part of ESP-IDF: the start-up and the loop task with its watchdog, the clock, `Out` and the text helpers (in `Print` and `String`'s place), the USB console, the card and its `File`, the SPI bus the card and the radio share, RadioLib's hardware layer, Wi-Fi, TCP and TLS clients (TLS in the steps Arduino's `ssl_client` took), the Bluetooth link on NimBLE's own API, settings on NVS. [`idf/README.md`](https://git.twis.la/twisla/roro9stack/src/branch/main/idf/README.md) maps each to what it replaced.

### Our settings

ESP-IDF's settings are [`idf/sdkconfig.defaults`](https://git.twis.la/twisla/roro9stack/src/branch/main/idf/sdkconfig.defaults): those that differ from ESP-IDF's defaults, and ours written out even where they are the default, so that a new ESP-IDF can't change them unseen. Each says why. Arduino-ESP32's own settings were kept at first and gone through since: those nothing here needs are back at ESP-IDF's defaults (319 KB off the image), and two that held something up unseen are now ours, PPP (esp_netif's data slot, without which WireGuard's start crashed) and skipping validation after deep sleep (what the bootloader devices already have expects). Much of the memory work sits there:

- **TLS buffers** taken for each record as it comes or goes, at most 16 KB in and 4 KB out, and the CA chain and the configuration freed once a connection is up ([ADR 0006](/dev/decisions/0006-framework-rebuilt-for-smaller-tls-buffers/)).
- **Smaller stacks** for the esp_timer and FreeRTOS timer tasks, and **less code in IRAM**, the internal RAM the heap doesn't get (milestone [M6](/dev/milestones/m6/)).
- **Wi-Fi's send buffers** taken when sending rather than held from the start, and fewer receive buffers.
- **NimBLE trimmed** to a companion's needs, its controller run from flash ([ADR 0012](/dev/decisions/0012-bluetooth-from-flash-chosen-at-boot/)).

ESP-IDF's settings tool drops a setting whose dependencies aren't met without a word, so [`idf/check_sdkconfig.py`](https://git.twis.la/twisla/roro9stack/src/branch/main/idf/check_sdkconfig.py) **fails the build** when one asked for doesn't hold in the resolved configuration. ESP-IDF reads the file only to make a build folder's configuration; `idf/build.sh` makes it again whenever the file changes, so a change applies at the next build, in seconds.

## The libraries built from source

| Library | Pinned at | What for | Built by |
|---|---|---|---|
| **M5Unified** | 0.3.0 | The board's start-up, the speaker, the IMU, the internal I2C bus (the keyboard, the radio cap's expander) | its own build file |
| **M5GFX** | 0.3.0 | The screen's driver and drawing; our widget kit is on it ([ADR 0002](/dev/decisions/0002-own-widget-kit-on-m5gfx/)) | its own build file |
| **RadioLib** | 8.0.0 | The SX1262 LoRa radio: the scanner and the mesh | ours, without its hardware layers: `src/platform/radio_hal` is the one used |
| **WireGuard** (esphome) | 0.4.8 | The WireGuard VPN | ours, on Espressif's libsodium |
| **libssh** | 0.12.2 | The SSH and SCP clients | ours, from Espressif's port ([ADR 0013](/dev/decisions/0013-esp-idf-without-arduino/), *Later*): its mbedTLS 4 support patched in, without its own copies of curve25519 and Ed25519, its constant tables in flash, 4 KB packets and an 8 KB window |
| **libsodium** (Espressif) | 1.0.22~1 | Ed25519 and X25519 for SSH, WireGuard and MeshCore, and random numbers | ESP-IDF's component manager |

M5Unified and M5GFX run without `ARDUINO` defined, a path their authors test less. 0.3.0 of both made rotation 0 the board's upright position, where it was 1 on the Cardputer (2026-11-24: `setRotation(0)` in `src/main.cpp`; 0.3.0 had drawn the screen turned a quarter on 2026-11-10, before that was known). They are used from their tags in place (`override_path`), since M5Unified's own request for M5GFX would bring one from the registry whatever else was asked. The other three are built by our own files in `idf/components/`, on sources `idf/fetch_sources.sh` clones at their tags.

There is **one libsodium**, Espressif's: ESP-IDF refuses two components of that name, and libssh's own copies of the same functions are left out of its build.

## Kept in the repository

- **[`lib/meshcore_upstream`](https://git.twis.la/twisla/roro9stack/src/branch/main/lib/meshcore_upstream)**: [MeshCore](https://github.com/meshcore-dev/MeshCore)'s protocol core, MIT-licensed, **copied unchanged** at a pinned commit but for three fixes from upstream's dev branch listed in its `PATCHES.md` (1.10.0, `81dbae5`; [ADR 0011](/dev/decisions/0011-the-mesh-speaks-meshcore/)). Upstream builds it with three more libraries (rweather/Crypto, orlp/ed25519, densaugeo/base64); its `port/` folder gives the same names on what the firmware already has (our SHA-256 and AES-128, and libsodium), plus a small base64 decoder of its own. Its files still include `Arduino.h` and `Stream.h`: `arduino_shim/` stands in for them, in the firmware and the host tests alike. Only the protocol is used, not upstream's boards, radios or companion protocol.
- **[`src/platform/keyboard`](https://git.twis.la/twisla/roro9stack/src/branch/main/src/platform/keyboard)**: the keyboard code of M5Stack's M5Cardputer library, 1.1.1 (MIT), with its copy of Adafruit's TCA8418 driver (BSD): the key map and the modifiers as they were, its interrupt on ESP-IDF's GPIO. The rest of M5Cardputer was a thin start-up over M5Unified, which `src/platform/cardputer` does.

The other folders of `lib/` are our own code (the Gemini client, IRC, the mesh, updates, the widget kit and more). `lib/meshtastic` is our reading of Meshtastic's packet header, presets and default channel, for the LoRa scanner and the console's packet list: the mesh speaks MeshCore.

## The tests and the tools

- **The host tests** (`native` environment) are the one thing PlatformIO still does: **Unity**, built with the container's GCC, Debian's **libsodium** (`libsodium-dev`) linked in. `native-coverage` builds the same tests with **gcov** and reports with **gcovr**.
- **Docker**, two images. Espressif's `espressif/idf:v6.1.1` builds the firmware and has the tools to flash it, watch its serial port and decode its crashes; about 13 GB on disk. Ours, `roro9stack-build`, is `python:3.12-slim` with GCC, PlatformIO, gcovr, git and libsodium, for the host tests. Their downloads are kept in the `roro9stack-idf-cache` and `roro9stack-pio` volumes ([Build, test and release](/dev/build/build-and-test/)).
- **CI** runs on **Gitea Actions**, in two jobs: the checks, the host tests and their coverage in a plain `python:3.12-slim`; then, on a pull request or a tag, the firmware in Espressif's image. On a tag the firmware is built clean, signed and published as a release ([ADR 0008](/dev/decisions/0008-ci-signs-releases/)). A change to the site or the documents only runs the site's workflow.
- **This site** is built by **Zola** 0.22.0, pinned by its checksum in CI. `site/tools/gen_dev_docs.py` writes its generated pages from the repository's documents, `src/main.cpp` and the key tables; they are committed, and CI fails when one is out of date. `site/tools/check_site.py` checks the built site.

## Where it is fragile

1. **Our layer.** What Arduino did over years of other people's use, `src/platform/` has done since November 2026. Its first days by hand found the USB console's line endings wrong; a behaviour Arduino gave without our knowing may still be missing somewhere seldom used. A fault that looks like a library's may be ours.
2. **ESP-IDF 5.5's dynamic TLS buffers.** A server that split one handshake message over several records overflowed the heap and restarted the device, and so could anyone between the device and a server, such as a hostile Wi-Fi network. ESP-IDF fixed it on its master branch; no release branch has it yet. Since 2026-11-24 the firmware carries that fix, and one of ours, as patches (`idf/patches/esp-idf`, applied to a copy in the build folder), so such a handshake now fails instead ([ADR 0006](/dev/decisions/0006-framework-rebuilt-for-smaller-tls-buffers/)). The three capsules that send their handshake in 512-byte records still can't be read, and are refused by name with words that say why (`lib/net/src/tls_blocklist.cpp`). When an ESP-IDF release brings the fix, the patches go.
3. **The M5 libraries.** They move fast, and run here without Arduino: 0.3.0 turned the screen a quarter, and changed how the board is recognised. Raise their pins on purpose, and look at the screen, the keys and the sound.
4. **Settings that hold something up unseen.** PPP isn't used, yet WireGuard needs it on (see above). A setting that looks unused may still be one of these: take one out only with the VPN, Bluetooth, the card and an update tried on the device. Probation rolls a build that fails to start back by itself.
5. **MeshCore.** It is copied unchanged but for the fixes `PATCHES.md` lists, so updating it is a copy, not a merge: copy the files its README lists from the new commit, drop the fixes it now has, read upstream's changes, check that `port/` still covers what the files include, and run the host tests; `test_meshcore_upstream` holds the port to upstream's own results.
