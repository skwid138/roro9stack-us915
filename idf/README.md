# The firmware built by ESP-IDF, without Arduino

roro9stack built by **ESP-IDF 5.5.5** alone: no Arduino-ESP32, no pioarduino. Our code calls ESP-IDF, lwIP,
mbedTLS and NimBLE directly, through small modules of its own in `src/platform/`. On the `no-arduino`
branch; the PlatformIO device build (`platformio.ini`, `cardputer-adv`) no longer builds there, and the
host tests (`native`) still run under PlatformIO.

```sh
idf/build.sh                 # fetches the sources below, then idf.py build in espressif/idf:v5.5.5
idf/build.sh size-components # any idf.py command
```

The image is `build/roro9stack.bin`, signed and pushed as any other (`scripts/make_ota.py`,
`scripts/ota_push.py`). Its version ends in `-idf`.

## What replaced Arduino

| Arduino | Here (`src/platform/`) |
|---|---|
| `setup()`/`loop()`, `initArduino()` | `startup.cpp`: NVS, Bluetooth's memory given back unless it's on (ADR 0012), the loop task (8 KB, core 1), the loop watchdog |
| `millis()`, `delay()`, `ESP.*`, `temperatureRead()`, `setCpuFrequencyMhz()` | `clock.h`, `sys.h` |
| `Print`, `String` | `out.h`, `text.h` (each as String did it) |
| `Serial` | `usb_serial`: ESP-IDF's usb_serial_jtag driver |
| `Serial1` (GNSS) | ESP-IDF's UART driver, in the GNSS service |
| `SD`, `FS`, `File`, `SPI` | `card` (SD over SPI, FatFs, our File), `spi_bus` (SPI2, shared by the card and the radio) |
| RadioLib's Arduino HAL | `radio_hal` |
| `WiFi` | `wifi_sta` |
| `NetworkClient`/`Server`, `NetworkClientSecure` | `tcp`, `tls` (mbedTLS in ssl_client's steps) |
| `BLEDevice` and its kin | NimBLE's own API, in `ble_link` |
| `Preferences` | `nvs_store.h` |
| `analogReadMilliVolts`, `pinMode`, `rgbLedWrite` | the ADC, GPIO and RMT drivers |
| M5Cardputer | `keyboard/` (its own code, ESP-IDF's GPIO) and `cardputer` (M5Unified) |
| `Arduino.h`, `Stream.h` for MeshCore | `lib/meshcore_upstream/arduino_shim/` (the host tests' stand-ins) |

## What is where

| Here | |
|---|---|
| `sdkconfig.defaults` | The sdkconfig PlatformIO's build resolved to (`sdkconfig.cardputer-adv`): every setting kept is the same; 553 belonged to components no longer built (Arduino's, RainMaker, esp-sr, mDNS…) |
| `partitions.csv` | Arduino-ESP32's `default_8MB.csv`, as before |
| `CMakeLists.txt` | MeshCore's table sizes and WireGuard's; warnings not errors and C++20, as PlatformIO built |
| `main/` | `src/` |
| `main/idf_component.yml` | Espressif's libsodium from the registry; M5GFX 0.2.33 and M5Unified 0.2.26 from `third_party/` (`override_path`: by git tag, M5Unified's own request brought M5GFX 0.3.0, which turns the screen) |
| `components/roro_lib` | `lib/`, upstream MeshCore with it |
| `components/RadioLib`, `LibSSH-ESP32`, `wireguard` | Our build files, on sources `fetch_sources.sh` clones at the pinned tags into `third_party/` |

Not needed any more: the 12 `--wrap` flags, `scripts/ble_controller_flash.py`, `scripts/libssh_filter.py`
(a list in `components/LibSSH-ESP32`), `lib/SD` (ESP-IDF's SD driver already does what ADR 0007 patched),
esphome/libsodium, and the `/pio` volume whose rebuild kept deleted settings.

## Results (2026-11-20)

Measured on the device, 6 minutes after boot (VPN up, mesh on, IRC off), against PlatformIO's build of v0.30.0-48:

| | PlatformIO (Arduino) | ESP-IDF, no Arduino |
|---|---|---|
| Image | 3,155,568 B | 3,016,496 B (-139 KB) |
| Static RAM (D/IRAM) | 114,691 B | 111,231 B (-3.4 KB) |
| Free at rest | 94.8 KB, largest block 42.0 KB | 102.7 KB, largest block 59.4 KB |
| IRC connected | 69.5 KB free | 75.4 KB free |
| Bluetooth on | 39.6 KB free | 51.2 KB free |

Checked on the device without Arduino: Probation; Wi-Fi (DHCP, VPN DNS, NTP); the Debug Console and
Firmware Updates over our TCP server; TLS (`tls`, `update check` against our roots, IRC against the bundle,
Gemini trusting on first use); WireGuard; the card (150 KB put and got back identical, listings, its CID);
the radio (sent and received; a room server's login answered); GNSS; the IMU; the chip's temperature; the
settings read back from NVS; the battery; Bluetooth advertising with the old bond, on and off twice; the
speaker's task (its stack given 256 bytes more: 244 left after tones); the loop watchdog (a hung loop
panics, the crash and its core dump are reported).

To check with hands on the device: the keyboard (keys, modifiers), sound, the LED, the screen itself (a
screenshot comes from the firmware's canvas, not the panel), the phone pairing and talking over Bluetooth,
SSH and SCP, the USB console and `sd put` over USB.
