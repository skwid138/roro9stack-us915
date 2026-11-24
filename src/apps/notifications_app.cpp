#include "apps/notifications_app.h"

#include <algorithm>
#include <string>

#include "app_keys.h"
#include "platform/clock.h"
#include "services/clock_service.h"
#include "text_wrap.h"
#include "ui/fonts.h"
#include "ui/widgets.h"

namespace roro {

namespace {
constexpr int kWhenWidth = 58;  // "11-23 14:32", "59 min ago", in the small font
}

void NotificationsApp::onEnter() {
    log_.markSeen();
    selectedId_ = topId_ = log_.entries().empty() ? 0 : log_.entries().front().id;
    ask_.close();
    requestRedraw();
}

int NotificationsApp::selectedIndex() const {
    const auto& all = log_.entries();
    for (size_t i = 0; i < all.size(); i++)
        if (all[i].id == selectedId_) return static_cast<int>(i);
    return all.empty() ? -1 : 0;
}

void NotificationsApp::select(int index) {
    const auto& all = log_.entries();
    if (all.empty()) {
        selectedId_ = topId_ = 0;
        return;
    }
    index = index < 0 ? 0 : index >= static_cast<int>(all.size()) ? static_cast<int>(all.size()) - 1 : index;
    selectedId_ = all[index].id;
}

bool NotificationsApp::onKey(const KeyEvent& e) {
    if (ask_.onKey(e)) {
        auto answer = ask_.answer();
        if (answer && answer->confirmed()) log_.clear();
        requestRedraw();
        return true;
    }
    int at = selectedIndex();
    const auto& all = log_.entries();
    switch (e.key) {
        case Key::Up: select(at - 1); break;
        case Key::Down: select(at + 1); break;
        case Key::Select:
            if (at >= 0 && openApp)
                if (const char* app = notificationApp(all[at].source)) openApp(app);
            return true;
        case Key::Delete:
            if (at >= 0) {
                log_.remove(static_cast<size_t>(at));
                select(at);  // the one after it, or the last
            }
            break;
        case Key::Char:
            if ((e.ch == 'c' || e.ch == 'C') && !all.empty()) {
                ask_.ask({}, {"Cancel", "Clear"});
                break;
            }
            return true;
        case Key::Back: return false;
        default: return true;
    }
    requestRedraw();
    return true;
}

void NotificationsApp::update(uint32_t nowMs) {
    if (log_.takeChanged()) {
        log_.markSeen();  // in front: what comes is seen
        if (selectedIndex() < 0 || log_.entries().empty()) select(0);
        requestRedraw();
    }
    // The times are ages before the clock is set: drawn again each minute or so.
    if (nowMs - lastDrawMs_ >= 30000) {
        lastDrawMs_ = nowMs;
        requestRedraw();
    }
}

void NotificationsApp::draw(Canvas& c) {
    const auto& area = theme::kContent;
    const auto& all = log_.entries();
    c.setTextDatum(top_left);
    if (all.empty()) {
        c.setFont(&fonts::body);
        c.setTextColor(theme::kMuted);
        c.drawString("No Notifications yet.", area.x + 6, area.y + 16);
        return;
    }
    c.setFont(&fonts::body);
    auto measure = widgets::bodyMeasure(c);
    int textWidth = area.w - 10 - kWhenWidth;
    auto linesOf = [&](size_t i) { return wrapText(all[i].text, textWidth, measure); };

    // The first one shown: where it was, moved so the chosen one is whole on screen.
    int selected = selectedIndex(), top = 0;
    for (size_t i = 0; i < all.size(); i++)
        if (all[i].id == topId_) top = static_cast<int>(i);
    if (top > selected) top = selected;
    auto heightFrom = [&](int from, int to) {
        int h = 0;
        for (int i = from; i <= to; i++) h += static_cast<int>(linesOf(i).size()) * theme::kLineHeight + 1;
        return h;
    };
    while (top < selected && heightFrom(top, selected) > area.h) top++;
    topId_ = all[top].id;

    uint32_t now = nowMs();
    int64_t utc = clock_.utcNow();
    int y = area.y;
    for (int i = top; i < static_cast<int>(all.size()) && y < area.y + area.h; i++) {
        auto lines = linesOf(i);
        int h = static_cast<int>(lines.size()) * theme::kLineHeight;
        bool chosen = i == selected;
        if (chosen) c.fillRect(area.x, y, area.w - 4, h, theme::kSelection);
        uint16_t colour = all[i].level == NotificationLevel::Warning ? theme::kWarning
                          : all[i].level == NotificationLevel::Message || all[i].level == NotificationLevel::Quiet
                              ? theme::kMessage
                              : theme::kText;
        c.setFont(&fonts::body);
        c.setTextColor(chosen ? theme::kOnAccent : colour);
        for (size_t l = 0; l < lines.size(); l++)
            c.drawString(lines[l].c_str(), area.x + 4, y + 1 + static_cast<int>(l) * theme::kLineHeight);
        c.setFont(&fonts::small);
        c.setTextColor(chosen ? theme::kOnAccent : theme::kMuted);
        c.setTextDatum(top_right);
        c.drawString(notificationWhen(all[i].ms, now, utc).c_str(), area.x + area.w - 8, y + 3);
        c.setTextDatum(top_left);
        y += h;
        if (y < area.y + area.h) c.fillRect(area.x + 4, y, area.w - 12, 1, theme::kFaint);
        y += 1;
    }
    if (all.size() > 1) {  // where in the list: a bar on the right
        int barH = std::max(4, area.h / static_cast<int>(all.size()));
        int barY = area.y + (area.h - barH) * top / static_cast<int>(all.size() - 1);
        c.fillRect(area.x + area.w - 2, barY, 2, barH, theme::kMuted);
    }
    if (ask_.open())
        widgets::dialog(c, "Clear the Notifications?", "All " + std::to_string(all.size()) + " go from the list.", ask_.dialog());
}

void NotificationsApp::help(std::vector<KeyHelp>& out) const {
    if (ask_.open()) return keys::add(out, keys::kDialog);
    keys::add(out, keys::kNotifications);
}

}  // namespace roro
