#include "platform/spi_bus.h"

#include <driver/gpio.h>

#include "platform/pins.h"

namespace roro::spi {

bool begin() {
    static bool begun = false;
    if (begun) return true;
    gpio_config_t cs = {};
    cs.pin_bit_mask = 1ULL << pins::kLoraCs;
    cs.mode = GPIO_MODE_OUTPUT;
    gpio_config(&cs);
    gpio_set_level(static_cast<gpio_num_t>(pins::kLoraCs), 1);

    spi_bus_config_t bus = {};
    bus.mosi_io_num = pins::kSpiMosi;
    bus.miso_io_num = pins::kSpiMiso;
    bus.sclk_io_num = pins::kSpiSck;
    bus.quadwp_io_num = -1;
    bus.quadhd_io_num = -1;
    bus.max_transfer_sz = 4096;  // the card's largest: a 512-byte sector at a time, several in a row
    begun = spi_bus_initialize(kHost, &bus, SPI_DMA_CH_AUTO) == ESP_OK;
    return begun;
}

}  // namespace roro::spi
