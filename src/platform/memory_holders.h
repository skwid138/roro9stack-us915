#pragma once

#include <cstdint>

#include "memory_room.h"

// What holds much memory now (memory::Holder bits), for the refusals' advice. main.cpp answers it: it alone sees
// every Service and App. 0 before it does (Safe Mode, the host).
namespace roro::memory {

inline uint16_t (*holdersNow)() = nullptr;
inline uint16_t holders() { return holdersNow ? holdersNow() : 0; }

}  // namespace roro::memory
