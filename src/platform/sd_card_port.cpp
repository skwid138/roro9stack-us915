#include "platform/sd_card_port.h"

#include <unistd.h>

namespace roro {

void SdCardPort::closeAppending() {
    if (appending_) appending_.close();
    appendingPath_.clear();
    if (reading_) reading_.close();
    readingPath_.clear();
}

bool SdCardPort::exists(const std::string& path) {
    closeAppending();
    return card::exists(path);
}

bool SdCardPort::size(const std::string& path, uint32_t& size) {
    closeAppending();
    File f = card::open(path.c_str(), "r");
    if (!f || f.isDirectory()) return false;
    size = f.size();
    f.close();
    return true;
}

size_t SdCardPort::read(const std::string& path, uint32_t at, uint8_t* into, size_t len) {
    if (appending_) {
        appending_.close();
        appendingPath_.clear();
    }
    if (!reading_ || readingPath_ != path) {
        if (reading_) reading_.close();
        reading_ = card::open(path.c_str(), "r");
        readingPath_ = path;
        if (!reading_) return 0;
    }
    if (reading_.position() != at && !reading_.seek(at)) return 0;
    return reading_.read(into, len);
}

bool SdCardPort::create(const std::string& path) {
    closeAppending();
    File f = card::open(path.c_str(), "w");
    if (!f) return false;
    f.close();
    return true;
}

// A failed write leaves FatFs's file in error: closed, so the next call opens it afresh.
bool SdCardPort::append(const std::string& path, const uint8_t* data, size_t len) {
    if (reading_) {
        reading_.close();
        readingPath_.clear();
    }
    if (!appending_ || appendingPath_ != path) {
        if (appending_) appending_.close();
        appending_ = card::open(path.c_str(), "a");
        appendingPath_ = path;
        if (!appending_) return false;
    }
    if (appending_.write(data, len) == len) return true;
    appending_.close();
    appendingPath_.clear();
    return false;
}

bool SdCardPort::truncate(const std::string& path, uint32_t size) {
    closeAppending();
    return ::truncate(("/sd" + path).c_str(), size) == 0;
}

bool SdCardPort::remove(const std::string& path) {
    closeAppending();
    return card::remove(path);
}

bool SdCardPort::rename(const std::string& from, const std::string& to) {
    closeAppending();
    return card::rename(from.c_str(), to.c_str());
}

bool SdCardPort::makeFolder(const std::string& path) {
    closeAppending();
    return card::exists(path) || card::mkdir(path.c_str());
}

uint64_t SdCardPort::freeBytes() { return card::totalBytes() - card::usedBytes(); }

}  // namespace roro
