#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

#include "line_file.h"
#include "text_buffer.h"

namespace roro {

class GemtextView;
class StorageService;

// A text file on the card shown as a page (a Note in view mode, a .gmi in Storage): read on the storage
// task, a window of lines at a time (line_file.h), so a megabyte costs what a window does. Reading is a
// job: update() hands the lines to the view when they are in.
class PageFile {
   public:
    static constexpr size_t kMaxWindow = 24 * 1024;  // two of them while the next one is read

    explicit PageFile(StorageService& storage) : storage_(storage) {}

    // Starts reading `path`: Gemtext, or plain text drawn as it is. `at`: a byte offset to open at (the
    // editor's cursor), or none. "" once started, or why not.
    std::string open(const std::string& path, bool gemtext, uint32_t at = UINT32_MAX);
    void close();  // the lines go
    bool isOpen() const { return !path_.empty(); }
    bool reading() const { return pending_ != nullptr; }
    const std::string& path() const { return path_; }
    const std::string& error() const { return error_; }  // a read that failed

    // The view asked for the window from `firstLine`.
    void window(size_t firstLine);
    // True once lines came in: they are in the view (and the error, if any, in error()).
    bool update(GemtextView& view);
    // Where a line starts in the file, for the editor to open there (read on the storage task).
    uint32_t offsetOf(size_t line);

   private:
    struct Load;
    void start(std::shared_ptr<Load> load);

    StorageService& storage_;
    std::string path_, error_;
    bool gemtext_ = true;
    gemini::LineIndex index_;
    gemini::TextBuffer text_;
    size_t start_ = 0;
    std::shared_ptr<Load> pending_;
};

}  // namespace roro
