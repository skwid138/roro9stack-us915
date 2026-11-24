#include "apps/page_file.h"

#include <esp_heap_caps.h>

#include <algorithm>
#include <mutex>

#include "fetch_rules.h"
#include "platform/card.h"
#include "platform/card_reader.h"
#include "services/storage_service.h"
#include "ui/gemtext_view.h"

namespace roro {

// What a job reads, shared with it: the main loop takes it once `done`.
struct PageFile::Load {
    std::mutex lock;
    bool done = false;
    std::string path, why;
    bool indexing = true;       // the first read: the index too
    uint32_t at = UINT32_MAX;   // indexing: open where this byte is
    size_t firstLine = 0;       // a window: from here
    size_t budget = 0;
    gemini::LineIndex index;    // a window: the index to read it with
    gemini::TextBuffer text;
    size_t start = 0;
    size_t found = static_cast<size_t>(-1);
};

namespace {

size_t budgetNow() {
    size_t free = heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    return std::min(PageFile::kMaxWindow, gemini::budget(free, gemini::kSteadyFloor));
}

size_t blockStart(size_t line) { return line - line % gemini::kIndexEvery; }

}  // namespace

std::string PageFile::open(const std::string& path, bool gemtext, uint32_t at) {
    close();
    size_t budget = budgetNow();
    if (budget < 2 * gemini::TextBuffer::kChunk) return "Not enough memory to show it";
    path_ = path;
    gemtext_ = gemtext;
    auto load = std::make_shared<Load>();
    load->path = path;
    load->at = at;
    load->budget = budget;
    start(load);
    return "";
}

void PageFile::close() {
    path_.clear();
    error_.clear();
    index_ = gemini::LineIndex();
    text_.clear();
    start_ = 0;
    pending_.reset();  // a job still running keeps its Load until it ends; nobody takes it
}

void PageFile::window(size_t firstLine) {
    if (!isOpen() || pending_) return;
    auto load = std::make_shared<Load>();
    load->path = path_;
    load->indexing = false;
    load->firstLine = blockStart(firstLine);
    load->index = index_;
    load->budget = budgetNow();
    start(load);
}

void PageFile::start(std::shared_ptr<Load> load) {
    pending_ = load;
    storage_.runJob([load]() {
        File f = card::open(load->path.c_str());
        std::string why;
        if (!f) why = "It can't be read";
        else {
            auto read = card::readerOf(f);
            size_t budget = load->budget;
            auto fits = [budget](size_t bytes, size_t lines) { return gemini::pageCost(bytes, lines) <= budget; };
            if (load->indexing) {
                load->index = gemini::indexLines(read, load->text, fits, load->at);
                load->found = load->index.foundLine;
                // Opened at a line past the first window: the window around it instead.
                if (load->found != static_cast<size_t>(-1) && load->found >= load->text.lineCount()) {
                    load->text.clear();
                    load->start = blockStart(load->found);
                    gemini::readLines(read, load->index, load->start, load->text, fits);
                }
            } else {
                load->start = load->firstLine;
                gemini::readLines(read, load->index, load->firstLine, load->text, fits);
            }
            f.close();
        }
        std::lock_guard<std::mutex> g(load->lock);
        load->why = why;
        load->done = true;
    });
}

bool PageFile::update(GemtextView& view) {
    if (!pending_) return false;
    std::shared_ptr<Load> load = pending_;
    {
        std::lock_guard<std::mutex> g(load->lock);
        if (!load->done) return false;
    }
    pending_.reset();
    error_ = load->why;
    if (!error_.empty()) {
        view.windowArrived();
        return true;
    }
    if (load->indexing) index_ = std::move(load->index);
    text_ = std::move(load->text);
    start_ = load->start;
    size_t entry = start_ / gemini::kIndexEvery;
    bool pre = gemtext_ && entry < index_.starts.size() && (index_.starts[entry] & gemini::kInPre);
    if (load->indexing) view.reset();
    view.windowArrived();
    view.show(text_, start_, index_.totalLines, pre, !gemtext_, index_.windowed || start_ > 0);
    if (load->indexing && load->found != static_cast<size_t>(-1)) view.keepTop(load->found);
    return true;
}

uint32_t PageFile::offsetOf(size_t line) {
    uint32_t at = UINT32_MAX;
    std::string path = path_;
    gemini::LineIndex index = index_;
    storage_.runAndWait([&]() {
        File f = card::open(path.c_str());
        if (!f) return;
        at = gemini::offsetOfLine(card::readerOf(f), index, line);
        f.close();
    });
    return at;
}

}  // namespace roro
