#pragma once

// The host tests' stand-in for Arduino.h: only what upstream MeshCore (lib/meshcore_upstream)
// takes from it. Found through -I test/arduino_shim in [env:native] only; the device has the real one.

#include <Stream.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

inline char* ltoa(long value, char* out, int base) {
    if (base == 10) {
        std::sprintf(out, "%ld", value);
    } else {
        std::sprintf(out, "%lx", value);
    }
    return out;
}
