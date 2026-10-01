#pragma once

#ifndef RORO_VERSION
#define RORO_VERSION "unknown"
#endif

namespace roro {

constexpr const char* kProductName = "roro9stack";

// "roro9stack v0.1.0" — used on the boot screen and in About.
inline const char* versionString() { return RORO_VERSION; }

}  // namespace roro
