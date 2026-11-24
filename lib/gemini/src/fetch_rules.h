#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

#include "key_value_store.h"
#include "memory_room.h"
#include "text_buffer.h"

// What a Gemini fetch decides, apart from the sockets and the card (architecture review, finding #5): the
// memory a page may take (Q86), the response header as its bytes arrive, the certificate's pin (Q71),
// redirects (Q72) and a Saved Page's first line (Q82). Fed values and bytes, so tested on a PC; the
// Gemini Service does the TLS and the card around them.
namespace roro::gemini {

// Q86: no fetch below kStartFloor free; once the page is in, kSteadyFloor left; while the connection is
// open, kTransientFloor. A start is the fetch's measured cost (memory::cost::kGemini) less its task's 6 KB stack,
// already taken when it checks: 19 KB for the connection, so it leaves kTransientFloor besides, in kMargin's place
// (a full 16 KB record can arrive on top: ADR 0006); the page's budget keeps the floors after that (a 165 KB page
// beside Bluetooth went no lower than 11 KB). kTransientFloor and kSteadyFloor are decisions, not costs: 30 KB left
// once a page is in lets one of about 20 KB stay beside Bluetooth (54 KB free), the owner's choice. They were 55
// and 40.
constexpr size_t kTransientFloor = 20 * 1024;
constexpr size_t kStartFloor = memory::cost::kGemini - 6144 + 1024 + kTransientFloor;  // 40 KB: the connection, its task's block, and 20
constexpr size_t kSteadyFloor = 30 * 1024;
constexpr size_t kMaxBody = 64 * 1024;  // Q74: a page in RAM
constexpr size_t kBytesPerLine = 16;    // a line's cost beside its text (index, references)

// What a page in memory costs: its text, and so much a line.
inline size_t pageCost(size_t bytes, size_t lines) { return bytes + lines * kBytesPerLine; }
// What a page may take with `freeBytes` free, `floor` to be left and the next chunk to come.
inline size_t budget(size_t freeBytes, size_t floor) {
    return freeBytes > floor + TextBuffer::kChunk ? freeBytes - floor - TextBuffer::kChunk : 0;
}

// Receiving into RAM (no card): why the page is cut before taking `incoming` more bytes, or "". `freeBefore`:
// what was free before the connection (it comes back once it closes); `freeNow`: what is free now.
std::string whyCut(size_t bytes, size_t lines, size_t incoming, size_t freeBefore, size_t freeNow);

// The response's header line, fed the bytes as they arrive: done() once its line end is in.
class HeaderReader {
   public:
    static constexpr size_t kMaxLength = 1100;  // 2 digits, a space, a 1024-byte meta, and some
    // Takes bytes up to the line end, and returns how many: those after it are the body's.
    size_t feed(const char* data, size_t len);
    bool done() const { return done_; }
    bool tooLong() const { return tooLong_; }
    const std::string& line() const { return line_; }

   private:
    std::string line_;
    bool done_ = false, tooLong_ = false;
};

// Trust on first use (Q71): the first certificate a host shows is kept under `key`; later ones must match.
// At most kMaxPins are kept, the least recently used going first: each is an NVS entry in the space Wi-Fi,
// Bluetooth's bonds and every setting share, and one per capsule ever visited filled it (review #5). Their
// order is kPinOrder's (keys, "," between them); a pin made before it isn't in it, and stays.
enum class Pin { First, Same, Changed };
constexpr size_t kMaxPins = 32;
constexpr const char* kPinOrder = "gm_pins";
Pin checkPin(KeyValueStore& store, const std::string& key, const std::string& presented, std::string& pinned);
// A changed certificate accepted (`gemini trust`): pinned in its place, as used now.
void setPin(KeyValueStore& store, const std::string& key, const std::string& fingerprint);

// A redirect from `url` to `meta`, after `hop` of them (Q72): where to go next, or why not.
struct Hop {
    std::string next;   // "" when not followed
    std::string error;  // why not
};
constexpr int kMaxRedirects = 5;
Hop nextHop(const std::string& url, const std::string& meta, int hop);

// A Saved Page's first line (Q82): "> Saved from <url> on <date>".
std::string savedMark(const std::string& url, const std::string& date);
// Its URL and date, both "" if `line` isn't one.
bool parseSavedMark(const std::string& line, std::string& url, std::string& date);

}  // namespace roro::gemini
