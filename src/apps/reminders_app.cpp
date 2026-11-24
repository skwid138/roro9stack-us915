#include "apps/reminders_app.h"

#include <algorithm>

#include "app_keys.h"
#include "platform/clock.h"
#include "services/storage_service.h"
#include "ui/canvas.h"
#include "ui/fonts.h"
#include "ui/widgets.h"

namespace roro {

using namespace reminders;

namespace {

const char* kMonths[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
const char* kDays[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};

// The next full hour from now; before the clock is set, a morning to start from.
int64_t startingTime(int64_t now) {
    if (now < 0) return fromLocal(2026, 1, 1, 9, 0);
    int y, mo, d, h, mi;
    toLocal(now, y, mo, d, h, mi);
    return fromLocal(y, mo, d, h + 1, 0);
}

}  // namespace

void RemindersApp::onEnter() {
    reminders_.seen();
    view_ = View::List;
    ask_.close();
    notice_.clear();
    refresh();
    requestRedraw();
}

void RemindersApp::say(const std::string& text) {
    notice_.say(text, nowMs());
    requestRedraw();
}

void RemindersApp::refresh() {
    uint32_t keep = selected() ? selected()->id : 0;
    order_.clear();
    for (const Reminder* r : reminders_.book().sorted()) order_.push_back(r->id);
    rows_.setCount(static_cast<int>(order_.size()));
    for (size_t i = 0; i < order_.size(); i++)
        if (order_[i] == keep) rows_.select(static_cast<int>(i));
    revision_ = reminders_.revision();
}

const Reminder* RemindersApp::selected() const {
    int i = rows_.selected();
    if (i < 0 || i >= static_cast<int>(order_.size())) return nullptr;
    return reminders_.book().find(order_[i]);
}

void RemindersApp::update(uint32_t nowMs) {
    if (reminders_.revision() != revision_) {
        refresh();
        if (view_ == View::List) reminders_.seen();  // in front: what fires is seen
        requestRedraw();
    }
    if (nowMs - lastDrawMs_ >= 30000 || notice_.expired(nowMs)) requestRedraw();  // "in 25 min" moves on
}

void RemindersApp::help(std::vector<KeyHelp>& out) const {
    if (ask_.open()) return keys::add(out, keys::kDialog);
    if (view_ == View::Form) keys::add(out, keys::kReminderForm);
    else keys::add(out, keys::kReminders);
}

bool RemindersApp::onKey(const KeyEvent& e) {
    requestRedraw();
    if (ask_.onKey(e)) {
        auto a = ask_.answer();
        if (a && a->confirmed() && a->what == Ask::Delete && selected()) reminders_.remove(selected()->id);
        if (a && a->confirmed() && a->what == Ask::ClearDone) {
            size_t n = reminders_.clearDone();
            say(std::to_string(n) + (n == 1 ? " cleared" : " cleared"));
        }
        refresh();
        return true;
    }
    return view_ == View::Form ? onFormKey(e) : onListKey(e);
}

bool RemindersApp::onListKey(const KeyEvent& e) {
    if (e.key == Key::Back) return false;
    uint32_t ch = e.key == Key::Char ? (e.ch >= 'A' && e.ch <= 'Z' ? e.ch + 32 : e.ch) : 0;
    switch (e.key) {
        case Key::Up: rows_.up(); return true;
        case Key::Down: rows_.down(); return true;
        case Key::Left: rows_.pageUp(); return true;
        case Key::Right: rows_.pageDown(); return true;
        case Key::Select:
            if (selected()) openForm(selected());
            return true;
        case Key::Delete: ch = 'd'; break;
        default: break;
    }
    if (!storage_.state().present) return say("No SD card: reminders are kept on it"), true;
    if (ch == 'n') {
        // Not before the book is read: the hundred are counted on it (one made meanwhile would be kept all the same).
        if (!reminders_.loaded()) return say("Reading the reminders..."), true;
        if (reminders_.book().all().size() >= ReminderBook::kMost) return say("A hundred reminders: clear some first"), true;
        openForm(nullptr);
    } else if (ch == 'd' && selected()) {
        ask_.ask(Ask::Delete, {"Cancel", "Delete"});
    } else if (ch == 'c') {
        if (reminders_.book().pending() == reminders_.book().all().size()) say("No past reminders");
        else ask_.ask(Ask::ClearDone, {"Cancel", "Clear"});
    }
    return true;
}

void RemindersApp::openForm(const Reminder* r) {
    isNew_ = r == nullptr;
    if (r) editing_ = *r;
    else {
        editing_ = Reminder();
        editing_.at = startingTime(reminders_.now());
    }
    name_.setText(editing_.name);
    description_.setText(editing_.description);
    field_ = Field::Name;
    part_ = Part::Day;
    view_ = View::Form;
}

// The part of the time chosen, a step on (the minutes by 5, or 1 with Aa); mktime carries it over.
void RemindersApp::change(int step) {
    int y, mo, d, h, mi;
    toLocal(editing_.at, y, mo, d, h, mi);
    switch (part_) {
        case Part::Day: d += step; break;
        case Part::Month: mo += step; break;
        case Part::Year: y += step; break;
        case Part::Hour: h += step; break;
        case Part::Minute: mi += step; break;
    }
    if (part_ == Part::Month) {  // 31 January, a month on: the last of February, not 3 March
        int day = d;
        int64_t first = fromLocal(y, mo, 1, h, mi);
        int y2, mo2, d2, h2, mi2;
        toLocal(first, y2, mo2, d2, h2, mi2);
        editing_.at = fromLocal(y2, mo2, day, h, mi);
        toLocal(editing_.at, y, mo, d, h, mi);
        if (mo != mo2) editing_.at = fromLocal(y2, mo2 + 1, 0, h, mi);  // day 0: the month's last
        return;
    }
    editing_.at = fromLocal(y, mo, d, h, mi);
}

bool RemindersApp::onFormKey(const KeyEvent& e) {
    auto nextField = [&](int dir) {
        int f = (static_cast<int>(field_) + dir + 4) % 4;
        field_ = static_cast<Field>(f);
    };
    if (e.key == Key::Back) {  // nothing kept
        view_ = View::List;
        return true;
    }
    if (e.key == Key::Select) {
        editing_.name = name_.text();
        editing_.description = description_.text();
        if (editing_.name.empty()) {
            field_ = Field::Name;
            return say("A name first"), true;
        }
        editing_.done = false;  // kept is set again: in the past, it fires now
        uint32_t id = isNew_ ? reminders_.add(editing_) : (reminders_.update(editing_) ? editing_.id : 0);
        if (!id) return say("Not kept: the book is full"), true;
        view_ = View::List;
        refresh();
        for (size_t i = 0; i < order_.size(); i++)
            if (order_[i] == id) rows_.select(static_cast<int>(i));
        if (reminders_.now() >= 0 && editing_.at <= reminders_.now()) say("In the past: it fires now");
        return true;
    }
    if (e.key == Key::Tab) {
        nextField(e.shift ? -1 : 1);
        return true;
    }
    LineEditor* text = field_ == Field::Name ? &name_ : field_ == Field::Description ? &description_ : nullptr;
    if (text) {
        switch (e.key) {
            case Key::Char: text->insert(e.ch); break;
            case Key::Delete: text->backspace(); break;
            case Key::Left: text->left(); break;
            case Key::Right: text->right(); break;
            case Key::Up: nextField(-1); break;
            case Key::Down: nextField(1); break;
            default: break;
        }
        return true;
    }
    if (field_ == Field::When) {
        int step = part_ == Part::Minute && !e.shift ? 5 : 1;
        switch (e.key) {
            case Key::Up: change(step); break;
            case Key::Down: change(-step); break;
            case Key::Left: part_ = static_cast<Part>(std::max(0, static_cast<int>(part_) - 1)); break;
            case Key::Right: part_ = static_cast<Part>(std::min(4, static_cast<int>(part_) + 1)); break;
            default: break;
        }
        return true;
    }
    // The repeat: once, daily, weekly, round.
    if (e.key == Key::Up || e.key == Key::Right) editing_.repeat = static_cast<Repeat>((static_cast<int>(editing_.repeat) + 1) % 3);
    if (e.key == Key::Down || e.key == Key::Left) editing_.repeat = static_cast<Repeat>((static_cast<int>(editing_.repeat) + 2) % 3);
    return true;
}

void RemindersApp::draw(Canvas& c) {
    lastDrawMs_ = nowMs();
    if (view_ == View::Form) drawForm(c);
    else drawList(c);
    widgets::notice(c, notice_, theme::kContent);
    if (ask_.isAbout(Ask::Delete) && selected())
        widgets::dialog(c, "Delete this reminder?", selected()->name, ask_.dialog());
    if (ask_.isAbout(Ask::ClearDone)) {
        size_t past = reminders_.book().all().size() - reminders_.book().pending();
        widgets::dialog(c, "Clear the past reminders?", std::to_string(past) + (past == 1 ? " goes" : " go") + " from the list.", ask_.dialog());
    }
}

void RemindersApp::drawList(Canvas& c) {
    const auto& area = theme::kContent;
    c.setTextDatum(top_left);
    c.setFont(&fonts::small);
    int64_t now = reminders_.now();
    bool clock = reminders_.clockSet();
    c.setTextColor(clock ? theme::kMuted : theme::kWarning);
    c.drawString(clock ? "/reminders" : "The clock isn't set: they wait for it", 4, area.y + 1);
    if (clock) {
        c.setTextDatum(top_right);
        c.drawString((std::to_string(reminders_.book().pending()) + " to come").c_str(), area.w - 4, area.y + 1);
        c.setTextDatum(top_left);
    }
    int top = area.y + 10;
    c.setFont(&fonts::body);
    if (!storage_.state().present) {
        c.setTextColor(theme::kWarning);
        c.drawString("No SD card", 4, top + 4);
        c.setTextColor(theme::kMuted);
        c.drawString("Reminders are kept on the card.", 4, top + 4 + theme::kLineHeight);
        return;
    }
    if (order_.empty()) {
        c.setTextColor(theme::kMuted);
        c.drawString(reminders_.loaded() ? "No reminders yet." : "Reading the reminders...", 4, top + 4);
        return;
    }
    for (int r = 0; r < rows_.visibleRows(); r++) {
        int i = rows_.firstVisible() + r;
        if (i >= static_cast<int>(order_.size())) break;
        const Reminder* rem = reminders_.book().find(order_[i]);
        if (!rem) continue;
        int y = top + r * theme::kLineHeight;
        bool chosen = i == rows_.selected();
        if (chosen) c.fillRect(area.x, y, area.w - 4, theme::kLineHeight, theme::kSelection);
        std::string when = clock ? whenText(rem->at, now) : "";
        if (!clock) {
            int yy, mo, d, h, mi;
            toLocal(rem->at, yy, mo, d, h, mi);
            char buf[24];
            std::snprintf(buf, sizeof buf, "%d %s %02d:%02d", d, kMonths[mo - 1], h, mi);
            when = buf;
        }
        if (rem->repeat != Repeat::Once) when = std::string(rem->repeat == Repeat::Daily ? "daily " : "weekly ") + when;
        c.setTextColor(chosen ? theme::kOnAccent : rem->done ? theme::kMuted : theme::kText);
        int whenW = static_cast<int>(c.textWidth(when.c_str()));
        c.drawString(widgets::fitText(c, rem->name, area.w - whenW - 16).c_str(), 4, y + 1);
        c.setTextColor(chosen ? theme::kOnAccent : theme::kMuted);
        c.setTextDatum(top_right);
        c.drawString(when.c_str(), area.w - 8, y + 1);
        c.setTextDatum(top_left);
    }
    // The chosen one's description, under the list.
    const Reminder* s = selected();
    if (s && !s->description.empty()) {
        c.setFont(&fonts::small);
        c.setTextColor(theme::kMuted);
        c.drawString(widgets::fitText(c, s->description, area.w - 8).c_str(), 4, area.y + area.h - 9);
    }
}

void RemindersApp::drawForm(Canvas& c) {
    const auto& area = theme::kContent;
    c.setTextDatum(top_left);
    auto label = [&](const char* text, int y, bool on) {
        c.setFont(&fonts::small);
        c.setTextColor(on ? theme::kAccent : theme::kMuted);
        c.drawString(text, 4, y);
    };
    int y = area.y + 2;
    label(isNew_ ? "New reminder: name" : "Name", y, field_ == Field::Name);
    widgets::lineEditor(c, name_, {4, y + 8, area.w - 8, theme::kLineHeight + 2}, field_ == Field::Name);
    y += 26;
    label("Description (if you like)", y, field_ == Field::Description);
    widgets::lineEditor(c, description_, {4, y + 8, area.w - 8, theme::kLineHeight + 2}, field_ == Field::Description);
    y += 26;
    label("When", y, field_ == Field::When);
    int yy, mo, d, h, mi;
    toLocal(editing_.at, yy, mo, d, h, mi);
    time_t t = static_cast<time_t>(editing_.at);
    struct tm l;
    localtime_r(&t, &l);
    char part[5][8];
    std::snprintf(part[0], 8, "%d", d);
    std::snprintf(part[1], 8, "%s", kMonths[mo - 1]);
    std::snprintf(part[2], 8, "%d", yy);
    std::snprintf(part[3], 8, "%02d", h);
    std::snprintf(part[4], 8, "%02d", mi);
    c.setFont(&fonts::body);
    int x = 4, py = y + 9;
    c.setTextColor(theme::kMuted);
    c.drawString(kDays[l.tm_wday], x, py);
    x += static_cast<int>(c.textWidth("Wed ")) + 2;
    for (int p = 0; p < 5; p++) {
        int w = static_cast<int>(c.textWidth(part[p]));
        bool on = field_ == Field::When && static_cast<int>(part_) == p;
        if (on) c.fillRect(x - 1, py - 1, w + 2, theme::kLineHeight, theme::kSelection);
        c.setTextColor(on ? theme::kOnAccent : theme::kText);
        c.drawString(part[p], x, py);
        x += w + (p == 2 ? 12 : p == 3 ? 0 : 6);
        if (p == 3) {
            c.setTextColor(theme::kText);
            c.drawString(":", x + 1, py);
            x += 8;
        }
    }
    y += 26;
    label("Repeat", y, field_ == Field::Repeat);
    c.setFont(&fonts::body);
    int rx = 4;
    for (int r = 0; r < 3; r++) {
        const char* name = repeatName(static_cast<Repeat>(r));
        int w = static_cast<int>(c.textWidth(name));
        bool on = static_cast<int>(editing_.repeat) == r;
        if (on) c.fillRect(rx - 1, y + 8, w + 2, theme::kLineHeight, field_ == Field::Repeat ? theme::kSelection : theme::kFaint);
        c.setTextColor(on ? (field_ == Field::Repeat ? theme::kOnAccent : theme::kText) : theme::kMuted);
        c.drawString(name, rx, y + 9);
        rx += w + 12;
    }
}

}  // namespace roro
