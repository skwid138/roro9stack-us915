# The firmware built by ESP-IDF (trial)

A trial of building roro9stack with **ESP-IDF 5.5.5 itself**, Arduino-ESP32 3.3.12 as one of its
components, instead of pioarduino's platform. The PlatformIO build (`platformio.ini`) is unchanged and
is still the one releases are made with; this folder sits beside it and builds the same `src/` and `lib/`.

```sh
idf/build.sh                 # fetches the sources below, then idf.py build in espressif/idf:v5.5.5
idf/build.sh size-components # any idf.py command
```

The image is `build/roro9stack.bin`, signed and pushed as any other (`scripts/make_ota.py`,
`scripts/ota_push.py`). Its version ends in `-idf`, so that `info` tells it from PlatformIO's.

## What is where

| Here | From PlatformIO |
|---|---|
| `sdkconfig.defaults` | The sdkconfig today's build resolves to (`sdkconfig.cardputer-adv`: Arduino's libraries' settings with `custom_sdkconfig` on them), then the Arduino libraries to build (below) |
| `partitions.csv` | Arduino-ESP32's `default_8MB.csv`, which the board names |
| `CMakeLists.txt` | `build_flags` and the board's defines; warnings not errors and C++20, as PlatformIO builds |
| `main/` | `src/` |
| `main/idf_component.yml` | `lib_deps`: Arduino-ESP32 from the registry; M5GFX and M5Unified from `third_party/` through `override_path` (below) |
| `arduino/core_version.h` | The file Arduino's packaged releases carry and its registry component lacks (below) |
| `components/roro_lib` | `lib/` but `lib/SD`, upstream MeshCore with it |
| `components/SD` | `lib/SD` |
| `components/RadioLib`, `M5Cardputer`, `LibSSH-ESP32`, `wireguard` | Our build files for these, on sources `fetch_sources.sh` clones at the pinned tags into `third_party/` |

Every source in `third_party/` is identical to PlatformIO's copy at the same version, and the registry's
Arduino-ESP32 3.3.12 to PlatformIO's (`cores/` and the nine libraries built), but for `core_version.h`.

Differences from the PlatformIO build, all on purpose:

- **One libsodium.** ESP-IDF refuses two components of that name, so WireGuard is built on Espressif's,
  which the Arduino component brings; esphome/libsodium is gone. Ed25519, X25519 and the random numbers
  all come from Espressif's now.
- **Only the Arduino libraries used** (`CONFIG_ARDUINO_SELECTIVE_*`): SPI, Wire, Preferences, FS, Network,
  WiFi, NetworkClientSecure, BLE. Arduino's SD is not built, so ours can't be confused with it.
- **The generic `esp32s3` variant**: the registry's Arduino has no `m5stack_stamp_s3`. Its
  `pins_arduino.h` differs only in default pins nothing here uses (SDA/SCL, SS/MOSI/MISO/SCK, the RGB LED).
- **Our libraries' headers come first** (main's REQUIRES order): ESP-IDF's `bt` has a `settings.h` too.

Two traps, both found on the device:

- **M5GFX 0.3.0 came in by itself.** Asked for by git tag, M5GFX was still taken from the registry at 0.3.0
  for M5Unified's own `m5stack/m5gfx >=0.2.31`, and the screen turned a quarter. Both are now used in place
  (`override_path`), which holds wherever they are asked for; `dependencies.lock` shows them `local`. Their
  folders are named as the component manager names them (`m5stack__m5gfx`), or the names don't match.
- **`core_version.h` is generated when Arduino-ESP32 is packaged**, so the registry's component has none.
  M5GFX reads `ARDUINO_ESP32_GIT_VER` from it to share the I2C port with `Wire`; without it the internal
  I2C bus failed: no keyboard (so a dimmed screen stayed dark), no motion sensor. `arduino/` gives PlatformIO's file to every
  component. A screenshot shows neither trap: it is taken from the firmware's own canvas.

What PlatformIO needs and this doesn't: the 12 `--wrap` flags (ESP-IDF's mbedTLS build adds them),
`scripts/ble_controller_flash.py` (ESP-IDF links `libbtdm_app_flash` and leaves out the ROM's Bluetooth
linker script itself), `scripts/libssh_filter.py` (a list in `components/LibSSH-ESP32`), and the `/pio`
volume whose rebuild keeps deleted settings.

## Results (2026-11-20)

Both builds on the same device, measured 6 minutes after boot (VPN up, mesh on, IRC off). PlatformIO's is
v0.30.0-48-g4b7b392; ESP-IDF's is the same code with this folder's fixes (v0.30.0-49-g406896d-idf):

| | PlatformIO | ESP-IDF |
|---|---|---|
| Image | 3,155,568 B | 3,168,880 B (+13.3 KB) |
| Static RAM (D/IRAM) | 114,691 B | 115,339 B (+648 B) |
| IRAM | 16,384 B, full | the same |
| Settings resolved | | the same, but 34 of components not in this build (app trace, ULP, Unity, Wi-Fi provisioning, camera) |
| Free at rest | 94.8 KB, largest block 42.0 KB | 92.5 KB, largest block 47.1 KB |
| `tls git.twis.la` | works | works: 92.5 KB free before, lowest 56.3 KB |
| IRC (TLS, SASL) | 69.5 KB free¹ | 69.4 KB free² |
| With Bluetooth on | 39.6 KB free¹ | 40.5 KB free² |

¹ Measured earlier the same day, on the PlatformIO build of PR #143.
² Measured on the ESP-IDF build before the two traps were fixed (M5GFX 0.3.0, no `core_version.h`).

Each figure is one boot. The 2.3 KB less free at rest is more than the 648 B of static RAM; whether the
rest is real or the difference between two boots takes a few boots of each to say.

On the ESP-IDF build, also: Probation confirmed; the screen the right way up and the keyboard (checked on
the device); the motion sensor; the mesh sends and listens; WireGuard up; the card lists; `ble on` (a
restart) and `ble off` (live) twice, no crash.

Not checked yet: SSH and SCP (LibSSH), the GNSS, a Firmware Update installed by the ESP-IDF build itself,
a build from a fresh clone.

Open: the build compiles about 2,400 steps, most for components the Arduino component's manifest
brings (RainMaker, Zigbee, esp-sr, OpenThread) that nothing links.
