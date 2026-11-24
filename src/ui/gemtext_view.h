#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "gemtext.h"
#include "gemtext_layout.h"
#include "key_event.h"
#include "text_buffer.h"
#include "ui/theme.h"

namespace roro {

class Canvas;

// Gemtext drawn as a page, the same in the Gemini App, Notes (view mode) and Storage (CONTEXT.md:
// Gemtext): scrolling, the links chosen with Tab and followed with Enter, preformatted blocks moved
// sideways. It shows a window of a page's lines, `text`, which it doesn't own: a page bigger than memory
// allows is read a window at a time, and the view says when it wants the next one.
class GemtextView {
   public:
    // Lines [start, start + text.lineCount()) of a page of `total`. `preAtStart`: the window begins inside
    // a ``` block. `plain`: every line is text, drawn as it is (a .txt file, a page that isn't gemtext).
    // `windowed`: there are lines outside the window, read when asked for. Keeps the scroll position;
    // reset() goes to the top.
    void show(const gemini::TextBuffer& text, size_t start, size_t total, bool preAtStart, bool plain, bool windowed);
    void reset();

    struct Result {
        enum class Kind { None, Follow, Window } kind = Kind::None;
        std::string url;  // Follow: the link chosen
        size_t line = 0;  // Window: the line (of the whole page) the next window should start at
    };
    // Up and Down a row, Space (Aa Space) a screen, Ctrl Up and Down the top and the end, Left and Right
    // sideways, Tab (Aa Tab) the next link (the one before), Enter: follow it. False: not the view's key.
    bool onKey(const KeyEvent& e, Result& out);
    void toTop(Result& out);
    void toEnd(Result& out);

    void draw(Canvas& c, const theme::Rect& area);
    int drawnTo() const { return drawnTo_; }  // where the last line drawn ended, to write under it

    size_t topLine() const;  // the line (of the whole page) at the top
    void keepTop(size_t line);  // after a new window: that line at the top again, once laid out
    int scroll() const { return top_; }
    void setScroll(int y);  // going back to a page: where it was (pixels), once laid out
    bool loadingWindow() const { return wanted_; }
    void windowArrived() { wanted_ = false; }

    gemini::GemLine lineAt(size_t i) const;  // in the window
    const std::vector<uint32_t>& links() const { return links_; }  // window lines that are links
    bool moreAbove() const { return windowed_ && start_ > 0; }
    bool moreBelow() const { return windowed_ && text_ && start_ + text_->lineCount() < total_; }

   private:
    void analyse();
    void layout(Canvas& c);
    std::vector<std::string> rowsOf(Canvas& c, size_t i) const;
    void scrollTo(int y, Result& out);
    void selectLink(int direction, Result& out);
    void wantWindow(size_t line, Result& out);
    gemini::LineType typeOf(size_t i) const { return static_cast<gemini::LineType>(types_[i]); }

    const gemini::TextBuffer* text_ = nullptr;
    size_t start_ = 0, total_ = 0;
    bool preAtStart_ = false, plain_ = false, windowed_ = false;
    std::vector<uint8_t> types_;   // per line in the window: gemini::LineType
    std::vector<uint32_t> firstY_;  // per line, in pixels from the window's top, plus the total
    std::vector<uint32_t> links_;  // lines that are links
    bool dirty_ = true;
    int top_ = 0, hscroll_ = 0, height_ = 0, width_ = 0, drawnTo_ = 0;
    int selected_ = -1;  // into links_
    long keepLine_ = -1;
    int restoreY_ = -1;
    bool wanted_ = false;
};

}  // namespace roro
