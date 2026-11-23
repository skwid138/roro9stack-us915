#pragma once

#include <memory>
#include <vector>

#include "cleanup_plan.h"
#include "question.h"
#include "key_help.h"
#include "event_bus.h"
#include "key_event.h"
#include "list_model.h"
#include "services/clock_service.h"
#include "services/storage_service.h"
#include "ui/canvas.h"
#include "ui/theme.h"

namespace roro {

class FileOps;

// Storage → Maintenance: card usage, Storage Clean-up (category → age → confirm) and erasing the card.
// Clean-up leaves alone the files being written right now, by the Storage App's own rule (Q130).
class MaintenancePage {
   public:
    MaintenancePage(FileOps& ops, StorageService& storage, ClockService& clock, EventBus& bus)
        : ops_(ops), storage_(storage), clock_(clock), bus_(bus) {}

    void enter();
    bool onKey(const KeyEvent& e);  // false: leave the page
    void draw(Canvas& c);
    void help(std::vector<KeyHelp>& out) const;

   private:
    enum class View { Main, Categories, Ages };
    enum class Ask { Erase, CleanUp };  // erase the card, or delete pending_
    enum Row { kCard, kLogs, kCaptures, kCleanUp, kErase, kRows };

    // `inUse`: leave out the files being written (asked per file, so only when confirming).
    CleanupPlan planFor(int age, bool inUse = false) const;
    CleanupPlan::Live live() const;  // the Storage App's own rule: FileOps::whyReadOnly
    uint64_t categoryBytes(int category) const;
    void warn(const char* text);

    FileOps& ops_;
    StorageService& storage_;
    ClockService& clock_;
    EventBus& bus_;
    View view_ = View::Main;
    ListModel main_{theme::kContent.h / theme::kLineHeight};
    ListModel categories_{theme::kContent.h / theme::kLineHeight};
    ListModel ages_{theme::kContent.h / theme::kLineHeight};
    std::vector<std::vector<StoredFile>> listing_;
    bool haveListing_ = false;
    Question<Ask> ask_;
    CleanupPlan pending_;
};

}  // namespace roro
