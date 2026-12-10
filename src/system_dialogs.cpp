#include "system_dialogs.h"

#include <cstdio>
#include <string>

#include "device.h"
#include "platform/clock.h"
#include "services/companion_service.h"
#include "services/file_ops.h"
#include "services/gnss_service.h"
#include "services/lora_capture_service.h"
#include "services/noise_test.h"
#include "services/power_service.h"
#include "services/scp_service.h"
#include "services/ssh_service.h"
#include "services/update_service.h"
#include "services/web_share.h"
#include "uploads.h"

namespace roro {

// Installing a release by itself (issue #52, Settings > System > Install updates): once the daily
// check has found one, wait until nothing would be cut by a restart and no key was pressed for a
// while, then ask on the screen, over whatever is open. Left unanswered for 30 s, it is installed.

// Would a restart now cut something short?
bool SystemDialogs::busyForRestart() {
    return d_.gnssService->tracking() || d_.loraCapture->capturing() || uploads_.active() || d_.fileOps->busy() ||
           (d_.scpService && d_.scpService->busy()) || (d_.sshService && d_.sshService->active()) || (d_.webShare && d_.webShare->running()) ||
           (d_.noiseTest && d_.noiseTest->running()) || d_.update->phase() != UpdateService::Phase::Idle || d_.update->onProbation() ||
           d_.update->giteaBusy();
}

void SystemDialogs::autoUpdateStep(uint32_t now) {
    if (!d_.settings.getBool(Setting::InstallUpdates) && (autoUpdate_.waiting() || autoUpdate_.asking())) autoUpdate_.withdraw();
    std::string tag;
    if (d_.update->takeOffer(tag)) autoUpdate_.offer(tag);
    if (auto answer = autoQuestion_.answer()) autoUpdate_.answer(answer->confirmed());
    switch (autoUpdate_.step(now, busyForRestart(), now - d_.lastKeyMs)) {
        case release::AutoUpdate::Action::None: break;
        case release::AutoUpdate::Action::Ask:
            autoQuestion_.ask(Asked::It, {"Cancel", "Accept"});
            d_.power->onNotification(now, now + release::AutoUpdate::kAskMs);  // a screen that is off lights up for it
            d_.autoRedraw = true;
            break;
        case release::AutoUpdate::Action::Dismiss:
            autoQuestion_.close();
            d_.autoRedraw = true;
            break;
        case release::AutoUpdate::Action::Install: {
            autoQuestion_.close();
            d_.autoRedraw = true;
            std::string why = d_.update->requestInstall(autoUpdate_.tag(), true);
            if (!why.empty())
                d_.bus.publish(Event::notification(("Update not installed: " + why).c_str(), NotificationLevel::Warning, NotificationSource::Settings));
            break;
        }
    }
    int seconds = autoUpdate_.asking() ? autoUpdate_.secondsLeft(now) : -1;
    if (seconds != shownSeconds_) {
        shownSeconds_ = seconds;
        d_.autoRedraw = true;
    }
}

// The PIN, while a phone pairs (Q322): over everything, until the pairing ends or it is put away.
void SystemDialogs::pinStep() {
    uint32_t pin = d_.companionService ? d_.companionService->pin() : 0;
    if (pinQuestion_.answer()) {  // put away
        pinHidden_ = pin;
        d_.autoRedraw = true;
    }
    if (pin && pin != pinHidden_ && !pinQuestion_.open()) {
        pinQuestion_.ask(Asked::It, {"OK"});
        pinShown_ = pin;
        d_.power->onNotification(nowMs(), nowMs() + 60000);  // a screen that is off lights up for it
        d_.autoRedraw = true;
    }
    if (!pin && pinQuestion_.open()) {
        pinQuestion_.close();
        d_.autoRedraw = true;
    }
}

// A factory reset the phone asked for (M7, Q487): over everything, Cancel first, for as long as the Companion
// Service waits (30 s); only Erase erases. The answer goes back to it, and its timeout closes the question.
void SystemDialogs::resetStep(uint32_t now) {
    CompanionService* c = d_.companionService;
    if (auto answer = resetQuestion_.answer()) {
        if (c) c->answerReset(answer->confirmed());
        d_.autoRedraw = true;
    }
    bool asked = c && c->resetAsked();
    if (asked && !resetQuestion_.open()) {
        resetQuestion_.ask(Asked::It, {"Cancel", "Erase"});
        d_.power->onNotification(now, now + CompanionService::kResetAskMs);  // a screen that is off lights up for it
        d_.autoRedraw = true;
    }
    if (!asked && resetQuestion_.open()) {
        resetQuestion_.close();
        d_.autoRedraw = true;
    }
    int seconds = asked ? static_cast<int>(c->resetSecondsLeft(now)) : -1;
    if (seconds != resetShownSeconds_) {
        resetShownSeconds_ = seconds;
        d_.autoRedraw = true;
    }
}

bool SystemDialogs::onKey(const KeyEvent& e) {
    if (pinQuestion_.onKey(e)) return true;
    if (resetQuestion_.onKey(e)) return true;
    return autoQuestion_.onKey(e);  // the question takes every key until it is answered
}

std::optional<Screen::Question> SystemDialogs::question(uint32_t now) const {
    if (pinQuestion_.open()) {
        char pin[24];  // six digits, leading zeros kept: 012 345 (room for two whole %u, as GCC counts)
        snprintf(pin, sizeof pin, "%03u %03u", (unsigned)(pinShown_ / 1000 % 1000), (unsigned)(pinShown_ % 1000));
        return Screen::Question{"Pair with the phone", "Type this PIN on the phone:", &pinQuestion_.dialog(), pin};
    }
    if (resetQuestion_.open() && d_.companionService)  // three lines of 32 characters: what goes, and what stays
        return Screen::Question{"Factory reset? Cancel in " + std::to_string(d_.companionService->resetSecondsLeft(now)) + " s",
                                "Asked by the phone: erase the mesh key, channels, passwords, nodes and messages. Wi-Fi stays.",
                                &resetQuestion_.dialog()};
    if (autoQuestion_.open())
        return Screen::Question{"Update to " + autoUpdate_.tag() + "?",
                                "It installs in " + std::to_string(autoUpdate_.secondsLeft(now)) + " s unless you cancel, and the device restarts.", &autoQuestion_.dialog()};
    return std::nullopt;
}

}  // namespace roro
