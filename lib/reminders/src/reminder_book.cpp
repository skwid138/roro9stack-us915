#include "reminder_book.h"

#include <algorithm>
#include <cstdio>
#include <ctime>

namespace roro::reminders {

namespace {

std::string trimmed(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r"), b = s.find_last_not_of(" \t\r");
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}

// The separator can't be in a field: it becomes a slash, and a line end a space.
std::string clean(const std::string& s) {
    std::string out = s;
    for (char& c : out)
        if (c == '|') c = '/';
        else if (c == '\n' || c == '\r') c = ' ';
    return trimmed(out);
}

const char* kMonths[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
const char* kDays[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};

}  // namespace

const char* repeatName(Repeat r) { return r == Repeat::Daily ? "daily" : r == Repeat::Weekly ? "weekly" : "once"; }

int64_t fromLocal(int year, int month, int day, int hour, int minute) {
    struct tm t = {};
    t.tm_year = year - 1900;
    t.tm_mon = month - 1;
    t.tm_mday = day;
    t.tm_hour = hour;
    t.tm_min = minute;
    t.tm_isdst = -1;  // the time zone says
    return static_cast<int64_t>(mktime(&t));
}

void toLocal(int64_t utc, int& year, int& month, int& day, int& hour, int& minute) {
    time_t t = static_cast<time_t>(utc);
    struct tm l;
    localtime_r(&t, &l);
    year = l.tm_year + 1900;
    month = l.tm_mon + 1;
    day = l.tm_mday;
    hour = l.tm_hour;
    minute = l.tm_min;
}

int64_t nextAfter(int64_t at, Repeat repeat) {
    if (repeat == Repeat::Once) return at;
    int y, mo, d, h, mi;
    toLocal(at, y, mo, d, h, mi);
    return fromLocal(y, mo, d + (repeat == Repeat::Daily ? 1 : 7), h, mi);  // mktime carries the days over
}

std::string ReminderBook::toText() const {
    std::string out = "# Reminders\n";
    for (const Reminder& r : items_) {
        int y, mo, d, h, mi;
        toLocal(r.at, y, mo, d, h, mi);
        char when[40];
        std::snprintf(when, sizeof when, "%c %04d-%02d-%02d %02d:%02d %s", r.done ? 'x' : '-', y, mo, d, h, mi, repeatName(r.repeat));
        out += std::string(when) + " | " + clean(r.name) + " | " + clean(r.description) + "\n";
    }
    // Under a comment line, which reading the file again takes as no more than that.
    if (!unread_.empty()) out += "# Not read:\n";
    for (const std::string& line : unread_) out += line + "\n";
    return out;
}

size_t ReminderBook::fromText(const std::string& text) {
    std::vector<Reminder> read;
    unread_.clear();
    size_t at = 0;
    while (at < text.size()) {
        size_t end = text.find('\n', at);
        if (end == std::string::npos) end = text.size();
        std::string raw = text.substr(at, end - at);
        at = end + 1;
        if (!raw.empty() && raw.back() == '\r') raw.pop_back();
        std::string line = trimmed(raw);
        if (line.empty() || line[0] == '#') continue;
        Reminder r;
        char state = 0, repeat[12] = {};
        int y, mo, d, h, mi, used = 0;
        if (std::sscanf(line.c_str(), "%c %d-%d-%d %d:%d %11s %n", &state, &y, &mo, &d, &h, &mi, repeat, &used) < 7 || used == 0 ||
            (state != '-' && state != 'x') || mo < 1 || mo > 12 || d < 1 || d > 31 || h < 0 || h > 23 || mi < 0 || mi > 59) {
            unread_.push_back(raw);
            continue;
        }
        std::string rep = repeat, rest = line.substr(static_cast<size_t>(used));
        r.repeat = rep == "daily" ? Repeat::Daily : rep == "weekly" ? Repeat::Weekly : Repeat::Once;
        r.done = state == 'x';
        r.at = fromLocal(y, mo, d, h, mi);
        if (!rest.empty() && rest[0] == '|') rest.erase(0, 1);
        size_t bar = rest.find('|');
        r.name = trimmed(rest.substr(0, bar));
        r.description = bar == std::string::npos ? "" : trimmed(rest.substr(bar + 1));
        if (r.name.empty() || read.size() >= kMost) {  // over a hundred: kept too, read once there's room
            unread_.push_back(raw);
            continue;
        }
        read.push_back(r);
    }

    // The ids the book had, so a change made by id (in the form, or kept while loading) still finds its
    // reminder. The same time first; then any, as another time zone reads the same line at another time.
    const std::vector<Reminder>& was = loading_ ? before_ : items_;
    std::vector<bool> taken(was.size(), false);
    for (int pass = 0; pass < 2; pass++)
        for (Reminder& r : read)
            for (size_t i = 0; i < was.size() && !r.id; i++)
                if (!taken[i] && r.name == was[i].name && r.description == was[i].description && r.repeat == was[i].repeat &&
                    r.done == was[i].done && (pass == 1 || r.at == was[i].at)) {
                    r.id = was[i].id;
                    taken[i] = true;
                }
    for (Reminder& r : read)
        if (!r.id) r.id = nextId_++;
    items_ = std::move(read);
    if (loading_) replay();
    return unread_.size();
}

void ReminderBook::loading() {
    if (loading_) return;  // a second load reads the same file: the book as the first one began says what's in it
    loading_ = true;
    before_ = items_;
}

void ReminderBook::replay() {
    loading_ = false;
    std::vector<Change> changes;
    changes.swap(changes_);
    std::vector<Reminder>().swap(before_);
    for (const Change& c : changes) switch (c.kind) {
            // With its id, which the App may hold; over a hundred too, as it was taken when it was made.
            case Change::Kind::Add: items_.push_back(c.reminder); break;
            case Change::Kind::Update:  // not in the file (another card): kept as it was made
                if (!update(c.reminder)) items_.push_back(c.reminder);
                break;
            case Change::Kind::Remove: remove(c.reminder.id); break;
            case Change::Kind::ClearDone: clearDone(); break;
        }
}

uint32_t ReminderBook::add(Reminder r) {
    if (items_.size() >= kMost) return 0;
    r.id = nextId_++;
    r.name = clean(r.name);
    r.description = clean(r.description);
    items_.push_back(r);
    if (loading_) changes_.push_back({Change::Kind::Add, r});
    return r.id;
}

bool ReminderBook::update(const Reminder& r) {
    for (Reminder& mine : items_)
        if (mine.id == r.id) {
            mine = r;
            mine.name = clean(r.name);
            mine.description = clean(r.description);
            if (loading_) changes_.push_back({Change::Kind::Update, mine});
            return true;
        }
    return false;
}

bool ReminderBook::remove(uint32_t id) {
    auto it = std::find_if(items_.begin(), items_.end(), [id](const Reminder& r) { return r.id == id; });
    if (it == items_.end()) return false;
    items_.erase(it);
    if (loading_) {
        Reminder gone;
        gone.id = id;
        changes_.push_back({Change::Kind::Remove, gone});
    }
    return true;
}

size_t ReminderBook::clearDone() {
    size_t before = items_.size();
    items_.erase(std::remove_if(items_.begin(), items_.end(), [](const Reminder& r) { return r.done; }), items_.end());
    if (loading_ && items_.size() != before) changes_.push_back({Change::Kind::ClearDone, Reminder()});
    return before - items_.size();
}

const Reminder* ReminderBook::find(uint32_t id) const {
    for (const Reminder& r : items_)
        if (r.id == id) return &r;
    return nullptr;
}

std::vector<Fired> ReminderBook::due(int64_t now) {
    std::vector<Fired> out;
    for (Reminder& r : items_) {
        if (r.done || r.at > now) continue;
        out.push_back({r.name, r.at, now - r.at > 60});
        if (r.repeat == Repeat::Once) r.done = true;
        else
            for (int guard = 0; r.at <= now && guard < 4000; guard++) r.at = nextAfter(r.at, r.repeat);  // once, however many were missed
    }
    return out;
}

std::vector<const Reminder*> ReminderBook::sorted() const {
    std::vector<const Reminder*> out;
    for (const Reminder& r : items_) out.push_back(&r);
    std::stable_sort(out.begin(), out.end(), [](const Reminder* a, const Reminder* b) {
        if (a->done != b->done) return !a->done;
        return a->done ? a->at > b->at : a->at < b->at;
    });
    return out;
}

size_t ReminderBook::pending() const {
    return static_cast<size_t>(std::count_if(items_.begin(), items_.end(), [](const Reminder& r) { return !r.done; }));
}

std::string whenText(int64_t at, int64_t now) {
    int64_t ahead = at - now;
    char buf[40];
    if (ahead >= 0 && ahead < 3600) {
        std::snprintf(buf, sizeof buf, "in %d min", static_cast<int>((ahead + 59) / 60));
        return buf;
    }
    if (ahead >= 0 && ahead < 86400) {
        std::snprintf(buf, sizeof buf, "in %d h", static_cast<int>((ahead + 1800) / 3600));
        return buf;
    }
    time_t t = static_cast<time_t>(at), n = static_cast<time_t>(now);
    struct tm l, ln;
    localtime_r(&t, &l);
    localtime_r(&n, &ln);
    int64_t gap = ahead < 0 ? -ahead : ahead;
    if (gap < 6 * 86400) std::snprintf(buf, sizeof buf, "%s %02d:%02d", kDays[l.tm_wday], l.tm_hour, l.tm_min);
    else if (l.tm_year == ln.tm_year) std::snprintf(buf, sizeof buf, "%d %s %02d:%02d", l.tm_mday, kMonths[l.tm_mon], l.tm_hour, l.tm_min);
    else std::snprintf(buf, sizeof buf, "%d %s %d %02d:%02d", l.tm_mday, kMonths[l.tm_mon], l.tm_year + 1900, l.tm_hour, l.tm_min);
    return buf;
}

}  // namespace roro::reminders
