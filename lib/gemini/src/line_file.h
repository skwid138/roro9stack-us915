#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <vector>

#include "text_buffer.h"

namespace roro::gemini {

// A text file read a window of lines at a time, for a page bigger than memory allows (the Gemini App's
// pages, a Note or a file in Storage shown as a page): one pass counts the lines and indexes every
// kIndexEvery-th, loading lines while the budget lasts; another window is read from the index later.
// `read` reads the file at an offset (0 bytes: its end); the callers run it on the storage task.
using ReadAt = std::function<size_t(uint32_t offset, uint8_t* into, size_t len)>;

constexpr size_t kIndexEvery = 64;      // lines between index entries
constexpr size_t kMaxLineBytes = 8192;  // a longer line is cut, the rest of it dropped
constexpr uint32_t kInPre = 0x80000000u;  // an index entry's bit 31: that line is inside a ``` block

struct LineIndex {
    std::vector<uint32_t> starts;  // where every kIndexEvery-th line starts (| kInPre)
    size_t totalLines = 0;
    bool windowed = false;  // not every line fitted the first window
    // The line a byte offset asked for is in (the index's `findLineOf`), or SIZE_MAX.
    size_t foundLine = static_cast<size_t>(-1);
};

// One pass over the file: the index, and lines from the first into `text` while `fits(bytes, lines)` of
// what `text` would hold says so. `findLineOf`: the line that byte offset is in goes in foundLine.
LineIndex indexLines(const ReadAt& read, TextBuffer& text, const std::function<bool(size_t bytes, size_t lines)>& fits,
                     uint32_t findLineOf = UINT32_MAX);

// Lines from `firstLine` on into `text`, while `fits` says so.
void readLines(const ReadAt& read, const LineIndex& index, size_t firstLine, TextBuffer& text,
               const std::function<bool(size_t bytes, size_t lines)>& fits);

// Where a line starts in the file (for the editor, to open where the page was), or UINT32_MAX.
uint32_t offsetOfLine(const ReadAt& read, const LineIndex& index, size_t line);

// Whether a window starting at `firstLine` begins inside a ``` block, from the index entry before it and
// the lines between (gemtext only).
bool preAt(const ReadAt& read, const LineIndex& index, size_t firstLine);

}  // namespace roro::gemini
