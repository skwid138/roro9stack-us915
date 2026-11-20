#pragma once

#include <driver/spi_master.h>

namespace roro::spi {

// The SPI bus of the microSD card and the LoRa radio (pins.h): SPI2, through ESP-IDF's bus driver, so
// that each device's transactions take the bus in turn. The display is on SPI3, which M5GFX owns.
constexpr spi_host_device_t kHost = SPI2_HOST;

// Sets the bus up the first time; true once it is. Before it, the radio is deselected, so that it
// never answers the card's traffic.
bool begin();

}  // namespace roro::spi
