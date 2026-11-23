#pragma once

#include <memory>
#include <string>
#include <vector>

#include "key_event.h"
#include "key_help.h"
#include "list_model.h"
#include "question.h"
#include "services/companion_service.h"
#include "settings.h"
#include "ui/canvas.h"

namespace roro {

// Settings → Network → Bluetooth (M6, Q322, Q328): the switch, the phone it is bonded with, and forgetting
// it. On takes a restart (ADR 0012); off is at once.
class BluetoothPage {
   public:
    BluetoothPage(Settings& settings, CompanionService& companion) : settings_(settings), companion_(companion) {}

    void enter();
    bool onKey(const KeyEvent& e);  // false: leave the page
    void draw(Canvas& c);
    void help(std::vector<KeyHelp>& out) const;

   private:
    enum Row { kSwitch, kPhone, kForget, kRows };
    enum class Ask { SwitchOn, Forget };

    Settings& settings_;
    CompanionService& companion_;
    ListModel list_{kRows};
    Question<Ask> confirm_;
    std::string said_;  // what the last action did
};

}  // namespace roro
