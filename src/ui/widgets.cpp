#include "widgets.h"

#include <algorithm>

#include "fonts.h"
#include "icons.h"

namespace roro::widgets {

using namespace theme;

MeasureText bodyMeasure(Canvas& canvas) {
    return [&canvas](const std::string& s) {
        canvas.setFont(&fonts::body);
        return static_cast<int>(canvas.textWidth(s.c_str()));
    };
}

void icon(Canvas& c, int x, int y, const uint8_t* bits, int scale, uint16_t color) {
    for (int row = 0; row < icons::kGrid; ++row)
        for (int col = 0; col < icons::kGrid; ++col)
            if (bits[row * icons::kGrid / 8 + col / 8] & (0x80 >> (col % 8))) c.fillRect(x + col * scale, y + row * scale, scale, scale, color);
}

// The marks as lib/ui/src/status_bar.h lays them out, right to left; the App's name in what is left.
void statusBar(Canvas& c, const StatusInfo& info) {
    c.fillRect(0, 0, kWidth, kStatusBarHeight, kBar);
    c.setFont(&fonts::small);
    auto tone = [](status::Tone t) {
        switch (t) {
            case status::Tone::Muted: return kBarMuted;
            case status::Tone::Accent: return kAccent;
            case status::Tone::Warning: return kWarning;
            case status::Tone::Message: return kMessage;
            case status::Tone::Text: break;
        }
        return kText;
    };
    status::Layout l = status::layout(status::marks(info), kWidth, [&](const std::string& t) { return c.textWidth(t.c_str()); });
    c.setTextDatum(top_right);
    for (const status::Placed& p : l.marks) {
        int x = p.right;
        switch (p.mark.shape) {
            case status::Shape::Dot:  // M4, Q301: a dot after the radio mark
                c.fillRect(x - 4, 3, 3, 3, tone(p.mark.tone));
                continue;
            case status::Shape::Wifi:  // three signal bars, then the label
                for (int i = 0; i < 3; i++) {
                    int h = 2 + 2 * i;
                    c.fillRect(x - 10 + 4 * i, 9 - h, 3, h, i < p.mark.bars ? kText : kBackground);
                }
                x -= status::kBarsWidth;
                break;
            case status::Shape::Text: break;
        }
        c.setTextColor(tone(p.mark.tone));
        c.drawString(p.mark.text.c_str(), x, 2);
    }
    c.setTextDatum(top_left);
    c.setTextColor(kText);
    c.drawString(fitText(c, info.title, l.titleWidth).c_str(), status::kEdge, 2);  // shortened, not run into the marks
}

std::string fitText(Canvas& c, const std::string& text, int width) {
    if (c.textWidth(text.c_str()) <= width) return text;
    std::string cut = text;
    while (!cut.empty() && c.textWidth((cut + "..").c_str()) > width) cut.pop_back();
    while (!cut.empty() && cut.back() == ' ') cut.pop_back();
    return cut.empty() ? "" : cut + "..";
}

void list(Canvas& c, const ListModel& model, Rect area, const std::function<std::string(int)>& label,
          const std::function<std::string(int)>& value) {
    c.setFont(&fonts::body);
    c.setTextDatum(top_left);
    int rows = model.visibleRows();
    for (int row = 0; row < rows; row++) {
        int i = model.firstVisible() + row;
        if (i >= model.count()) break;
        int y = area.y + row * kLineHeight;
        bool selected = i == model.selected();
        if (selected) c.fillRect(area.x, y, area.w - 4, kLineHeight, kSelection);
        c.setTextColor(selected ? kOnAccent : kText);
        std::string name = label(i);
        c.drawString(name.c_str(), area.x + 4, y + 1);
        if (value) {
            // What the label leaves, a space between: a longer value is shortened, never drawn over the label.
            int room = area.w - 12 - c.textWidth(name.c_str()) - c.textWidth("  ");
            c.setTextColor(selected ? kOnAccent : kMuted);
            c.setTextDatum(top_right);
            c.drawString(fitText(c, value(i), std::max(0, room)).c_str(), area.x + area.w - 8, y + 1);
            c.setTextDatum(top_left);
        }
    }
    // Scrollbar
    if (model.count() > rows) {
        int barH = area.h * rows / model.count();
        int barY = area.y + (area.h - barH) * model.firstVisible() / (model.count() - rows);
        c.fillRect(area.x + area.w - 2, barY, 2, barH, kMuted);
    }
}

void textLines(Canvas& c, const std::vector<std::string>& lines, int firstLine, Rect area) {
    c.setFont(&fonts::body);
    c.setTextDatum(top_left);
    c.setTextColor(kText);
    int rows = area.h / kLineHeight;
    for (int row = 0; row < rows && firstLine + row < static_cast<int>(lines.size()); row++)
        c.drawString(lines[firstLine + row].c_str(), area.x + 4, area.y + row * kLineHeight + 1);
    int total = static_cast<int>(lines.size());
    if (total > rows) {
        int barH = area.h * rows / total;
        int barY = area.y + (area.h - barH) * firstLine / (total - rows);
        c.fillRect(area.x + area.w - 2, barY, 2, barH, kMuted);
    }
}

void lineEditor(Canvas& c, const LineEditor& editor, Rect area, bool focused) {
    c.setFont(&fonts::body);
    c.setTextDatum(top_left);
    c.drawRect(area.x, area.y, area.w, kLineHeight + 4, focused ? kAccent : kMuted);

    const std::string& text = editor.text();
    int cursorX = c.textWidth(text.substr(0, editor.cursor()).c_str());
    int visible = area.w - 8;
    int scroll = cursorX > visible ? cursorX - visible : 0;

    c.setClipRect(area.x + 2, area.y + 1, area.w - 4, kLineHeight + 2);
    c.setTextColor(kText);
    c.drawString(text.c_str(), area.x + 3 - scroll, area.y + 3);
    if (focused) c.fillRect(area.x + 3 + cursorX - scroll, area.y + 2, 1, kLineHeight, kAccent);
    c.clearClipRect();
}

void dialog(Canvas& c, const std::string& title, const std::string& message, const DialogModel& model,
            const std::string& big) {
    Rect box{16, 26, kWidth - 32, 92};
    c.fillRect(box.x, box.y, box.w, box.h, kBackground);
    c.drawRect(box.x, box.y, box.w, box.h, kAccent);
    c.setTextDatum(top_left);
    c.setFont(&fonts::bold);
    c.setTextColor(kText);
    c.drawString(title.c_str(), box.x + 6, box.y + 4);

    if (big.empty()) {
        auto lines = wrapText(message, box.w - 12, bodyMeasure(c));
        textLines(c, lines, 0, {box.x + 2, box.y + 20, box.w - 4, 3 * kLineHeight});
    } else {
        c.setFont(&fonts::body);
        c.drawString(message.c_str(), box.x + 6, box.y + 20);
        c.setFont(&fonts::large);
        c.setTextSize(2);  // 18x30
        c.setTextColor(kAccent);
        c.setTextDatum(top_center);
        c.drawString(big.c_str(), box.x + box.w / 2, box.y + 36);
        c.setTextSize(1);
        c.setTextDatum(top_left);
    }

    // Buttons, right-aligned.
    c.setFont(&fonts::body);
    int x = box.x + box.w - 6;
    const auto& buttons = model.buttons();
    for (int i = static_cast<int>(buttons.size()) - 1; i >= 0; i--) {
        int w = c.textWidth(buttons[i].c_str()) + 12;
        x -= w;
        bool selected = i == model.selected();
        if (selected) c.fillRect(x, box.y + box.h - 19, w, 15, kAccent);
        else c.drawRect(x, box.y + box.h - 19, w, 15, kMuted);
        c.setTextColor(selected ? kOnAccent : kText);
        c.drawString(buttons[i].c_str(), x + 6, box.y + box.h - 17);
        x -= 6;
    }
}

bool notice(Canvas& c, const Notice& n, theme::Rect area) {
    if (!n.shown()) return false;
    int bottom = area.y + area.h;
    c.setFont(&fonts::small);
    c.fillRect(area.x, bottom - 10, area.w, 10, kBackground);
    c.setTextColor(kWarning);
    c.setTextDatum(top_left);
    c.drawString(n.text().c_str(), area.x + 4, bottom - 9);
    return true;
}

void toast(Canvas& c, const Toast& t) {
    uint16_t color = t.level == NotificationLevel::Warning   ? kWarning
                     : t.level == NotificationLevel::Message || t.level == NotificationLevel::Quiet ? kMessage
                                                             : kAccent;
    c.setFont(&fonts::body);
    int w = c.textWidth(t.text.c_str()) + 16;
    if (w > kWidth - 8) w = kWidth - 8;
    int x = (kWidth - w) / 2, y = kHeight - 22;
    c.fillRect(x, y, w, 18, color);
    c.setTextColor(kOnAccent);
    c.setTextDatum(top_left);
    c.setClipRect(x + 4, y, w - 8, 18);
    c.drawString(t.text.c_str(), x + 8, y + 3);
    c.clearClipRect();
}

void volumeBar(Canvas& c, int level) {
    const int w = 150, h = 34, x = (kWidth - w) / 2, y = kContent.y + (kContent.h - h) / 2;
    c.fillRect(x, y, w, h, kBackground);
    c.drawRect(x, y, w, h, kAccent);
    c.setFont(&fonts::body);
    c.setTextColor(kText);
    c.setTextDatum(top_center);
    std::string label = level ? "Volume " + std::to_string(level) + "/10" : "Muted";
    c.drawString(label.c_str(), kWidth / 2, y + 4);
    c.setTextDatum(top_left);
    const int steps = 10, gap = 2, stepW = 11, stepH = 7;
    int left = x + (w - (steps * stepW + (steps - 1) * gap)) / 2, top = y + 21;
    for (int i = 0; i < steps; i++) {
        int sx = left + i * (stepW + gap);
        if (i < level) c.fillRect(sx, top, stepW, stepH, kAccent);
        else c.drawRect(sx, top, stepW, stepH, kMuted);
    }
}

void help(Canvas& c, const HelpModel& model) {
    const auto& area = kContent;
    c.fillRect(area.x, area.y, area.w, area.h, kBackground);
    c.setTextDatum(top_left);
    c.setFont(&fonts::bold);
    c.setTextColor(kAccent);
    c.drawString(("Keys: " + model.title()).c_str(), 4, area.y + 1);
    c.drawFastHLine(4, area.y + 13, area.w - 8, kMuted);

    const int top = area.y + 16, keysX = 4, actionX = 70;
    const auto& rows = model.rows();
    int count = static_cast<int>(rows.size());
    for (int row = 0; row < model.visibleRows(); row++) {
        int i = model.top() + row;
        if (i >= count) break;
        int y = top + row * kLineHeight;
        if (!rows[i].action) {  // a heading
            c.setFont(&fonts::bold);
            c.setTextColor(kMuted);
            c.drawString(rows[i].keys, keysX, y);
            continue;
        }
        c.setFont(&fonts::body);
        c.setTextColor(kAccent);
        c.drawString(rows[i].keys, keysX, y);
        c.setTextColor(kText);
        c.drawString(rows[i].action, actionX, y);
    }
    if (count > model.visibleRows()) {
        int h = model.visibleRows() * kLineHeight;
        int barH = h * model.visibleRows() / count;
        int barY = top + (h - barH) * model.top() / (count - model.visibleRows());
        c.fillRect(area.x + area.w - 2, barY, 2, barH, kMuted);
    }
}

}  // namespace roro::widgets
