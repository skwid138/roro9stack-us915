#pragma once

#include <cstdint>
#include <functional>
#include <vector>

#include "app.h"
#include "notification_log.h"
#include "question.h"

namespace roro {

class ClockService;

// The Notifications (CONTEXT.md): the Notifications of this session, newest first, each with when it
// came. Fn+n opens it over any screen and goes back there; Enter opens the App one came from.
class NotificationsApp : public App {
   public:
    NotificationsApp(NotificationLog& log, const ClockService& clock) : log_(log), clock_(clock) {}
    void onEnter() override;
    bool onKey(const KeyEvent& e) override;
    void update(uint32_t nowMs) override;
    void draw(Canvas& c) override;
    void help(std::vector<KeyHelp>& out) const override;
    bool badge() const override { return log_.unseen() > 0; }

    // Opens the App of that id (from main: the AppManager's open).
    std::function<void(const char* id)> openApp;

   private:
    int selectedIndex() const;  // in the log's entries, -1: none
    void select(int index);

    NotificationLog& log_;
    const ClockService& clock_;
    uint32_t selectedId_ = 0;  // the entry chosen, by its id: it stays chosen as others come
    uint32_t topId_ = 0;       // the first one shown
    Question<> ask_;
    uint32_t lastDrawMs_ = 0;
};

}  // namespace roro
