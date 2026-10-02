#include "storage_service.h"

#include <SD.h>
#include <ff.h>
#include <sd_diskio.h>

#include <memory>

#include "platform/pins.h"
#include "platform/shared_spi.h"

namespace roro {

void StorageService::start() {
    if (task_) return;
    lock_ = xSemaphoreCreateMutex();
    xTaskCreate(taskEntry, "storage", 4096, this, 1, &task_);
}

void StorageService::stop() {
    if (!task_) return;
    vTaskDelete(task_);
    task_ = nullptr;
    if (mounted_) SD.end();
    mounted_ = false;
}

StorageState StorageService::state() const {
    xSemaphoreTake(lock_, portMAX_DELAY);
    StorageState copy = monitor_.state();
    xSemaphoreGive(lock_);
    return copy;
}

void StorageService::taskEntry(void* self) {
    auto* service = static_cast<StorageService*>(self);
    for (;;) {
        if (service->formatRequested_) {
            service->format();
            service->formatRequested_ = false;
        }
        service->poll();
        // Sleep until the next poll, or until a format request wakes us early.
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(kPollMs));
    }
}

bool StorageService::requestFormat() {
    if (formatRequested_ || !task_) return false;
    formatRequested_ = true;
    xTaskNotifyGive(task_);
    return true;
}

void StorageService::format() {
    if (mounted_) SD.end();
    mounted_ = false;

    bool ok = false;
    uint8_t pdrv = sdcard_init(pins::kSdCs, &sharedSpi(), 20000000);
    if (pdrv != 0xFF) {
        constexpr size_t kWorkSize = 4096;  // FF_MAX_SS
        std::unique_ptr<uint8_t[]> work(new uint8_t[kWorkSize]);
        LBA_t partitions[] = {100, 0};  // one partition, 100 % of the card
        char drive[3] = {static_cast<char>('0' + pdrv), ':', 0};
        MKFS_PARM options = {FM_FAT32, 0, 0, 0, 0};
        ok = f_fdisk(pdrv, partitions, work.get()) == FR_OK &&
             f_mkfs(drive, &options, work.get(), kWorkSize) == FR_OK;
        sdcard_uninit(pdrv);
    }
    bus_.publish(Event::withText(EventType::Notification, ok ? "SD card formatted" : "SD card format failed",
                                 static_cast<int32_t>(ok ? NotificationLevel::Info : NotificationLevel::Warning)));
}

bool StorageService::mount() {
    return SD.begin(pins::kSdCs, sharedSpi(), 20000000, "/sd", 5, false);
}

void StorageService::poll() {
    if (mounted_) {
        // Detect removal: the root can no longer be opened.
        File root = SD.open("/");
        if (!root) {
            SD.end();
            mounted_ = false;
        }
    }
    if (!mounted_) mounted_ = mount();

    bool present = mounted_;
    uint64_t total = present ? SD.totalBytes() : 0;
    uint64_t used = present ? SD.usedBytes() : 0;

    xSemaphoreTake(lock_, portMAX_DELAY);
    monitor_.update(present, total, used);
    xSemaphoreGive(lock_);
}

}  // namespace roro
