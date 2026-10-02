#pragma once

#include <SPI.h>

#include "pins.h"

namespace roro {

// The SPI bus used by the microSD card and (from M3) the LoRa radio. The display has its own bus.
// Every user must wrap transfers in beginTransaction/endTransaction, which also locks the bus.
inline SPIClass& sharedSpi() {
    static SPIClass spi(HSPI);
    static bool begun = false;
    if (!begun) {
        // Keep the radio deselected so it never answers SD card traffic.
        pinMode(pins::kLoraCs, OUTPUT);
        digitalWrite(pins::kLoraCs, HIGH);
        spi.begin(pins::kSpiSck, pins::kSpiMiso, pins::kSpiMosi, -1);
        begun = true;
    }
    return spi;
}

}  // namespace roro
