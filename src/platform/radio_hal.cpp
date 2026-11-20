#include "platform/radio_hal.h"

#include <driver/gpio.h>
#include <esp_attr.h>
#include <esp_rom_gpio.h>

#include "platform/clock.h"
#include "platform/spi_bus.h"

namespace roro {

namespace {
// The values RadioLib is told to pass for modes and levels: ESP-IDF's own, where they have one.
enum : uint32_t { kInput = GPIO_MODE_INPUT, kOutput = GPIO_MODE_OUTPUT, kLow = 0, kHigh = 1, kRising = GPIO_INTR_POSEDGE, kFalling = GPIO_INTR_NEGEDGE };

void IRAM_ATTR trampoline(void* callback) { reinterpret_cast<void (*)()>(callback)(); }
}  // namespace

RadioHal::RadioHal() : RadioLibHal(kInput, kOutput, kLow, kHigh, kRising, kFalling) {}

void RadioHal::init() { spiBegin(); }
void RadioHal::term() { spiEnd(); }

void RadioHal::pinMode(uint32_t pin, uint32_t mode) {
    if (pin == RADIOLIB_NC) return;
    // Not gpio_config(): it would also turn off the pin's interrupt, which Arduino's pinMode() kept, and
    // RadioLib sets DIO1's mode again when the radio is begun again.
    auto gpio = static_cast<gpio_num_t>(pin);
    esp_rom_gpio_pad_select_gpio(pin);
    gpio_set_direction(gpio, static_cast<gpio_mode_t>(mode));
    gpio_set_pull_mode(gpio, GPIO_FLOATING);
}

void RadioHal::digitalWrite(uint32_t pin, uint32_t value) {
    if (pin != RADIOLIB_NC) gpio_set_level(static_cast<gpio_num_t>(pin), value);
}

uint32_t RadioHal::digitalRead(uint32_t pin) {
    return pin == RADIOLIB_NC ? 0 : gpio_get_level(static_cast<gpio_num_t>(pin));
}

void RadioHal::attachInterrupt(uint32_t pin, void (*callback)(void), uint32_t mode) {
    if (pin == RADIOLIB_NC) return;
    static bool serviceTried = false;  // ESP-IDF logs an error on a second install; ask once
    if (!serviceTried) gpio_install_isr_service(0);
    serviceTried = true;
    gpio_set_intr_type(static_cast<gpio_num_t>(pin), static_cast<gpio_int_type_t>(mode));
    gpio_isr_handler_add(static_cast<gpio_num_t>(pin), trampoline, reinterpret_cast<void*>(callback));
    gpio_intr_enable(static_cast<gpio_num_t>(pin));
}

void RadioHal::detachInterrupt(uint32_t pin) {
    if (pin == RADIOLIB_NC) return;
    gpio_isr_handler_remove(static_cast<gpio_num_t>(pin));
    gpio_set_intr_type(static_cast<gpio_num_t>(pin), GPIO_INTR_DISABLE);
}

void RadioHal::delay(RadioLibTime_t ms) { delayMs(ms); }
void RadioHal::delayMicroseconds(RadioLibTime_t us) { delayUs(us); }
RadioLibTime_t RadioHal::millis() { return nowMs(); }
RadioLibTime_t RadioHal::micros() { return nowUs(); }

long RadioHal::pulseIn(uint32_t pin, uint32_t state, RadioLibTime_t timeout) {
    // Not used by the SX126x driver; measured as Arduino did, for completeness.
    uint32_t start = nowUs();
    while (digitalRead(pin) == state)
        if (nowUs() - start > timeout) return 0;
    while (digitalRead(pin) != state)
        if (nowUs() - start > timeout) return 0;
    uint32_t began = nowUs();
    while (digitalRead(pin) == state)
        if (nowUs() - start > timeout) return 0;
    return nowUs() - began;
}

void RadioHal::spiBegin() {
    if (device_ || !spi::begin()) return;
    spi_device_interface_config_t dev = {};
    dev.mode = 0;
    dev.clock_speed_hz = kClockHz;
    dev.spics_io_num = -1;  // RadioLib drives the chip select
    dev.queue_size = 1;
    spi_bus_add_device(spi::kHost, &dev, &device_);
}

void RadioHal::spiBeginTransaction() {
    if (device_) spi_device_acquire_bus(device_, portMAX_DELAY);
}

void RadioHal::spiTransfer(uint8_t* out, size_t len, uint8_t* in) {
    if (!device_ || len == 0) return;
    spi_transaction_t t = {};
    t.length = len * 8;
    t.tx_buffer = out;
    t.rx_buffer = in;
    spi_device_polling_transmit(device_, &t);
}

void RadioHal::spiEndTransaction() {
    if (device_) spi_device_release_bus(device_);
}

void RadioHal::spiEnd() {
    if (!device_) return;
    spi_bus_remove_device(device_);
    device_ = nullptr;
}

}  // namespace roro
