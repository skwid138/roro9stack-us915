#include "platform/usb_serial.h"

// Until the Arduino component leaves the build its HWCDC owns the controller, so this goes through it;
// afterwards, through ESP-IDF's usb_serial_jtag driver.
#include <Arduino.h>

namespace roro::usb {

void begin(size_t rxBytes, size_t txBytes) {
    Serial.setRxBufferSize(rxBytes);
    Serial.setTxBufferSize(txBytes);
    Serial.begin(115200);
}

size_t available() {
    int n = Serial.available();
    return n > 0 ? static_cast<size_t>(n) : 0;
}

int read() { return Serial.read(); }

size_t read(uint8_t* buf, size_t max) { return Serial.read(buf, max); }

size_t availableForWrite() {
    int n = Serial.availableForWrite();
    return n > 0 ? static_cast<size_t>(n) : 0;
}

size_t write(const uint8_t* data, size_t len) { return Serial.write(data, len); }

namespace {
class Port : public Out {
   public:
    size_t write(const uint8_t* data, size_t len) override { return usb::write(data, len); }
};
Port port;
}  // namespace

Out& out() { return port; }

}  // namespace roro::usb
