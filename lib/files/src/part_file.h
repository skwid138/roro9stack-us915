#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

#include "card_port.h"
#include "in_use.h"
#include "roro_sha256.h"

namespace roro::files {

// A file arriving on the card, the one way (architecture review #1): `sd put` over USB, `put` over the Debug
// Console, Web Share's upload and scp each did it with its own rules. Written to <path>.part, read back from
// the card (its size, and its SHA-256 when the sender gave one), and only then put in <path>'s place.
//
//   begin()  room for it (its size and 64 KB), the folders above it, an empty .part, held in use (InUse)
//   append() each piece, tried up to three times; a failed try is cut back to what was there before, so
//            a write that half happened never leaves stray bytes; and if the card lost earlier bytes, it
//            gives up rather than fill the gap (M3: 3 KB came back as zeros)
//   check()  the whole .part read back, in slices if wanted (checkSome())
//   place()  the old file removed and the .part renamed; a refused rename keeps the checked .part, and
//            says where it is
//   abandon() the .part removed, unless it was checked whole
class PartFile {
   public:
    static constexpr uint64_t kSpareBytes = 64 * 1024;
    static constexpr int kTries = 3;

    // `size`: what the sender announced; 0 when it didn't (no room check, no size check).
    PartFile(CardPort& card, std::string path, uint32_t size) : card_(card), path_(std::move(path)), size_(size) {}

    const std::string& path() const { return path_; }
    std::string partPath() const { return path_ + ".part"; }
    uint32_t written() const { return written_; }

    std::string begin();  // "" or why not
    bool append(const uint8_t* data, size_t len);
    bool lost() const { return lost_; }  // append() failed because the card had lost earlier bytes

    // Reads the .part back: true once done (call again until then), at most `budget` bytes a call.
    bool checkSome(size_t budget);
    // After checkSome() is done: "" when the card holds `size` bytes (written() when no size was announced)
    // and, if `sha256` is given, those bytes. checked() from then on.
    std::string checkResult(const uint8_t* sha256);
    std::string check(const uint8_t* sha256) {  // all at once
        while (!checkSome(64 * 1024)) {}
        return checkResult(sha256);
    }
    bool checked() const { return checked_; }
    // After checkResult(): what was read back, and its SHA-256 (for a driver that also checks it itself,
    // as FileReceiver does).
    uint32_t readBack() const { return readBack_; }
    const uint8_t* digest() const { return digest_; }

    std::string place();  // "" or why not; only once checked()
    void abandon();

   private:
    CardPort& card_;
    std::string path_;
    uint32_t size_;
    uint32_t written_ = 0, readBack_ = 0;
    bool readFailed_ = false, checked_ = false, lost_ = false;
    Sha256 sha_;
    InUse::Hold hold_;  // the .part, in use from begin() until placed or abandoned
    uint8_t digest_[32] = {};
    uint8_t buf_[512];  // the read-back's: not on the storage task's stack, which has little to spare
};

}  // namespace roro::files
