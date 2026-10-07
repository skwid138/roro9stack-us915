#include "version.h"

// Written by scripts/version.py before each build; not in git.
#if __has_include("version_generated.h")
#include "version_generated.h"
#endif
#ifndef RORO_VERSION
#define RORO_VERSION "unknown"
#endif

namespace roro {

const char* versionString() { return RORO_VERSION; }

}  // namespace roro
