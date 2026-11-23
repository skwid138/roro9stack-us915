#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace roro::files {

// The card, as writing a file needs it (architecture review #1, lifted from notes::NoteCard): so the rules of
// a file put in place are tested on a PC, with a card in memory. On the device every call is made on the
// storage task (src/platform/sd_card_port.h).
class CardPort {
   public:
    virtual ~CardPort() = default;
    virtual bool exists(const std::string& path) = 0;
    virtual bool size(const std::string& path, uint32_t& size) = 0;  // false: no such file
    virtual size_t read(const std::string& path, uint32_t at, uint8_t* into, size_t len) = 0;
    virtual bool create(const std::string& path) = 0;  // an empty file, in place of what was there
    virtual bool append(const std::string& path, const uint8_t* data, size_t len) = 0;  // all of it, or false
    virtual bool truncate(const std::string& path, uint32_t size) = 0;
    virtual bool remove(const std::string& path) = 0;
    virtual bool rename(const std::string& from, const std::string& to) = 0;
    virtual bool makeFolder(const std::string& path) = 0;  // one level; true if it's there already
    virtual uint64_t freeBytes() = 0;
};

}  // namespace roro::files
