# The firmware's build: ESP-IDF, without Arduino

roro9stack is built by **ESP-IDF 5.5.5** alone, in Espressif's Docker image (ADR 0013). Our code calls
ESP-IDF, lwIP, mbedTLS and NimBLE directly, through small modules of its own in `src/platform/`. The host
tests are not built here: PlatformIO runs them (`platformio.ini`, `scripts/ci.sh tests`).

```sh
idf/build.sh                    # fetches the sources below, then idf.py build in espressif/idf:v5.5.5
idf/build.sh --release          # a release (RORO_RELEASE_BUILD: the radio capped at 10%), in build-release/
idf/build.sh --airtime-test     # development only: the cap at 0.1% (CMakeLists.txt), in build-airtime-test/
idf/build.sh size-components    # any idf.py command, on the same build folder
idf/build.sh merge-bin          # one image for USB: bootloader, partition table, app
scripts/flash.sh                # build, flash over USB, ESP-IDF's monitor (Ctrl+] leaves it)
scripts/flash.sh --ota <ip>     # build, sign, push over Wi-Fi
```

The image is `build/roro9stack.bin`, signed and pushed as any other (`scripts/make_ota.py`,
`scripts/ota_push.py`). Each build's ELF is kept in `elves/`, named by version and digest, for
`scripts/decode_backtrace.sh`, `scripts/decode_coredump.sh` and `scripts/rdbg.py crash`.

## What is where

| Here | |
|---|---|
| `build.sh` | Writes the version (`lib/version/src/version_generated.h`), runs `idf.py` in the image with the build folder and variant, keeps the ELF |
| `sdkconfig.defaults` | ESP-IDF's settings, each with its reason (Arduino-ESP32's that nothing here needed are gone, 2026-11-23). Read by ESP-IDF only to make a build folder's `sdkconfig`: `build.sh` makes it again whenever this file changes |
| `check_sdkconfig.py` | Fails the build when a setting asked for doesn't hold in the resolved `sdkconfig` (Kconfig drops one whose dependencies are unmet, silently) |
| `partitions.csv` | Arduino-ESP32's `default_8MB.csv`: the app slots must stay where they are, or updates over the air break |
| `CMakeLists.txt` | MeshCore's table sizes and WireGuard's, the variant's definitions; warnings not errors, but return-type; C++20; mbedTLS's dynamic buffers built from a patched copy (`patches/esp-idf`) |
| `main/` | `src/`: the firmware's own code, found by a glob (a file added is built at the next build) |
| `main/idf_component.yml` | Espressif's libsodium from the registry; M5GFX 0.2.33 and M5Unified 0.2.26 from `third_party/` (`override_path`: by git tag, M5Unified's own request brought M5GFX 0.3.0, which turns the screen) |
| `components/roro_lib` | `lib/`, upstream MeshCore with it |
| `components/RadioLib`, `libssh`, `wireguard` | Our build files, on sources `fetch_sources.sh` clones at the pinned tags into `third_party/`. libssh's `port/` (its `config.h` and what ESP-IDF lacks) comes from Espressif's port, github.com/david-cermak/libssh, changed as its `CMakeLists.txt` says |
| `patches/<library>/*.patch` | Our fixes to a library, applied by `fetch_sources.sh` after the clone; a clone remembers which (`.roro-patches`), and a changed patch makes a fresh one. libssh: mbedTLS 4 support and ESP-IDF build fixes as Espressif's port carries them, then ours: a channel read without its buffer returns an error, the channel packet size settable, a `#warn` typo, the constant tables in flash |
| `patches/esp-idf/*.patch` | Fixes to ESP-IDF's dynamic TLS buffers (ADR 0006): three from its master branch, one of ours. `CMakeLists.txt` copies `components/mbedtls/port/dynamic` into the build folder, patches it there and builds mbedTLS from it; ESP-IDF's tree isn't touched. A patch that no longer applies stops the build: delete it once ESP-IDF has it |

