#include "platform/usb_serial.h"

#include <driver/usb_serial_jtag.h>

#include <algorithm>

namespace roro::usb {

// ESP-IDF's usb_serial_jtag driver. What was read and not yet taken waits in `rx`, so that available()
// can say how much there is (the driver only reads).
namespace {
bool installed = false;
uint8_t rx[256];
size_t rxStart = 0, rxEnd = 0;

void pull() {
    if (!installed) return;
    if (rxStart == rxEnd) rxStart = rxEnd = 0;
    if (rxEnd < sizeof rx) {
        int n = usb_serial_jtag_read_bytes(rx + rxEnd, sizeof rx - rxEnd, 0);
        if (n > 0) rxEnd += n;
    }
}
}  // namespace

void begin(size_t rxBytes, size_t txBytes) {
    if (installed) return;
    usb_serial_jtag_driver_config_t config = {};
    config.rx_buffer_size = std::max<size_t>(rxBytes, 64);
    config.tx_buffer_size = std::max<size_t>(txBytes, 64);
    installed = usb_serial_jtag_driver_install(&config) == ESP_OK;
}

size_t available() {
    pull();
    return rxEnd - rxStart;
}

int read() {
    uint8_t b;
    return read(&b, 1) == 1 ? b : -1;
}

size_t read(uint8_t* buf, size_t max) {
    pull();
    size_t n = std::min(max, rxEnd - rxStart);
    std::copy(rx + rxStart, rx + rxStart + n, buf);
    rxStart += n;
    return n;
}

// Never waits for the host: one attached but not reading (a closed terminal) would stall the console.
// Nothing connected, nothing is taken; otherwise as much as the driver's buffer holds.
size_t availableForWrite() { return installed && usb_serial_jtag_is_connected() ? SIZE_MAX : 0; }

namespace {
bool lastWasCr = false;  // the previous write ended in CR: a LF opening this one already has it

bool put(const uint8_t* data, size_t len) {
    if (len == 0) return true;  // the driver refuses an empty write (with an error log)
    return usb_serial_jtag_write_bytes(data, len, 0) == static_cast<int>(len);
}
}  // namespace

// Everything sent here is text, and a terminal wants CR LF: a LF on its own goes out as CR LF, as
// ESP-IDF's console does it (CONFIG_ESP_CONSOLE_LINE_ENDING_TX_CRLF). What the driver's buffer can't
// take is dropped, and the count says where it stopped.
size_t write(const uint8_t* data, size_t len) {
    if (!installed || len == 0) return 0;
    static const uint8_t kCrLf[] = {'\r', '\n'};
    size_t start = 0;
    for (size_t i = 0; i < len; i++) {
        bool afterCr = i ? data[i - 1] == '\r' : lastWasCr;
        if (data[i] != '\n' || afterCr) continue;
        if (!put(data + start, i - start) || !put(kCrLf, 2)) return start;
        start = i + 1;
    }
    if (!put(data + start, len - start)) return start;
    lastWasCr = data[len - 1] == '\r';
    return len;
}

namespace {
class Port : public Out {
   public:
    size_t write(const uint8_t* data, size_t len) override { return usb::write(data, len); }
};
Port port;
}  // namespace

Out& out() { return port; }

}  // namespace roro::usb
