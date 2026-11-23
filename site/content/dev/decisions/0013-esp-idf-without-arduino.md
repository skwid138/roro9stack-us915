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
