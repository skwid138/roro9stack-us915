#include "apps/bluetooth_page.h"

#include <Arduino.h>

#include "app_keys.h"
#include "ui/fonts.h"
#include "ui/theme.h"
#include "ui/widgets.h"
#include "platform/clock.h"
#include "platform/sys.h"

namespace roro {

void BluetoothPage::enter() {
    list_.setCount(kRows);
    confirm_.reset();
    said_.clear();
}

bool BluetoothPage::onKey(const KeyEvent& e) {
    if (confirm_) {
        confirm_->onKey(e);
        if (confirm_->result() == 1) {
            if (ask_ == Ask::SwitchOn) {
                settings_.setBool(Setting::Bluetooth, true);
                delayMs(200);  // the setting is in flash already; the screen keeps the dialog meanwhile
                sys::restart();
            } else {
                said_ = companion_.forgetPhone() ? "Forgotten: the phone must pair again" : "It couldn't be forgotten";
            }
        }
        if (confirm_->result() != DialogModel::kPending) confirm_.reset();
        return true;
    }
    switch (e.key) {
        case Key::Up: list_.up(); break;
        case Key::Down: list_.down(); break;
        case Key::Back: return false;
        case Key::Left:
        case Key::Right:
        case Key::Select:
            if (e.key != Key::Select && list_.selected() != kSwitch) break;
            if (list_.selected() == kSwitch) {
                if (settings_.getBool(Setting::Bluetooth)) {
                    settings_.setBool(Setting::Bluetooth, false);
                    said_ = "Off: its memory is back";
                } else {
                    ask_ = Ask::SwitchOn;
                    confirm_.reset(new DialogModel({"Cancel", "Restart"}));
                }
            } else if (list_.selected() == kForget) {
                ask_ = Ask::Forget;
                confirm_.reset(new DialogModel({"Cancel", "Forget"}));
            }
            break;
        default: break;
    }
    return true;
}

void BluetoothPage::help(std::vector<KeyHelp>& out) const {
    if (confirm_) return keys::add(out, keys::kDialog);
    keys::add(out, keys::kBluetooth);
}

void BluetoothPage::draw(Canvas& c) {
    const auto& area = theme::kContent;
    bool on = settings_.getBool(Setting::Bluetooth);
    bool running = companion_.on();
    std::string bonded = companion_.bondedPhone();
    widgets::list(
        c, list_, {area.x, area.y, area.w, kRows * theme::kLineHeight},
        [](int i) -> std::string {
            switch (i) {
                case kSwitch: return "Bluetooth";
                case kPhone: return "Phone";
                default: return "Forget the phone";
            }
        },
        [&](int i) -> std::string {
            switch (i) {
                case kSwitch: return !on ? "Off" : running ? "On" : "Restart to start";
                case kPhone:
                    if (!running) return "-";
                    if (companion_.connected()) return "Connected";
                    return bonded.empty() ? "None paired" : bonded;
                default: return ">";
            }
        });

    int y = area.y + kRows * theme::kLineHeight + 4;
    c.drawFastHLine(4, y - 2, area.w - 8, theme::kMuted);
    c.setFont(&fonts::body);
    c.setTextDatum(top_left);
    auto line = [&](const std::string& text, uint16_t colour) {
        c.setTextColor(colour);
        c.drawString(text.c_str(), 4, y + 2);
        y += theme::kLineHeight;
    };
    if (running) {
        line("The MeshCore app finds it as", theme::kMuted);
        line(companion_.advertisedName(), theme::kText);
    } else if (on) {
        line(companion_.startError().empty() ? "It starts with the device." : companion_.startError(), theme::kWarning);
    } else {
        line("For the MeshCore app on a phone.", theme::kMuted);
    }
    c.setFont(&fonts::small);
    c.setTextColor(theme::kMuted);
    c.drawString(!said_.empty() ? said_.c_str() : on ? "IRC, Gemini and update checks wait meanwhile." : "On, it takes the memory TLS needs.", 4,
                 area.y + area.h - 9);

    if (confirm_) {
        if (ask_ == Ask::SwitchOn)
            widgets::dialog(c, "Restart with Bluetooth?",
                            "It starts with the device. Meanwhile there's no memory for TLS: IRC, Gemini and update checks wait.", *confirm_);
        else
            widgets::dialog(c, "Forget the phone?", "It has to pair again, with a new PIN. Forget the device on the phone too.",
                            *confirm_);
    }
}

}  // namespace roro
