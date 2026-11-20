#pragma once

#include <driver/gpio.h>

namespace roro {

// ESP-IDF's per-pin GPIO interrupt service, installed once for the firmware (the radio's DIO1, the
// keyboard's interrupt): a second install only logs an error.
inline void gpioIsrService() {
    static bool installed = false;
    if (!installed) gpio_install_isr_service(0);
    installed = true;
}

}  // namespace roro
