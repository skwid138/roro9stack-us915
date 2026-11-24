+++
title = "The firmware is built by ESP-IDF alone, without Arduino"
description = "Up to v0.30.0 the firmware was an Arduino-ESP32 3.3 sketch, built by PlatformIO through pioarduino. Arduino ships ESP-IDF's libraries prebuilt, for every ESP32-S3 board at once, and each thing the firmware needed from ESP-IDF…"
weight = 13

[extra]
docs = true
source = "docs/adr/0013-esp-idf-without-arduino.md"
tag = "ADR 0013"
+++
Up to v0.30.0 the firmware was an Arduino-ESP32 3.3 sketch, built by PlatformIO through pioarduino. Arduino ships ESP-IDF's libraries prebuilt, for every ESP32-S3 board at once, and each thing the firmware needed from ESP-IDF that its build didn't give cost a workaround:

- the framework rebuilt with our settings, about 4 minutes after each change, from a state that lived on in PlatformIO's volume: settings taken out stayed in (ADR 0006, the 2026-11-19 re-check);
- the twelve `--wrap` flags mbedTLS's dynamic buffers need, which ESP-IDF's own build gives and Arduino's prebuilt link flags don't;
- `scripts/ble_controller_flash.py`, rewriting Arduino's link lists so that Bluetooth's controller runs from flash (ADR 0012);
- our own copy of Arduino's SD driver, for one missing byte (ADR 0007);
- `scripts/libssh_filter.py`, and `scripts/check_sdkconfig.py` to catch settings the rebuild dropped.

The owner asked for the control of building on ESP-IDF directly (2026-11-20). A first trial kept Arduino as an ESP-IDF component; the second, kept, has none.

## What it is

The firmware is an ESP-IDF 5.5.5 project in `idf/`, built in Espressif's own Docker image (`idf/build.sh`). Our code calls ESP-IDF, lwIP, mbedTLS and NimBLE directly, through small modules of its own in `src/platform/` (about 3,500 lines): the start-up and loop task, the clock, the USB console, the card (sdspi and FatFs), the shared SPI bus and RadioLib's hardware layer, Wi-Fi, TCP and TLS clients, the Bluetooth link on NimBLE's own API, settings on NVS. `idf/README.md` maps each to what it replaced.

