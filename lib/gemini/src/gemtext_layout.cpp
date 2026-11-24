#include "gemtext_layout.h"

#include "text_wrap.h"

namespace roro::gemini {

Style styleOf(LineType t) {
    switch (t) {
        case LineType::Heading1: return {"", 0, Font::Large, Ink::Accent, 16, 2, false};
        case LineType::Heading2: return {"", 0, Font::Bold, Ink::Accent, 13, 3, true};
        case LineType::Heading3: return {"", 0, Font::Bold, Ink::Text, 13, 0, false};
        case LineType::ListItem: return {"\xC2\xB7 ", 2, Font::Body, Ink::Text, 13, 0, false};  // ·
        case LineType::Quote: return {"> ", 2, Font::Body, Ink::Muted, 13, 0, false};
        case LineType::Link: return {"\xC2\xBB ", 2, Font::Body, Ink::Accent, 13, 0, false};    // »
        default: return {"", 0, Font::Body, Ink::Text, 13, 0, false};
    }
}

std::vector<std::string> rowsOf(const GemLine& g, int width, const Measure& measure) {
    if (g.type == LineType::PreToggle) return {};
    if (g.type == LineType::Preformatted) return {displayText(g.text)};
    Style st = styleOf(g.type);
    MeasureText m = [&](const std::string& s) { return measure(st.font, s); };
    std::string full = st.prefix + displayText(g.text);
    std::vector<std::string> rows = wrapText(full, width, m);
    if (rows.empty()) rows.push_back("");
    // Rows after the first: the exact rest of the text (wrapText keeps every space but the one it breaks
    // at), wrapped again, narrower, behind the indent.
    if (rows.size() > 1 && st.indent > 0) {
        std::string indent(st.indent, ' ');
        std::string rest = full.substr(rows[0].size());
        if (!rest.empty() && rest[0] == ' ') rest.erase(0, 1);
        std::vector<std::string> more = wrapText(rest, width - m(indent), m);
        rows.resize(1);
        for (auto& r : more) rows.push_back(indent + r);
    }
    return rows;
}

int heightOf(LineType type, size_t rows) {
    if (rows == 0) return 0;
    Style st = styleOf(type);
    return static_cast<int>(rows) * st.rowHeight + st.below;
}

}  // namespace roro::gemini
