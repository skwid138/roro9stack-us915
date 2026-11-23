#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// about:start (Q78, Q84): the bookmarks, then the Saved Pages by capsule, newest first, then a few places to
// start. Within a memory budget (re-check item 3): up to 200 Saved Pages' paths, the bookmarks, a copy per capsule
// and the page twice over were held at once, estimated at 60 to 95 KB, more than is free beside Bluetooth.
namespace roro::gemini {

constexpr const char* kSavedRoot = "/gemini/saved";
constexpr size_t kMaxSavedListed = 200;
constexpr size_t kSavedEntryCost = 128;  // a path held while the list is read: its text, its block, the vector's

struct SavedPage {
    std::string path;  // /gemini/saved/host/…/name.gmi
    int64_t when = 0;  // its last write, 0 if unknown
};

// How many Saved Pages to read for a page of at most `room` bytes: the list is held beside it.
inline size_t savedToRead(size_t room) {
    size_t n = room / kSavedEntryCost;
    return n < kMaxSavedListed ? n : kMaxSavedListed;
}

// The page, at most `room` bytes and never under the header and the places to start: what doesn't fit is
// counted ("… and 12 more"), with `unread` Saved Pages that weren't read at all. `bookmarks`: the file's "=>"
// lines; `card`: false without a card. `saved` is sorted here.
std::string startPage(const std::string& bookmarks, bool card, std::vector<SavedPage>& saved, size_t unread, size_t room);

}  // namespace roro::gemini
