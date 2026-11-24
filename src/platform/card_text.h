#pragma once

#include <string>

#include "platform/card.h"

namespace roro::card {

// A small text file whole, on the storage task: false if it can't be read or is over `limit`.
inline bool readText(const std::string& path, std::string& into, size_t limit) {
    File f = open(path.c_str(), "r");
    if (!f) return false;
    size_t size = f.size();
    if (size > limit) {
        f.close();
        return false;
    }
    into.resize(size);
    size_t got = size ? f.read(reinterpret_cast<uint8_t*>(&into[0]), size) : 0;
    f.close();
    return got == size;
}

// Into `<path>.tmp`, then in its place: a card pulled mid-write keeps the file it had. On the storage task.
inline bool writeText(const std::string& path, const std::string& text) {
    std::string tmp = path + ".tmp";
    File f = open(tmp.c_str(), "w", true);
    if (!f) return false;
    bool written = f.write(reinterpret_cast<const uint8_t*>(text.data()), text.size()) == text.size();
    f.close();
    if (!written) {
        remove(tmp.c_str());
        return false;
    }
    remove(path.c_str());
    return rename(tmp, path);
}

}  // namespace roro::card
