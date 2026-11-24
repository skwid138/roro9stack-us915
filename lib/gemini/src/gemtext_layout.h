#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "gemtext.h"

namespace roro::gemini {

// How Gemtext is laid out on the screen, the same in the Gemini App, Notes and Storage (the drawing is
// src/ui/gemtext_view's): each kind of line's font, colour, prefix and height. Headings have three
// levels: a large font for the first, a bold one with a rule under it for the second, bold for the third.
enum class Font : uint8_t { Body, Bold, Large };
enum class Ink : uint8_t { Text, Accent, Muted };

struct Style {
    const char* prefix;  // before the first row: a bullet, a link's mark
    int indent;          // characters before the rows after it
    Font font;
    Ink ink;
    int rowHeight;  // pixels
    int below;      // pixels of space after the line
    bool rule;      // a line under it, in that space
};

Style styleOf(LineType type);

// Width in pixels of text in a font.
using Measure = std::function<int(Font, const std::string&)>;

// A line's rows as drawn, no wider than `width`: the prefix on the first, the indent on the rest. A
// preformatted line is one row, however wide (it moves sideways); a ``` line has none.
std::vector<std::string> rowsOf(const GemLine& line, int width, const Measure& measure);

// Its height in pixels, with that many rows.
int heightOf(LineType type, size_t rows);

}  // namespace roro::gemini
