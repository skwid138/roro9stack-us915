#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace roro {

// What the Status Bar shows (architecture review, finding #6): the device's state as main.cpp reads it,
// and the marks drawn from it, laid out here so that they're tested on a PC. src/ui/widgets.cpp draws them.
struct StatusInfo {
    std::string title;
    int batteryPercent = -1;  // -1: unknown
    std::string clock = "--:--";
    bool sdPresent = false;
    int sdLevel = 0;  // StorageMonitor level
    char compose = 0;  // pending Compose Key state
    enum class Wifi { None, Searching, Connected, Monitoring } wifi = Wifi::None;
    int wifiBars = 0;  // 0..3 when Connected
    int unread = 0;    // unread messages across Services
    int notifications = 0;  // Notifications that came since the Notifications App was last open
    enum class Gnss { None, Searching, TwoD, ThreeD } gnss = Gnss::None;  // None: GNSS off (Q61)
    int gnssSatellites = 0;  // used in the Fix
    bool tracking = false;   // a Track is recording (Q63)
    enum class Radio { None, Listening, Packet, Sweep } radio = Radio::None;  // M3, Q101: Packet flashes
    bool capturing = false;  // a LoRa Capture is recording (Q97)
    enum class Debug { Off, On, Client } debug = Debug::Off;  // the Debug Console listens (ADR 0010, Q190)
    enum class Vpn { Off, Trying, Up } vpn = Vpn::Off;        // the WireGuard tunnel (issue #8, Q252)
    bool ssh = false;                                         // an SSH session is open (issue #2, Q260)
    enum class Ble { Off, On, Connected } ble = Ble::Off;     // Bluetooth (M6, Q328): bright with the app connected
    bool meshUnread = false;  // a mesh channel has messages not read yet (M4, Q301): a dot by the radio mark
    bool muted = false;       // the Volume is 0: why nothing sounds
    enum class Player { Off, Playing, Paused } player = Player::Off;  // the Player Service

    // Every field, by construction: the bar is drawn again when any of them changes.
    bool operator==(const StatusInfo&) const = default;
};

namespace status {

int wifiBars(int rssi);  // 0..3: -80, -70, -60 dBm and up
constexpr uint32_t kPacketFlashMs = 400;
bool packetFlash(uint32_t lastPacketMs, uint32_t nowMs);  // Q101: bright for a moment on each packet; 0: none yet

enum class Tone : uint8_t { Text, Muted, Accent, Warning, Message };
enum class Shape : uint8_t { Text, Wifi, Dot };  // Wifi: three signal bars, then its text
struct Mark {
    Shape shape = Shape::Text;
    std::string text;
    Tone tone = Tone::Text;
    int bars = 0;      // Wifi
    int priority = 0;  // the lowest gives way first when the bar is full
};

// The marks, right to left as drawn: the clock at the right edge.
std::vector<Mark> marks(const StatusInfo& s);

constexpr int kEdge = 3;       // a margin each side
constexpr int kGap = 6;        // after a text mark
constexpr int kBarsWidth = 14; // the Wifi mark's bars, before its text
constexpr int kDotWidth = 5;
constexpr int kMinTitle = 40;  // the App's name keeps at least this (8 characters)

struct Placed {
    Mark mark;
    int right;  // its right edge
};
struct Layout {
    std::vector<Placed> marks;  // those that fit
    int titleWidth = 0;         // what is left for the App's name
};
// The marks within `width`, leaving the name kMinTitle: the lowest priority give way first (2026-11-23:
// everything on came to 262 px of 237, the name vanished and the marks ran on).
Layout layout(const std::vector<Mark>& marks, int width, const std::function<int(const std::string&)>& textWidth);

}  // namespace status
}  // namespace roro
