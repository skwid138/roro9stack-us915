#pragma once

// The stand-in for Arduino.h: only what upstream MeshCore (lib/meshcore_upstream) takes from it. The
// firmware has no Arduino (idf/README.md); the host tests ([env:native]) and the device both use this.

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
