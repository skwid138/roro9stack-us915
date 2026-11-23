#pragma once

#include <cstddef>
#include <cstdint>

#include "platform/out.h"

namespace roro::usb {

// The USB serial port (the S3's USB Serial/JTAG controller): the console's input and output, and
// `sd put`'s transfers. Buffers are set before the port opens.
void begin(size_t rxBytes, size_t txBytes);
size_t available();           // bytes waiting to be read
int read();                   // one byte, or -1
size_t read(uint8_t* buf, size_t max);
size_t availableForWrite();   // what write() takes without waiting
size_t write(const uint8_t* data, size_t len);  // text: a LF alone goes out as CR LF

// The port alone, as an Out: for replies meant for the other end of the cable only (`sd put`).
Out& out();

}  // namespace roro::usb
