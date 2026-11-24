#pragma once

#include "line_file.h"
#include "platform/card.h"

namespace roro::card {

// A gemini::ReadAt over a file open on the storage task: it seeks only when the offset isn't where the
// last read ended. For that task only, like the file.
inline gemini::ReadAt readerOf(File& f) {
    return [&f](uint32_t offset, uint8_t* into, size_t len) -> size_t {
        if (f.position() != offset && !f.seek(offset)) return 0;
        return f.read(into, len);
    };
}

}  // namespace roro::card
