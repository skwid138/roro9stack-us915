#include "led_app.h"

#include <string>

#include "app_keys.h"
#include "ui/widgets.h"

namespace roro {

namespace {
struct Preset {
    const char* name;
    uint8_t r, g, b;
};
constexpr Preset kPresets[] = {{"White", 255, 255, 255}, {"Red", 255, 0, 0},   {"Orange", 255, 96, 0},
                               {"Yellow", 255, 200, 0},  {"Green", 0, 255, 0}, {"Cyan", 0, 255, 255},
                               {"Blue", 0, 0, 255},      {"Purple", 160, 0, 255}, {"Pink", 255, 40, 120}};
constexpr int kPresetCount = sizeof(kPresets) / sizeof(kPresets[0]);
const char* const kKeys[] = {"led_r", "led_g", "led_b"};
}  // namespace

void LedApp::onEnter() {
    for (int i = 0; i < 3; i++) {
        int32_t v;
        if (store_.getInt(kKeys[i], v) && v >= 0 && v <= 255) rgb_[i] = v;
    }
    int32_t p;
    if (store_.getInt("led_pct", p) && p >= 10 && p <= 100) percent_ = p;
    on_ = true;
    rows_.setCount(RowCount);
    show();
}

void LedApp::onExit() {
    led_.release();
    save();
}

void LedApp::save() {
    for (int i = 0; i < 3; i++) store_.putInt(kKeys[i], rgb_[i]);
    store_.putInt("led_pct", percent_);
}

void LedApp::show() {
    if (on_) led_.hold(rgb_[0], rgb_[1], rgb_[2], percent_);
    else led_.release();
    requestRedraw();
}

int LedApp::preset() const {
    for (int i = 0; i < kPresetCount; i++)
        if (kPresets[i].r == rgb_[0] && kPresets[i].g == rgb_[1] && kPresets[i].b == rgb_[2]) return i;
    return -1;
}

void LedApp::adjust(int direction) {
    switch (rows_.selected()) {
        case Light: on_ = !on_; break;
        case Colour: {
            int i = preset();
            i = i < 0 ? (direction > 0 ? 0 : kPresetCount - 1) : (i + direction + kPresetCount) % kPresetCount;
            rgb_[0] = kPresets[i].r;
            rgb_[1] = kPresets[i].g;
            rgb_[2] = kPresets[i].b;
            break;
        }
        case Red:
        case Green:
        case Blue: {
            int& v = rgb_[rows_.selected() - Red];
            v += direction * 16;
            v = v < 0 ? 0 : v > 255 ? 255 : v;
            break;
        }
        case Brightness:
            percent_ += direction * 10;
            percent_ = percent_ < 10 ? 10 : percent_ > 100 ? 100 : percent_;
            break;
        default: return;
    }
    show();
}

bool LedApp::onKey(const KeyEvent& e) {
    switch (e.key) {
        case Key::Up: rows_.up(); requestRedraw(); return true;
        case Key::Down: rows_.down(); requestRedraw(); return true;
        case Key::Left: adjust(-1); return true;
        case Key::Right: adjust(1); return true;
        case Key::Select:
            if (rows_.selected() == Test)
                bus_.publish(Event::withText(EventType::Notification, "A Notification's flash", static_cast<int32_t>(NotificationLevel::Info)));
            else
                adjust(1);
            return true;
        default: return false;  // Back leaves the App
    }
}

void LedApp::help(std::vector<KeyHelp>& out) const { keys::add(out, keys::kLed); }

void LedApp::draw(Canvas& c) {
    const auto& area = theme::kContent;
    constexpr int kSwatch = 44;
    theme::Rect list{area.x, area.y, area.w - kSwatch - 8, area.h};
    widgets::list(
        c, rows_, list,
        [](int i) {
            static const char* const kNames[] = {"Light", "Colour", "Red", "Green", "Blue", "Brightness", "Try a Notification"};
            return std::string(kNames[i]);
        },
        [this](int i) -> std::string {
            switch (i) {
                case Light: return on_ ? "on" : "off";
                case Colour: { int p = preset(); return p < 0 ? "custom" : kPresets[p].name; }
                case Red: case Green: case Blue: return std::to_string(rgb_[i - Red]);
                case Brightness: return std::to_string(percent_) + "%";
                default: return "";
            }
        });
    // The colour as the screen can show it (at full brightness: the LED's own is set by Brightness).
    int x = area.x + area.w - kSwatch - 4, y = area.y + 6;
    c.fillRoundRect(x, y, kSwatch, kSwatch, 6, on_ ? c.color565(rgb_[0], rgb_[1], rgb_[2]) : theme::kMuted);
    c.drawRoundRect(x, y, kSwatch, kSwatch, 6, theme::kText);
    c.setTextColor(theme::kMuted);
    c.drawCenterString(on_ ? "lit" : "off", x + kSwatch / 2, y + kSwatch + 4);
}

}  // namespace roro
