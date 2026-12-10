#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "roro_sha256.h"

namespace roro {

// One file sent over the USB serial console (scripts/sd_put.py), to put an Update File on the SD
// card without taking the card out. The sender writes `sd put <path> <size> <sha256>`, then the raw
// bytes, one chunk at a time, and waits for each chunk to be written before sending the next: the
// serial driver drops bytes once its receive buffer is full. The file lands as `<path>.part` and is
// renamed to `<path>` only once every byte has arrived, the checksum matches, and the copy read back
// from the card hashes the same: the received checksum doesn't prove the card kept the bytes (a
// write goes into a buffer, and a failed flush loses it: M3, 3 KB came back as zeros). Done can't be
// reached without that read-back, so no driver can skip it. The Debug Console's `put` uses it too.
class FileReceiver {
   public:
    static constexpr size_t kChunk = 1024;           // must stay below the serial receive buffer
    static constexpr uint32_t kTimeoutMs = 5000;     // silence, or a card job that never completes
    static constexpr uint32_t kMaxBytes = 8u << 20;  // larger than any app partition

    enum class State {
        Idle,
        Receiving,  // waiting for bytes of the current chunk
        Writing,    // chunk() is complete: append it to partPath(), then call chunkWritten()
        Verifying,  // everything written: read partPath() back, then cardChecked()
        Finishing,  // the card's copy is right: rename partPath() to path(), then finished()
        Done,
        Failed,     // error() says why; partPath() is to be removed unless partIsWhole()
    };

    // Parses "<path> <size> <sha256 hex>". Returns "" when the transfer starts, or what's wrong.
    std::string begin(const std::string& args, uint32_t nowMs);
    // Takes bytes for the current chunk; returns how many were used (none while a chunk waits).
    size_t feed(const uint8_t* data, size_t len, uint32_t nowMs);
    void chunkWritten(bool ok, uint32_t nowMs);
    // While Writing: the card held other than received() bytes before the chunk went on, so bytes
    // it took earlier were lost. The sender can't resend them: the transfer fails.
    void cardLost();
    // While Verifying: part of the file was read back (a long read-back is done in slices; each
    // one resets the clock, so only a stall times out).
    void readingBack(uint32_t nowMs);
    // While Verifying: the file as read back from the card, its size and its SHA-256 (nullptr when
    // it couldn't be read).
    void cardChecked(uint32_t bytesOnCard, const uint8_t digest[32], uint32_t nowMs);
    void finished(bool ok);
    void tick(uint32_t nowMs);
    void reset() { *this = FileReceiver(); }

    State state() const { return state_; }
    bool active() const { return state_ != State::Idle; }
    // Bytes still missing from the current chunk: read no more than this from the serial port.
    size_t wanted() const;
    const std::vector<uint8_t>& chunk() const { return chunk_; }
    const std::string& path() const { return path_; }
    std::string partPath() const { return path_ + ".part"; }
    uint32_t size() const { return size_; }
    uint32_t received() const { return received_; }
    const std::string& error() const { return error_; }
    const uint8_t* expectedSha() const { return expected_; }  // the sender's SHA-256
    // Failed once the card's copy was checked (the rename refused, or never answered): the old
    // file may be gone already, and partPath() holds the new one whole. It is kept, not removed.
    bool partIsWhole() const { return state_ == State::Failed && checked_; }

   private:
    void fail(const std::string& why);

    State state_ = State::Idle;
    bool checked_ = false;  // the card's copy read back and found right
    std::string path_;
    uint32_t size_ = 0;
    uint32_t received_ = 0;  // bytes in chunks already written
    uint8_t expected_[32] = {};
    Sha256 sha_;
    std::vector<uint8_t> chunk_;
    uint32_t lastActivityMs_ = 0;
    std::string error_;
};

}  // namespace roro
