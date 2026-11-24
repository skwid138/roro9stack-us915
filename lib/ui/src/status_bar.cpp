#include "status_bar.h"

#include <algorithm>

namespace roro::status {

int wifiBars(int rssi) { return rssi >= -60 ? 3 : rssi >= -70 ? 2 : rssi >= -80 ? 1 : 0; }

bool packetFlash(uint32_t lastPacketMs, uint32_t nowMs) { return lastPacketMs && nowMs - lastPacketMs < kPacketFlashMs; }

std::vector<Mark> marks(const StatusInfo& s) {
    using T = Tone;
    std::vector<Mark> m;
    auto text = [&](std::string t, Tone tone, int priority) { m.push_back({Shape::Text, std::move(t), tone, 0, priority}); };
    // Priorities: what the device is doing now and what needs a look are kept longest; what is merely on goes
    // first.
    text(s.clock, T::Text, 100);
    if (s.unread > 0) text("[" + std::to_string(s.unread) + "]", T::Message, 85);
    if (s.notifications > 0) text("N" + std::to_string(s.notifications), T::Message, 78);  // needs a look, after REC
    if (s.batteryPercent >= 0) text(std::to_string(s.batteryPercent) + "%", s.batteryPercent <= 15 ? T::Warning : T::Text, 90);
    if (s.sdPresent) text("SD", s.sdLevel >= 80 ? T::Warning : T::Muted, s.sdLevel >= 80 ? 75 : 30);
    switch (s.wifi) {
        case StatusInfo::Wifi::Connected: m.push_back({Shape::Wifi, "W", T::Text, s.wifiBars, 70}); break;
        case StatusInfo::Wifi::Searching: text("W?", T::Muted, 70); break;
        case StatusInfo::Wifi::Monitoring: text("MON", T::Accent, 70); break;
        case StatusInfo::Wifi::None: break;
    }
    switch (s.ble) {  // Q328: there while Bluetooth is on, bright with a phone connected
        case StatusInfo::Ble::On: text("B", T::Muted, 55); break;
        case StatusInfo::Ble::Connected: text("B", T::Accent, 55); break;
        case StatusInfo::Ble::Off: break;
    }
    switch (s.vpn) {  // Q252: there while the tunnel is wanted, bright once the peer has answered
        case StatusInfo::Vpn::Trying: text("VPN", T::Muted, 65); break;
        case StatusInfo::Vpn::Up: text("VPN", T::Accent, 65); break;
        case StatusInfo::Vpn::Off: break;
    }
    if (s.ssh) text("SSH", T::Accent, 60);  // Q260: a session goes on, whatever App is in front
    switch (s.debug) {  // Q190: there while the console listens, bright with someone connected
        case StatusInfo::Debug::On: text("DBG", T::Muted, 40); break;
        case StatusInfo::Debug::Client: text("DBG", T::Accent, 40); break;
        case StatusInfo::Debug::Off: break;
    }
    if (s.muted) text("MUTE", T::Muted, 35);
    if (s.player == StatusInfo::Player::Playing) text("PLAY", T::Accent, 80);
    if (s.player == StatusInfo::Player::Paused) text("PAUS", T::Muted, 58);  // merely a setting: it gives way early
    if (s.tracking) text("REC", T::Warning, 80);
    if (s.capturing) text("CAP", T::Warning, 80);
    if (s.meshUnread && s.radio != StatusInfo::Radio::None) m.push_back({Shape::Dot, "", T::Message, 0, 49});  // M4, Q301
    switch (s.radio) {  // Q101: muted while listening, bright for a moment on each packet
        case StatusInfo::Radio::Listening: text("L", T::Muted, 50); break;
        case StatusInfo::Radio::Packet: text("L", T::Accent, 50); break;
        case StatusInfo::Radio::Sweep: text("SW", T::Muted, 50); break;
        case StatusInfo::Radio::None: break;
    }
    switch (s.gnss) {  // Q61: muted while searching, normal with a Fix, the count with a 3D Fix
        case StatusInfo::Gnss::Searching: text("G", T::Muted, 45); break;
        case StatusInfo::Gnss::TwoD: text("G", T::Text, 45); break;
        case StatusInfo::Gnss::ThreeD: text("G" + std::to_string(s.gnssSatellites), T::Text, 45); break;
        case StatusInfo::Gnss::None: break;
    }
    if (s.compose) text(std::string("opt ") + (s.compose == '*' ? "" : std::string(1, s.compose)), T::Accent, 95);
    return m;
}

Layout layout(const std::vector<Mark>& all, int width, const std::function<int(const std::string&)>& textWidth) {
    auto widthOf = [&](const Mark& k) {
        switch (k.shape) {
            case Shape::Dot: return kDotWidth;
            case Shape::Wifi: return kBarsWidth + textWidth(k.text) + kGap;
            case Shape::Text: break;
        }
        return textWidth(k.text) + kGap;
    };
    std::vector<Mark> kept = all;
    int room = width - 3 * kEdge - kMinTitle;  // the right margin, the name's left one, and one between
    auto total = [&]() {
        int sum = 0;
        for (const Mark& k : kept) sum += widthOf(k);
        return sum;
    };
    while (!kept.empty() && total() > room) {
        // The lowest priority gives way; of equals, the one furthest from the clock.
        auto lowest = kept.begin();
        for (auto i = kept.begin(); i != kept.end(); ++i)
            if (i->priority <= lowest->priority) lowest = i;
        kept.erase(lowest);
    }
    Layout out;
    int x = width - kEdge;
    for (const Mark& k : kept) {
        out.marks.push_back({k, x});
        x -= widthOf(k);
    }
    out.titleWidth = x - 2 * kEdge;
    return out;
}

}  // namespace roro::status
