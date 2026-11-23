#include "part_file.h"

#include <cstring>

namespace roro::files {

std::string PartFile::begin() {
    if (path_.empty() || path_[0] != '/' || path_.find("..") != std::string::npos || path_.back() == '/')
        return "not a file's path";
    if (size_ && card_.freeBytes() < uint64_t(size_) + kSpareBytes) return "not enough space";
    for (size_t slash = path_.find('/', 1); slash != std::string::npos; slash = path_.find('/', slash + 1))
        if (!card_.makeFolder(path_.substr(0, slash))) return "the card refused the folder " + path_.substr(0, slash);
    if (!card_.create(partPath())) return "the card refused " + partPath();
    hold_ = inUse().hold(partPath());
    written_ = readBack_ = 0;
    readFailed_ = checked_ = false;
    sha_ = Sha256();
    return "";
}

bool PartFile::append(const uint8_t* data, size_t len) {
    for (int attempt = 1; attempt <= kTries; attempt++) {
        if (card_.append(partPath(), data, len)) {
            written_ += len;
            return true;
        }
        // What a failed try left half written goes. But if the card holds less than was written before, bytes
        // it took earlier were lost with its write buffer: never extend the file to cover them (they would
        // read as zeros). The sender can't send them again: give up. (A loss that the failed try's own half
        // write happens to cover isn't seen here: the read-back after the last piece finds it.)
        uint32_t onCard = 0;
        if (!card_.size(partPath(), onCard) || onCard < written_) {
            lost_ = true;
            return false;
        }
        card_.truncate(partPath(), written_);
    }
    return false;
}

bool PartFile::checkSome(size_t budget) {
    if (readFailed_) return true;
    while (budget > 0) {
        size_t want = budget < sizeof buf_ ? budget : sizeof buf_;
        size_t n = card_.read(partPath(), readBack_, buf_, want);
        if (n == 0) return true;  // the end
        sha_.update(buf_, n);
        readBack_ += n;
        budget -= n;
    }
    return false;
}

std::string PartFile::checkResult(const uint8_t* sha256) {
    uint32_t expect = size_ ? size_ : written_;
    uint32_t onCard = 0;
    if (!card_.size(partPath(), onCard)) {
        sha_.finish(digest_);
        return "the card lost " + partPath();
    }
    if (onCard != expect || readBack_ != expect) {
        sha_.finish(digest_);
        return "the card holds " + std::to_string(onCard) + " bytes of " + std::to_string(expect);
    }
    sha_.finish(digest_);
    if (sha256 && std::memcmp(digest_, sha256, 32) != 0) return "what the card holds isn't what was sent";
    checked_ = true;
    return "";
}

std::string PartFile::place() {
    if (!checked_) return "not checked";
    if (card_.exists(path_)) card_.remove(path_);
    if (!card_.rename(partPath(), path_)) return "the card refused the name: the checked copy is " + partPath();
    hold_.release();
    return "";
}

void PartFile::abandon() {
    hold_.release();
    if (!checked_) card_.remove(partPath());
}

}  // namespace roro::files
