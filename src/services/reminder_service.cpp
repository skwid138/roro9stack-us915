#include "services/reminder_service.h"

#include "platform/card.h"
#include "platform/card_text.h"
#include "platform/console.h"
#include "services/clock_service.h"
#include "services/storage_service.h"

namespace roro {

using namespace reminders;

ReminderService::ReminderService(StorageService& storage, ClockService& clock, EventBus& bus)
    : storage_(storage), clock_(clock), bus_(bus) {
    // The times in the file are local: another time zone reads them again, at their hour there.
    bus_.subscribe(EventType::SettingChanged, [this](const Event& e) {
        if (e.a == static_cast<int32_t>(Setting::Timezone) && loaded_) load();
    });
}

void ReminderService::start() { load(); }

bool ReminderService::clockSet() const { return clock_.model().isSet(); }
int64_t ReminderService::now() const { return clock_.utcNow(); }

void ReminderService::load() {
    book_.loading();  // a change meanwhile is made again on what it reads
    auto load = std::make_shared<Load>();
    load_ = load;
    storage_.runJob([load]() {
        std::string text;
        bool read = card::readText(kPath, text, 64 * 1024);
        std::lock_guard<std::mutex> g(load->lock);
        load->read = read;
        load->text = std::move(text);
        load->done = true;
    });
}

void ReminderService::save() {
    revision_++;
    // Not over the file a load is reading: saved once it has landed, with the change made again on top.
    if (book_.isLoading()) return;
    std::string text = book_.toText();
    storage_.runJob([text]() {
        if (!card::exists("/reminders")) card::mkdir("/reminders");
        if (!card::writeText(kPath, text)) console.println("reminders: not saved, the card refused");
    });
}

void ReminderService::tick(uint32_t nowMs) {
    (void)nowMs;
    bool card = storage_.state().present;
    if (load_) {
        std::shared_ptr<Load> pending = load_;  // its lock lives on until let go, after load_ is reset
        std::lock_guard<std::mutex> g(pending->lock);
        if (pending->done && !card) load_.reset();  // read before the card went: a card back reads it again
        else if (pending->done) {
            bool changed = book_.changedWhileLoading();
            size_t skipped = pending->read ? book_.fromText(pending->text) : (book_.fromText(""), 0);
            if (skipped) console.printf("reminders: %u lines of %s could not be read, kept at its end\n", (unsigned)skipped, kPath);
            loaded_ = true;
            revision_++;
            load_.reset();
            if (changed) save();
        }
    }
    // The card out: a change meanwhile (from the console) is kept, and made again on what is on the card back.
    if (!card) book_.loading();
    // A card back, or the first one seen at start (the storage task drops a job when there's none): what's on it.
    if (card && !cardWas_) load();
    cardWas_ = card;
    if (!loaded_ || load_ || !card || !clockSet()) return;  // a load on its way would undo what firing changes
    auto fired = book_.due(now());
    if (fired.empty()) return;
    for (const Fired& f : fired) {
        std::string text = (f.missed ? "Missed: " : "Reminder: ") + f.name;
        if (f.missed) {
            int y, mo, d, h, mi;
            toLocal(f.at, y, mo, d, h, mi);
            char at[16];
            std::snprintf(at, sizeof at, " (%02d:%02d)", h, mi);
            text += at;
        }
        bus_.publish(Event::notification(text.c_str(), NotificationLevel::Message, NotificationSource::Reminders));
        console.printf("reminders: %s\n", text.c_str());
    }
    unseen_ = true;
    save();
}

uint32_t ReminderService::add(const Reminder& r) {
    uint32_t id = book_.add(r);
    if (id) save();
    return id;
}

bool ReminderService::update(const Reminder& r) {
    bool ok = book_.update(r);
    if (ok) save();
    return ok;
}

bool ReminderService::remove(uint32_t id) {
    bool ok = book_.remove(id);
    if (ok) save();
    return ok;
}

size_t ReminderService::clearDone() {
    size_t n = book_.clearDone();
    if (n) save();
    return n;
}

}  // namespace roro