Git ignores `build*/`, `managed_components/`, `third_party/`, `elves/` and `dependencies.lock` (the versions are pinned exactly in `main/idf_component.yml`, and the lock records the M5 libraries by their absolute path in the container).

## What replaced Arduino

| Arduino | Here (`src/platform/`) |
|---|---|
| `setup()`/`loop()`, `initArduino()` | `startup.cpp`: NVS, Bluetooth's memory given back unless it's on (ADR 0012), the loop task (7 KB, core 1), the loop watchdog |
| `millis()`, `delay()`, `ESP.*`, `temperatureRead()`, `setCpuFrequencyMhz()` | `clock.h`, `sys.h` |
| `Print`, `String` | `out.h`, `text.h` (each as String did it) |
| `Serial` | `usb_serial`: ESP-IDF's usb_serial_jtag driver; a lone LF goes out as CR LF, and a line typed ends at CR, LF or both |
| `Serial1` (GNSS) | ESP-IDF's UART driver, in the GNSS service |
| `SD`, `FS`, `File`, `SPI` | `card` (sdspi, FatFs, our `File`), `spi_bus` (SPI2, shared by the card and the radio) |
| RadioLib's Arduino HAL | `radio_hal` |
| `WiFi` | `wifi_sta` |
| `NetworkClient`/`Server`, `NetworkClientSecure` | `tcp`, `tls` (mbedTLS in ssl_client's steps) |
| `BLEDevice` and its kin | NimBLE's own API, in `ble_link` |
| `Preferences` | `nvs_store.h` |
| `analogReadMilliVolts`, `pinMode` | the ADC and GPIO drivers |
| `rgbLedWrite` | M5Unified's `M5.Led` |
| M5Cardputer | `keyboard/` (its own code, ESP-IDF's GPIO) and `cardputer` (M5Unified) |
| `Arduino.h`, `Stream.h` for MeshCore | `lib/meshcore_upstream/arduino_shim/` (the host tests' stand-ins) |

Gone with Arduino: the framework's rebuild (ADR 0006), the 12 `--wrap` flags, `scripts/ble_controller_flash.py`,
`scripts/libssh_filter.py` (a list in `components/LibSSH-ESP32`), `scripts/check_sdkconfig.py`, `lib/SD`
(ESP-IDF's SD driver already does what ADR 0007 patched), esphome/libsodium, and the `/pio` volume whose
rebuild kept deleted settings.

## Measured (2026-11-20)

On the device, 6 minutes after boot (VPN up, mesh on, IRC off), against PlatformIO's build of v0.30.0-48:

| | PlatformIO (Arduino) | ESP-IDF, no Arduino |
|---|---|---|
| Image | 3,155,568 B | 3,016,496 B (-139 KB) |
| Static RAM (D/IRAM) | 114,691 B | 111,231 B (-3.4 KB) |
| Free at rest | 94.8 KB, largest block 42.0 KB | 102.7 KB, largest block 59.4 KB |
| IRC connected | 69.5 KB free | 75.4 KB free |
| Bluetooth on | 39.6 KB free | 51.2 KB free |

Checked on the device: Probation; Wi-Fi (DHCP, VPN DNS, NTP); the Debug Console and Firmware Updates over
our TCP server; TLS (`tls`, `update check` against our roots, IRC against the bundle, Gemini trusting on first
use); WireGuard; the card (150 KB put and got back identical, listings, its CID); the radio (sent and
received; a room server's login answered); GNSS; the IMU; the chip's temperature; the settings read back
from NVS; the battery; Bluetooth advertising with the old bond, on and off twice; the speaker's task (its
stack given 256 bytes more: 244 left after tones); the loop watchdog (a hung loop panics, the crash and its
core dump are reported). By hand (2026-11-23): the keyboard, sound, the screen, SSH and SCP, pairing with the phone, the USB
console and `sd put` over it, and the LED (once the backlight is held at 100% while it is lit: it is
powered through the backlight's switch, docs/milestones/M0.md).
