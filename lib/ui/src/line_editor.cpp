#include "line_editor.h"

#include "utf8.h"

namespace roro {

void LineEditor::setText(const std::string& text) {
    text_ = text.substr(0, utf8::clampToBoundary(text, max_));
    cursor_ = text_.size();
}

bool LineEditor::insert(uint32_t codePoint) {
    std::string encoded = utf8::encode(codePoint);
    if (text_.size() + encoded.size() > max_) return false;
    text_.insert(cursor_, encoded);
    cursor_ += encoded.size();
    return true;
}

void LineEditor::backspace() {
    if (cursor_ == 0) return;
    size_t start = utf8::previous(text_, cursor_);
    text_.erase(start, cursor_ - start);
    cursor_ = start;
}

void LineEditor::left() { cursor_ = utf8::previous(text_, cursor_); }
void LineEditor::right() { cursor_ = utf8::next(text_, cursor_); }

}  // namespace roro
