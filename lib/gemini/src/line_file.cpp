#include "line_file.h"

#include <string>

namespace roro::gemini {

namespace {

// Reads the file in order from an offset, 512 bytes at a time, a line at a time.
class Lines {
   public:
    Lines(const ReadAt& read, uint32_t from) : read_(read), offset_(from) {}
    // The next line, without its LF (a CR before it kept: the TextBuffer drops it). False at the end.
    bool next(std::string& line, uint32_t& start) {
        line.clear();
        start = offset_;
        bool any = false;
        for (;;) {
            if (at_ == len_) {
                len_ = read_(offset_, buf_, sizeof buf_);
                at_ = 0;
                if (len_ == 0) return any;
            }
            any = true;
            char c = static_cast<char>(buf_[at_++]);
            offset_++;
            if (c == '\n') return true;
            if (line.size() < kMaxLineBytes) line += c;
        }
    }

   private:
    const ReadAt& read_;
    uint32_t offset_;
    uint8_t buf_[512];
    size_t at_ = 0, len_ = 0;
};

bool isToggle(const std::string& line) { return line.compare(0, 3, "```") == 0; }

}  // namespace

LineIndex indexLines(const ReadAt& read, TextBuffer& text, const std::function<bool(size_t, size_t)>& fits, uint32_t findLineOf) {
    LineIndex index;
    Lines lines(read, 0);
    std::string line;
    uint32_t start = 0;
    bool pre = false, loading = true;
    while (lines.next(line, start)) {
        if (index.totalLines % kIndexEvery == 0) index.starts.push_back(start | (pre ? kInPre : 0));
        if (findLineOf != UINT32_MAX && start <= findLineOf) index.foundLine = index.totalLines;
        if (isToggle(line)) pre = !pre;
        if (loading) {
            if (!fits(text.bytes() + line.size() + 1, text.lineCount() + 1)) loading = false;
            else {
                line += '\n';
                text.append(line.data(), line.size());
            }
        }
        index.totalLines++;
    }
    text.finish();
    index.windowed = !loading;
    return index;
}

void readLines(const ReadAt& read, const LineIndex& index, size_t firstLine, TextBuffer& text,
               const std::function<bool(size_t, size_t)>& fits) {
    size_t entry = firstLine / kIndexEvery;
    if (entry >= index.starts.size()) return;
    Lines lines(read, index.starts[entry] & ~kInPre);
    size_t lineNo = entry * kIndexEvery;
    std::string line;
    uint32_t start = 0;
    while (lines.next(line, start)) {
        if (lineNo++ < firstLine) continue;
        if (!fits(text.bytes() + line.size() + 1, text.lineCount() + 1)) break;
        line += '\n';
        text.append(line.data(), line.size());
    }
    text.finish();
}

uint32_t offsetOfLine(const ReadAt& read, const LineIndex& index, size_t target) {
    size_t entry = target / kIndexEvery;
    if (entry >= index.starts.size()) return UINT32_MAX;
    Lines lines(read, index.starts[entry] & ~kInPre);
    std::string line;
    uint32_t start = 0;
    for (size_t n = entry * kIndexEvery; lines.next(line, start); n++)
        if (n == target) return start;
    return UINT32_MAX;
}

bool preAt(const ReadAt& read, const LineIndex& index, size_t firstLine) {
    size_t entry = firstLine / kIndexEvery;
    if (entry >= index.starts.size()) return false;
    bool pre = (index.starts[entry] & kInPre) != 0;
    Lines lines(read, index.starts[entry] & ~kInPre);
    std::string line;
    uint32_t start = 0;
    for (size_t n = entry * kIndexEvery; n < firstLine && lines.next(line, start); n++)
        if (isToggle(line)) pre = !pre;
    return pre;
}

}  // namespace roro::gemini
