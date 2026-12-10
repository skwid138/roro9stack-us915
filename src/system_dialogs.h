#pragma once
// The questions the device itself asks, over whatever App is open: the PIN while a phone pairs (Q322),
// a factory reset the phone asks for (M7, Q487), and whether to install a release the daily check found
// (issue #52).

#include <cstdint>
#include <optional>

#include "auto_update.h"
#include "key_mapper.h"
#include "question.h"
#include "ui/screen.h"

namespace roro {

struct Device;
class Uploads;

class SystemDialogs {
   public:
    SystemDialogs(Device& device, const Uploads& uploads) : d_(device), uploads_(uploads) {}
    void autoUpdateStep(uint32_t now);  // each pass of the main loop
    void pinStep();                     // each pass of the main loop, after autoUpdateStep()
    void resetStep(uint32_t now);       // each pass of the main loop, after pinStep()
    // An open question takes every key until it is answered: true when one took this one.
    bool onKey(const KeyEvent& e);
    // The question to draw over the App now, the PIN first, then the reset's; none when none is open.
    std::optional<Screen::Question> question(uint32_t now) const;
    const release::AutoUpdate& autoUpdate() const { return autoUpdate_; }  // for `update status`

   private:
    bool busyForRestart();

    Device& d_;
    const Uploads& uploads_;
    // Installing a release by itself (issue #52): see autoUpdateStep().
    release::AutoUpdate autoUpdate_;
    Question<> autoQuestion_;  // install the release offered?
    int shownSeconds_ = -1;    // the countdown the question shows
    Question<> pinQuestion_;   // the PIN, while a phone pairs (Q322)
    uint32_t pinHidden_ = 0;   // the PIN whose dialog was put away
    uint32_t pinShown_ = 0;    // the one the dialog shows
    Question<> resetQuestion_;    // erase the mesh, as the phone asks? (Q487)
    int resetShownSeconds_ = -1;  // its countdown
};

}  // namespace roro
