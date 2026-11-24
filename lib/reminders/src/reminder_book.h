#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace roro::reminders {

// Reminders (CONTEXT.md): a name, a description, a date and time, and a repeat. Kept in one readable file on
// the card, a reminder a line, its time in local time as the user set it:
//   # Reminders
//   - 2026-11-25 14:30 once | Dentist | Bring the insurance card
//   x 2026-11-20 08:00 once | Call the bank |
//   - 2026-11-26 08:00 daily | Pills |
// "x": done (a one-off that fired). The times are local: a change of time zone keeps them at their hour.
// Lines it can't read (made by hand on a computer, say) are kept as they are, at the end of the file under
// a "# Not read:" line, to be read when they can be.
enum class Repeat : uint8_t { Once, Daily, Weekly };

struct Reminder {
    uint32_t id = 0;
    std::string name, description;
    int64_t at = 0;  // UTC seconds, from the local time in the file (the time zone applied)
    Repeat repeat = Repeat::Once;
    bool done = false;
};

struct Fired {
    std::string name;
    int64_t at = 0;      // when it was due
    bool missed = false;  // more than a minute late: the clock wasn't set, or the device was off
};

class ReminderBook {
   public:
    static constexpr size_t kMost = 100;

    std::string toText() const;
    // From the file: the number of lines it can't read, kept as they are (unread()) for toText to write back.
    // A reminder that was in the book before keeps its id. After loading(), the changes made since are then
    // made again on top of what is read, and the book is to be saved.
    size_t fromText(const std::string& text);
    const std::vector<std::string>& unread() const { return unread_; }

    // A read of the file has started (at start, a card back, another time zone) or the card is out: the
    // changes made from now on are kept, and fromText makes them again on top of what it reads, so a load
    // never replaces them. due() waits for the load: what it changes isn't kept.
    void loading();
    bool isLoading() const { return loading_; }
    bool changedWhileLoading() const { return !changes_.empty(); }

    // The id given, or 0 when the book is full.
    uint32_t add(Reminder r);
    bool update(const Reminder& r);  // by its id
    bool remove(uint32_t id);
    size_t clearDone();
    const Reminder* find(uint32_t id) const;

    // What has come due by `now` (UTC seconds): a one-off is then done, a repeating one moves on to its next
    // time after now.
    std::vector<Fired> due(int64_t now);

    // Upcoming first, soonest first; then the done ones, latest first.
    std::vector<const Reminder*> sorted() const;
    const std::vector<Reminder>& all() const { return items_; }
    size_t pending() const;

   private:
    struct Change {
        enum class Kind : uint8_t { Add, Update, Remove, ClearDone } kind;
        Reminder reminder;  // as added or changed; for Remove, only its id
    };
    void replay();

    std::vector<Reminder> items_;
    std::vector<std::string> unread_;
    uint32_t nextId_ = 1;
    bool loading_ = false;
    std::vector<Reminder> before_;  // the book when the load started: what the file should hold
    std::vector<Change> changes_;
};

const char* repeatName(Repeat r);  // "once", "daily", "weekly"

// Local time, through the time zone applied (ClockModel::applyTimezone): to and from UTC seconds.
int64_t fromLocal(int year, int month, int day, int hour, int minute);
void toLocal(int64_t utc, int& year, int& month, int& day, int& hour, int& minute);
// The next time after `at` at the same local hour: a day or a week on.
int64_t nextAfter(int64_t at, Repeat repeat);

// When, as the list shows it: "in 25 min" and "in 3 h" within the day ahead, "Tue 14:30" within the week,
// "25 Nov 14:30" further, "25 Nov 2027 14:30" in another year; and for the past, the same without "in".
std::string whenText(int64_t at, int64_t now);

}  // namespace roro::reminders
