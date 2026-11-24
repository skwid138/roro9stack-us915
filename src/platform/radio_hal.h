#pragma once

#include <RadioLib.h>
#include <driver/spi_master.h>

namespace roro {

// RadioLib's hardware layer for the Cap's SX1262, on ESP-IDF: the radio is one device on the bus it
// shares with the card (spi_bus.h), which each transaction takes for itself; RadioLib drives the chip
// select. GPIO, the DIO1 interrupt and time through ESP-IDF too.
class RadioHal : public RadioLibHal {
   public:
    RadioHal();

    // RadioLib 8: these report how it went (RADIOLIB_ERR_NONE, or the SPI error).
    int16_t init() override;
    int16_t term() override;

    void pinMode(uint32_t pin, uint32_t mode) override;
    void digitalWrite(uint32_t pin, uint32_t value) override;
    uint32_t digitalRead(uint32_t pin) override;
    void attachInterrupt(uint32_t interruptNum, void (*interruptCb)(void), uint32_t mode) override;
    void detachInterrupt(uint32_t interruptNum) override;

    void delay(RadioLibTime_t ms) override;
    void delayMicroseconds(RadioLibTime_t us) override;
    RadioLibTime_t millis() override;
    RadioLibTime_t micros() override;
    long pulseIn(uint32_t pin, uint32_t state, RadioLibTime_t timeout) override;

    int16_t spiBegin() override;
    void spiBeginTransaction() override;
    int16_t spiTransfer(uint8_t* out, size_t len, uint8_t* in) override;
    void spiEndTransaction() override;
    int16_t spiEnd() override;

    static constexpr uint32_t kClockHz = 8000000;  // as before: SPISettings(8000000, MSBFIRST, SPI_MODE0)

   private:
    spi_device_handle_t device_ = nullptr;
};

}  // namespace roro