The libraries stay, at the same versions: M5Unified and M5GFX (from their tags, `override_path`), RadioLib, LibSSH-ESP32 and WireGuard (built by our own component files), libsodium (Espressif's). M5Cardputer's keyboard code is copied in (`src/platform/keyboard/`, its MIT licence kept). Upstream MeshCore still includes `Arduino.h` and `Stream.h`: the host tests' stand-ins (`lib/meshcore_upstream/arduino_shim/`) serve the firmware too.

The ESP-IDF settings are `idf/sdkconfig.defaults`: those that differ from ESP-IDF's defaults, ours with their reasons, Arduino's kept as they were. The resolved configuration was compared line by line with what PlatformIO's build resolved: every setting that still exists is the same. The build fails on a setting Kconfig doesn't apply (`idf/check_sdkconfig.py`).

The host tests stay on PlatformIO (`native`): they build `lib/` with the PC's gcc and never needed Arduino.

## Measured (2026-11-20, against v0.30.0-48 built by PlatformIO)

| | Arduino, PlatformIO | ESP-IDF |
|---|---|---|
| Image | 3,155,568 B | 3,016,496 B (−139 KB) |
| Free at rest (VPN, mesh) | 94.8 KB, largest block 42.0 KB | 102.7 KB, largest block 59.4 KB |
| IRC connected | 69.5 KB | 75.4 KB |
| Bluetooth on | 39.6 KB | 51.2 KB |

Checked on the device: everything the firmware did before, by its owner with hands on it for the keyboard, sound, the screen, SSH, pairing with the phone and the USB console (2026-11-23).

## Consequences

- More memory, and a largest free block 17 KB bigger: a TLS record (17 KB in one piece, `lib/net/src/tls_room.h`) fits more often.
- A setting changes at the next build, in seconds. Nothing lives on in a volume: a fresh checkout builds the same firmware.
- What Arduino did, we now do, and its bugs are ours: the USB console's line endings needed two fixes the day it was tried by hand. A behaviour Arduino gave without our knowing it may still be missing somewhere seldom used.
- M5GFX and M5Unified run without `ARDUINO` defined, a path their authors test less. An update of either must be tried on the device: screen, keys, sound.
- Arduino's settings were kept at first, then gone through (2026-11-23): those nothing here needs went back to ESP-IDF's defaults (BLE Mesh, IPv4 forwarding, Wi-Fi's FTM and CSI, IPv6's extras, C++ exceptions and more), the image went from 3,016,795 to 2,720,791 bytes, and free memory at rest (6 minutes after boot, VPN and mesh up) from 102.7 KB to 109.8 KB, the largest block from 59.4 KB to 67.6 KB, 1 KB of it the loop's stack cut to 7 KB. The rest are ours, each with its reason. Two were holding something up unseen: PPP, without which esp_netif takes WireGuard's interface data for its own (the VPN's start crashed, and the update rolled itself back), and skipping validation after deep sleep, which the bootloader devices already have counts on.
- A tag from before this change can't be built by today's CI: its release needs v0.30.0's scripts and PlatformIO.
- A developer pulls a 14 GB image once.
- Supersedes ADR 0007; supersedes in part ADR 0006 (how the settings are applied, not the TLS choices) and ADR 0012 (the link fix, not running the controller from flash or choosing Bluetooth at boot).

## Later (2026-11-24): libssh 0.12.2 in place of LibSSH-ESP32

LibSSH-ESP32 (libssh 0.11.5) doesn't build on ESP-IDF 6, whose mbedTLS 4 keeps the low-level crypto it is written against private, and its maintainer has no port yet (its issue #56). Upstream libssh has one, on its master branch only (commits `ac4b723c` and `4a19e3c7`, by Espressif), which keeps the mbedTLS 3 code too. So the firmware now builds libssh 0.12.2 itself (`idf/components/libssh`), on ESP-IDF 5.5 first, the first step to ESP-IDF 6.1:

- the sources are upstream's tag, cloned by `fetch_sources.sh`; the mbedTLS 4 support and ESP-IDF's build fixes come as patches, as Espressif's port of libssh carries them (github.com/david-cermak/libssh), whose `config.h` and stubs for what ESP-IDF lacks are the starting point of `port/`;
- what LibSSH-ESP32 did for us is ours now: libsodium's Curve25519 and Ed25519 instead of libssh's copies (the device's key is the same one), no-op locks, a fake user whose home has no files, `getnameinfo` for numbers (ESP-IDF 5.5 declares it and has none), packets of 4 KB and an 8 KB window (upstream's would be 256 KB with 4 KB packets: a 200 KB SCP download then took the heap to 13 KB), and the constant tables in flash (the cipher table alone is 7 KB of RAM otherwise);
- the SSH and SCP services tell libssh to read no configuration files, and ask for the pty with no terminal modes: libssh 0.12 sends the local terminal's, and here that is the raw USB console (prompts started where the last line ended).

Measured with Bluetooth off against OpenSSH in a container, three times each: a session costs 51 KB at its peak, as before (58 the first one after a restart: `ssh_init()` keeps 7 KB); a 200 KB SCP download 78 to 79 KB in 2.1 s (79 in 2.6 s before), an upload 72 to 76 in 1.0 s (76). The keys negotiated are curve25519 and chacha20-poly1305, the host key Ed25519. The thresholds stay.

## Later (2026-11-24): ESP-IDF 6.1.1

The firmware moved to ESP-IDF 6.1.1, its latest release, with the libraries at their latest first (libssh 0.12.2, M5GFX and M5Unified 0.3.0, RadioLib 8.0.0, each its own pull request on 5.5.5). ESP-IDF 6 brings mbedTLS 4.1 (PSA crypto), GCC 15.2 and picolibc. What it took here:

- **The image and the pins**: `espressif/idf:v6.1.1` in `scripts/_docker.sh` and CI, `idf: "6.1.1"` in `idf/main/idf_component.yml`.
- **Two settings**: FreeRTOS's and the ring buffer's functions are in flash by default now (`*_IN_IRAM=n`, where `*_PLACE_FUNCTIONS_INTO_FLASH=y` was); memory protection's setting is renamed.
- **The TLS client** (`src/platform/tls.*`): no random generator of its own (mbedTLS 4 takes PSA's, which ESP-IDF starts at boot), SHA-256 through PSA. mbedTLS 4 keeps no server certificate once the handshake is over, and calls no verify callback when nothing is checked, so a connection that pins (Gemini, IRC) checks "optionally" and takes the fingerprint in a verify callback, and the `tls` command copies the chain there to show it (ADR 0006, *Later (2026-11-24, ESP-IDF 6.1.1)*).
- **Three small things**: `<cmath>` in the Games App, `SD_OCR_SDHC_CAP` from `sd_protocol_defs.h`, and libssh without `getpass.c` (termios is off by default; nothing calls it). GCC 15's new warnings in our code were three: `-Wvolatile` (an assignment chain through a `volatile`) and a buffer passed uninitialized where it is never read.

Measured on the device, against 5.5.5, the same commands: with Bluetooth on and the phone connected, **84 KB free, the largest block 42 KB** (57 and 31.7); with it off, 133 and 90 (107 and 61). Where that comes from wasn't pinned down; the static RAM is about the same (113 KB against 110). What things cost didn't change (an update check 32-34 KB, an SSH session 51, an SCP download 76-78), so the thresholds stay: there is more room under them. Beside Bluetooth, IRC and SSH now fit; SCP (88 KB) still doesn't. Installed over the air on the bootloader the device already had, which is still the one from the Arduino builds (updates never replace it; the owner, 2026-11-24): the one every device on v0.30.0 has. It boots 6.1.1, and back to a 5.5.5 build the same way; the phone's Bluetooth bond and the settings survived both.
