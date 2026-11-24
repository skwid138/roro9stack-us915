#include "notification_log.h"

#include "clock_model.h"

namespace roro {

void NotificationLog::add(const std::string& text, NotificationLevel level, NotificationSource source, uint32_t nowMs) {
    entries_.push_front({text, level, source, nowMs, nextId_++});
    if (entries_.size() > kCapacity) entries_.pop_back();
    if (unseen_ < static_cast<int>(kCapacity)) unseen_++;
    changed_ = true;
}

void NotificationLog::remove(size_t index) {
    if (index >= entries_.size()) return;
    entries_.erase(entries_.begin() + static_cast<long>(index));
    changed_ = true;
}

void NotificationLog::clear() {
    entries_.clear();
    unseen_ = 0;
    changed_ = true;
}

bool NotificationLog::takeChanged() {
    bool c = changed_;
    changed_ = false;
    return c;
}

std::string notificationWhen(uint32_t entryMs, uint32_t nowMs, int64_t utcNow) {
    int64_t ageS = static_cast<int64_t>(static_cast<uint32_t>(nowMs - entryMs) / 1000);
    if (utcNow < 0) return ClockModel::formatAge(ageS);
    int64_t at = utcNow - ageS;
    std::string time = ClockModel::formatLocalTime(at), day = ClockModel::formatLocalDate(at);
    if (day == ClockModel::formatLocalDate(utcNow)) return time;
    return day.substr(5) + " " + time;
}

const char* notificationApp(NotificationSource source) {
    switch (source) {
        case NotificationSource::Irc: return "irc";
        case NotificationSource::Mesh: return "mesh";
        case NotificationSource::Gnss: return "gnss";
        case NotificationSource::Lora: return "lora";
        case NotificationSource::Gemini: return "gemini";
        case NotificationSource::Storage: return "storage";
        case NotificationSource::Player: return "player";
        case NotificationSource::Settings: return "settings";
        case NotificationSource::System: return "system";
        case NotificationSource::Led: return "led";
        case NotificationSource::Reminders: return "reminders";
        case NotificationSource::None: break;
    }
    return nullptr;
}

}  // namespace roro
