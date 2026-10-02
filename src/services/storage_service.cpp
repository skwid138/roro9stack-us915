#include "storage_service.h"

#include <SD.h>

#include "platform/pins.h"
#include "platform/shared_spi.h"

namespace roro {

bool StorageService::mount() {
    return SD.begin(pins::kSdCs, sharedSpi(), 20000000, "/sd", 5, false);
}

void StorageService::tick(uint32_t) {
    if (mounted_) {
        // Detect removal: the root can no longer be opened.
        File root = SD.open("/");
        if (!root) {
            SD.end();
            mounted_ = false;
        }
    }
    if (!mounted_) mounted_ = mount();

    if (mounted_)
        monitor_.update(true, SD.totalBytes(), SD.usedBytes());
    else
        monitor_.update(false, 0, 0);
}

void StorageService::stop() {
    if (mounted_) SD.end();
    mounted_ = false;
}

}  // namespace roro
