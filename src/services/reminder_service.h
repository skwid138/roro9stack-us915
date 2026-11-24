#pragma once

#include <cstdint>
#include <memory>
#include <mutex>
#include <string>

#include "event_bus.h"
#include "reminder_book.h"
#include "service.h"

namespace roro {

class ClockService;
class StorageService;

// Reminders (CONTEXT.md): the book read from the card at start (and when a card comes back), each reminder
// fired as a Notification when its time comes, the book saved after. Nothing fires before the clock is set;
// what came due meanwhile fires then, marked missed. A change made while the book is read (or the card is
// out) is made again on what is read, then saved: a load never replaces it.
class ReminderService : public Service {
   public:
    static constexpr const char* kPath = "/reminders/reminders.md";

    ReminderService(StorageService& storage, ClockService& clock, EventBus& bus);
    const char* name() const override { return "reminders"; }
    void start() override;
    void tick(uint32_t nowMs) override;

    bool loaded() const { return loaded_; }
    bool clockSet() const;
    int64_t now() const;  // UTC seconds, or -1
    const reminders::ReminderBook& book() const { return book_; }
    // Changes from the App or the console: the book saved after each.
    uint32_t add(const reminders::Reminder& r);
    bool update(const reminders::Reminder& r);
    bool remove(uint32_t id);
    size_t clearDone();

    // A reminder fired and the App hasn't been opened since: its Badge.
    bool unseen() const { return unseen_; }
    void seen() { unseen_ = false; }
    uint32_t revision() const { return revision_; }  // changes with the book: the App draws again

   private:
    struct Load {
        std::mutex lock;
        bool done = false, read = false;
        std::string text;
    };
    void load();
    void save();

    StorageService& storage_;
    ClockService& clock_;
    EventBus& bus_;
    reminders::ReminderBook book_;
    std::shared_ptr<Load> load_;
    bool loaded_ = false, cardWas_ = false, unseen_ = false;
    uint32_t revision_ = 0;
};

}  // namespace roro
