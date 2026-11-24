#include "ui/gemtext_view.h"

#include <algorithm>

#include "line_file.h"
#include "ui/fonts.h"
#include "ui/widgets.h"

namespace roro {

using namespace gemini;

namespace {

constexpr int kMargin = 3;
constexpr int kStep = 13;  // a row of the body font: what Up and Down scroll by
constexpr int kSideways = 8;  // characters

const lgfx::U8g2font* fontOf(Font f) {
    switch (f) {
        case Font::Bold: return &fonts::bold;
        case Font::Large: return &fonts::large;
        default: return &fonts::body;
    }
}

uint16_t colourOf(Ink i) {
    switch (i) {
        case Ink::Accent: return theme::kAccent;
        case Ink::Muted: return theme::kMuted;
        default: return theme::kText;
    }
}

size_t blockStart(size_t line) { return line - line % kIndexEvery; }

}  // namespace

void GemtextView::show(const TextBuffer& text, size_t start, size_t total, bool preAtStart, bool plain, bool windowed) {
    text_ = &text;
    start_ = start;
    total_ = total;
    preAtStart_ = preAtStart;
    plain_ = plain;
    windowed_ = windowed;
    selected_ = -1;
    analyse();
}

void GemtextView::reset() {
    top_ = hscroll_ = 0;
    selected_ = -1;
    keepLine_ = restoreY_ = -1;
    wanted_ = false;
    dirty_ = true;
}

void GemtextView::analyse() {
    // Sized exactly: a page's budget counts these bytes per line; growth by doubling would take twice that.
    std::vector<uint8_t>().swap(types_);
    std::vector<uint32_t>().swap(links_);
    size_t n = text_ ? text_->lineCount() : 0;
    types_.reserve(n);
    bool pre = preAtStart_;
    for (size_t i = 0; i < n; i++) {
        LineType t = plain_ ? LineType::Text : parseGemLine(text_->line(i), pre).type;
        types_.push_back(static_cast<uint8_t>(t));
        if (t == LineType::Link) links_.push_back(static_cast<uint32_t>(i));
    }
    links_.shrink_to_fit();
    dirty_ = true;
}

GemLine GemtextView::lineAt(size_t i) const {
    GemLine g;
    if (!text_ || i >= types_.size()) return g;
    LineType t = typeOf(i);
    if (t == LineType::Preformatted || t == LineType::Text) {
        g.type = t;
        g.text = text_->line(i);
        return g;
    }
    bool pre = false;
    return parseGemLine(text_->line(i), pre);
}

std::vector<std::string> GemtextView::rowsOf(Canvas& c, size_t i) const {
    Measure measure = [&c](Font f, const std::string& s) {
        c.setFont(fontOf(f));
        return static_cast<int>(c.textWidth(s.c_str()));
    };
    return gemini::rowsOf(lineAt(i), width_, measure);
}

void GemtextView::layout(Canvas& c) {
    size_t n = types_.size();
    std::vector<uint32_t>().swap(firstY_);
    firstY_.reserve(n + 1);
    uint32_t y = 0;
    for (size_t i = 0; i < n; i++) {
        firstY_.push_back(y);
        y += static_cast<uint32_t>(heightOf(typeOf(i), rowsOf(c, i).size()));
    }
    firstY_.push_back(y);
    dirty_ = false;
    int most = std::max(0, static_cast<int>(y) - height_);
    if (keepLine_ >= 0 && !wanted_) {  // a new window: back to the line that was on top
        long local = keepLine_ - static_cast<long>(start_);
        if (local >= 0 && local < static_cast<long>(n)) top_ = static_cast<int>(firstY_[local]);
        else if (local >= static_cast<long>(n)) top_ = most;  // the end (toEnd)
        keepLine_ = -1;
    }
    if (restoreY_ >= 0) {
        top_ = restoreY_;
        restoreY_ = -1;
    }
    top_ = std::max(0, std::min(top_, most));
}

size_t GemtextView::topLine() const {
    if (firstY_.size() < 2) return start_;
    size_t i = std::upper_bound(firstY_.begin(), firstY_.end() - 1, static_cast<uint32_t>(top_)) - firstY_.begin();
    return start_ + (i > 0 ? i - 1 : 0);
}

void GemtextView::keepTop(size_t line) { keepLine_ = static_cast<long>(line); }

void GemtextView::setScroll(int y) {
    restoreY_ = y;
    dirty_ = true;
}

void GemtextView::wantWindow(size_t line, Result& out) {
    if (wanted_) return;
    wanted_ = true;
    keepLine_ = static_cast<long>(topLine());
    out.kind = Result::Kind::Window;
    out.line = blockStart(line);
}

void GemtextView::scrollTo(int y, Result& out) {
    int total = firstY_.empty() ? 0 : static_cast<int>(firstY_.back());
    // A windowed page: near either end of the window, read the next part. The new window starts a block
    // before the line on top, so what's on screen stays.
    if (y + height_ > total - 2 * kStep && moreBelow()) wantWindow(topLine(), out);
    else if (y < 0 && moreAbove()) {
        size_t line = topLine(), back = text_->lineCount() / 2;  // about half a window above
        wantWindow(line > back ? line - back : 0, out);
    }
    top_ = std::max(0, std::min(y, std::max(0, total - height_)));
}

void GemtextView::toTop(Result& out) {
    selected_ = -1;
    if (moreAbove()) {
        wantWindow(0, out);
        keepLine_ = 0;
        return;
    }
    top_ = 0;
}

void GemtextView::toEnd(Result& out) {
    selected_ = -1;
    if (moreBelow()) {
        size_t lines = text_->lineCount();
        wantWindow(total_ > lines / 2 ? total_ - lines / 2 : 0, out);
        keepLine_ = static_cast<long>(total_);  // past the end: as far down as it goes
        return;
    }
    int total = firstY_.empty() ? 0 : static_cast<int>(firstY_.back());
    top_ = std::max(0, total - height_);
}

void GemtextView::selectLink(int direction, Result& out) {
    // A windowed page: past the window's last (or first) link, page on instead of wrapping.
    int last = static_cast<int>(links_.size()) - 1;
    if ((direction > 0 && moreBelow() && (links_.empty() || selected_ == last)) ||
        (direction < 0 && moreAbove() && (links_.empty() || selected_ == 0))) {
        selected_ = -1;
        scrollTo(top_ + direction * (height_ - kStep), out);
        return;
    }
    if (links_.empty() || firstY_.size() < 2) return;
    int count = static_cast<int>(links_.size());
    if (selected_ < 0) {
        // The first link on screen, or after it when going forward.
        selected_ = direction > 0 ? 0 : count - 1;
        for (int k = 0; k < count; k++)
            if (static_cast<int>(firstY_[links_[k]]) >= top_) {
                selected_ = direction > 0 ? k : std::max(0, k - 1);
                break;
            }
    } else selected_ = (selected_ + direction + count) % count;
    int y = static_cast<int>(firstY_[links_[selected_]]);
    int h = static_cast<int>(firstY_[links_[selected_] + 1]) - y;
    if (y < top_ || y + h > top_ + height_) scrollTo(y - kStep, out);
}

bool GemtextView::onKey(const KeyEvent& e, Result& out) {
    switch (e.key) {
        case Key::Up:
            if (e.ctrl) toTop(out);
            else scrollTo(top_ - kStep, out);
            return true;
        case Key::Down:
            if (e.ctrl) toEnd(out);
            else scrollTo(top_ + kStep, out);
            return true;
        case Key::Left: hscroll_ = std::max(0, hscroll_ - kSideways); return true;
        case Key::Right: hscroll_ += kSideways; return true;
        case Key::Tab: selectLink(e.shift ? -1 : 1, out); return true;
        case Key::Select:
            if (selected_ < 0) return false;
            out.kind = Result::Kind::Follow;
            out.url = lineAt(links_[selected_]).url;
            return true;
        case Key::Char:
            if (e.ch != ' ') return false;
            scrollTo(top_ + (e.shift ? -1 : 1) * (height_ - kStep), out);
            return true;
        default: return false;
    }
}

void GemtextView::draw(Canvas& c, const theme::Rect& area) {
    if (height_ != area.h || width_ != area.w - 2 * kMargin - 3) dirty_ = true;
    height_ = area.h;
    width_ = area.w - 2 * kMargin - 3;  // the scroll bar's room on the right
    if (dirty_) layout(c);
    drawnTo_ = area.y;
    if (types_.empty()) return;
    c.setClipRect(area.x, area.y, area.w, area.h);
    c.setTextDatum(top_left);
    size_t i = std::upper_bound(firstY_.begin(), firstY_.end() - 1, static_cast<uint32_t>(top_)) - firstY_.begin();
    i = i > 0 ? i - 1 : 0;
    for (; i < types_.size(); i++) {
        int y = area.y + static_cast<int>(firstY_[i]) - top_;
        if (y >= area.y + area.h) break;
        std::vector<std::string> rows = rowsOf(c, i);
        if (rows.empty()) continue;
        LineType t = typeOf(i);
        Style st = styleOf(t);
        bool chosen = selected_ >= 0 && links_[selected_] == i;
        c.setFont(fontOf(st.font));
        for (size_t r = 0; r < rows.size(); r++) {
            int ry = y + static_cast<int>(r) * st.rowHeight;
            if (ry + st.rowHeight <= area.y) continue;
            if (ry >= area.y + area.h) break;
            if (chosen) c.fillRect(area.x, ry, area.w - 3, st.rowHeight, theme::kSelection);
            c.setTextColor(chosen ? theme::kOnAccent : colourOf(st.ink));
            std::string text = rows[r];
            if (t == LineType::Preformatted) text = hscroll_ < static_cast<int>(text.size()) ? text.substr(hscroll_) : "";
            c.drawString(text.c_str(), area.x + kMargin, ry + 1);
        }
        int end = y + static_cast<int>(rows.size()) * st.rowHeight;
        if (st.rule) c.fillRect(area.x + kMargin, end + 1, width_, 1, theme::kMuted);
        drawnTo_ = end + st.below;
    }
    // Back to the App's area, as the screen set it: the App's dialogs and the help panel draw after.
    c.setClipRect(theme::kContent.x, theme::kContent.y, theme::kContent.w, theme::kContent.h);
    // Where on the page, on the right edge: over the whole page, also when only a window is in memory.
    int total = static_cast<int>(firstY_.back());
    if (windowed_ && total_ > 0) {
        int barH = std::max(6, static_cast<int>(area.h * types_.size() / total_ / 3));
        int y = static_cast<int>((area.h - barH) * topLine() / std::max<size_t>(1, total_ - 1));
        c.fillRect(area.x + area.w - 2, area.y + y, 2, barH, theme::kMuted);
    } else if (total > area.h) {
        int barH = std::max(6, area.h * area.h / total);
        c.fillRect(area.x + area.w - 2, area.y + (area.h - barH) * top_ / std::max(1, total - area.h), 2, barH, theme::kMuted);
    }
}

}  // namespace roro
