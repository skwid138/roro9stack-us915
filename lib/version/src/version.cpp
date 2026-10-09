#include "version.h"

// Written by scripts/version.py before each build; not in git.
#if __has_include("version_generated.h")
#include "version_generated.h"
#endif
#ifndef RORO_VERSION
#define RORO_VERSION "unknown"
#endif

#if __has_include("sdkconfig.h")
#include "sdkconfig.h"
#endif

namespace roro {

const char* versionString() { return RORO_VERSION; }

const char* architectureString() {
#if defined(CONFIG_IDF_TARGET_ESP32S3)
    return "xtensa-lx7 esp32s3";
#elif defined(CONFIG_IDF_TARGET_ESP32)
    return "xtensa-lx6 esp32";
#elif defined(CONFIG_IDF_TARGET)
    return CONFIG_IDF_TARGET;
#else
    return "host";
#endif
}

std::string unameString() { return std::string(kProductName) + " " + versionString() + " " + architectureString(); }

}  // namespace roro
