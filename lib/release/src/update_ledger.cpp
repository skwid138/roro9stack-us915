#include "update_ledger.h"

#include "probation.h"

namespace roro::release {

namespace {
constexpr const char* kPending = "ota_pending";    // installed, to be confirmed
constexpr const char* kFrom = "ota_from";          // the version it replaced
constexpr const char* kAuto = "ota_auto";          // the version installed by itself
constexpr const char* kFailed = "ota_failed";      // the version that rolled back here
constexpr const char* kAttempts = "ota_attempts";  // starts on Probation
constexpr const char* kDay = "rel_day";            // the daily check's last day
constexpr const char* kFound = "rel_found";        // what it found
}  // namespace

std::string UpdateLedger::text(const char* key) const {
    std::string s;
    store_.getString(key, s);
    return s;
}

bool UpdateLedger::countBoot(bool onProbation) {
    int32_t attempts = 0;
    store_.getInt(kAttempts, attempts);
    if (Probation::rollBackAtBoot(onProbation, attempts)) {
        store_.putInt(kAttempts, 0);
        return true;
    }
    store_.putInt(kAttempts, onProbation ? attempts + 1 : 0);
    return false;
}

void UpdateLedger::installed(const std::string& version, const std::string& from, bool automatic) {
    store_.putString(kPending, version);
    store_.putString(kFrom, from);
    store_.putString(kAuto, automatic ? version : "");
}

std::string UpdateLedger::takeRollback(const std::string& running) {
    std::string pending = text(kPending);
    if (pending.empty() || pending == running) return "";
    store_.putString(kAuto, "");
    store_.putString(kFailed, pending);  // not announced again until there's a newer one (Q168)
    store_.putString(kPending, "");
    return pending;
}

std::string UpdateLedger::confirmed(const std::string& running) {
    std::string from = text(kFrom);
    bool automatic = text(kAuto) == running;
    store_.putString(kPending, "");
    store_.putString(kAuto, "");
    store_.putInt(kAttempts, 0);
    return running + " installed" + (automatic ? " by itself" : "") + (from.empty() ? "" : ", from " + from);
}

void UpdateLedger::rollingBack() { store_.putInt(kAttempts, 0); }  // ota_pending still names this version

std::string UpdateLedger::failed() const { return text(kFailed); }

int32_t UpdateLedger::lastCheckDay() const {
    int32_t day = 0;
    store_.getInt(kDay, day);
    return day;
}

void UpdateLedger::checkedOn(int32_t day) { store_.putInt(kDay, day); }

std::string UpdateLedger::found() const { return text(kFound); }

void UpdateLedger::setFound(const std::string& tag) { store_.putString(kFound, tag); }

}  // namespace roro::release
