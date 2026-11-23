#pragma once

#include <string>

#include "card_port.h"
#include "platform/card.h"

namespace roro {

// lib/files' CardPort on the SD card. Every call on the storage task. Pieces appended to the same file
// go through one open File; any other call closes it first, so a read sees what went to the card.
class SdCardPort : public files::CardPort {
   public:
    ~SdCardPort() override { closeAppending(); }
    bool exists(const std::string& path) override;
    bool size(const std::string& path, uint32_t& size) override;
    size_t read(const std::string& path, uint32_t at, uint8_t* into, size_t len) override;
    bool create(const std::string& path) override;
    bool append(const std::string& path, const uint8_t* data, size_t len) override;
    bool truncate(const std::string& path, uint32_t size) override;
    bool remove(const std::string& path) override;
    bool rename(const std::string& from, const std::string& to) override;
    bool makeFolder(const std::string& path) override;
    uint64_t freeBytes() override;

   private:
    void closeAppending();
    File appending_;
    std::string appendingPath_;
    File reading_;  // a read-back goes on from where the last read stopped
    std::string readingPath_;
};

}  // namespace roro
