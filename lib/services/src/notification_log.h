#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <string>

#include "event.h"

namespace roro {

// The Notifications of this session, newest first, for the Notifications App (CONTEXT.md): the last
// kCapacity, in memory, gone after a restart. Each keeps the uptime it came at; the clock time is worked
// out when shown, so one that came before the clock was set has its time once it is.
class NotificationLog {
   public:
    static constexpr size_t kCapacity = 50;

    struct Entry {
        std::string text;
        NotificationLevel level;
        NotificationSource source;
        uint32_t ms;  // uptime when it came
        uint32_t id;  // 1, 2, 3... in the order they came: a selection stays on its entry as others come
    };

    void add(const std::string& text, NotificationLevel level, NotificationSource source, uint32_t nowMs);
    const std::deque<Entry>& entries() const { return entries_; }  // newest first
    void remove(size_t index);
    void clear();

    // How many came since the list was last seen: the status bar's mark and the App's Badge.
    int unseen() const { return unseen_; }
    void markSeen() { unseen_ = 0; }

    // A change since the last call: the App draws again.
    bool takeChanged();

   private:
    std::deque<Entry> entries_;
    int unseen_ = 0;
    bool changed_ = false;
    uint32_t nextId_ = 1;
};

// When an entry came, as the list shows it: "14:32" today, "11-23 14:32" on another day, and before the
// clock is set (utcNow < 0) its age from the uptime, "12 min ago".
std::string notificationWhen(uint32_t entryMs, uint32_t nowMs, int64_t utcNow);

// The App a Notification's source opens (its id in the Launcher), or nullptr.
const char* notificationApp(NotificationSource source);

}  // namespace roro
