#include "repeater_catalog.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <iterator>

namespace roro::rpt {

namespace {

using G = Group;
using K = Kind;
using E = Effect;
using D = Danger;

// The table of PROTOCOL.md, "The repeater's remote CLI, command by command", at repeater-v1.19.0 (Q476),
// cut into the App's groups (Q468). Left out: what runs only on the repeater's USB console (`erase`,
// `stats-*`, `get acl`, reading the `log`, `get prv.key`, `set freq`), and what only some boards or
// builds have (bridge, `extra.sf`, `pwrmgt`, `bootloader.ver`, `gps guard/fence/ref`, a board's own
// commands), which the Console still sends (Q476). Defaults are a new install's; a build may set others,
// and where a build always does (radio, power, name, admin password) there is none.
constexpr Command kCatalog[] = {
    // Status: the status request (RepeaterStats) is the group's page; these complete it.
    {.group = G::Status, .label = "Firmware", .get = "ver", .help = "The firmware's version and build date.", .autoRead = true},
    {.group = G::Status, .label = "Board", .get = "board", .help = "The hardware model.", .autoRead = true},
    {.group = G::Status, .label = "Role", .get = "get role", .help = "The firmware's role: repeater, room server or sensor.",
     .autoRead = true},
    {.group = G::Status, .label = "Public key", .get = "get public.key", .help = "The repeater's public key, in hex.",
     .autoRead = true},

    // Neighbours: request 06 is the group's page.
    {.group = G::Neighbours, .label = "Neighbour list", .get = "neighbors",
     .help = "The repeaters it heard directly: key prefix, seconds ago, SNR x4. The page above has the same."},
    {.group = G::Neighbours, .label = "Discover", .set = "discover.neighbors",
     .help = "Ask nearby repeaters to answer, to refresh the neighbour list."},
    {.group = G::Neighbours, .label = "Forget a neighbour", .set = "neighbor.remove {}", .kind = K::Hex, .min = 2, .max = 64,
     .effect = E::NotSaved, .help = "Forget a neighbour by its key prefix, in hex."},

    // Access list: request 05 is the group's page.
    {.group = G::AccessList, .label = "Set permissions", .set = "setperm {}", .kind = K::Permission, .effect = E::Saved,
     .danger = D::Confirm,
     .consequence = "This changes who may administer the repeater. 0 removes the node: an admin removed is cut off.",
     .help = "Give a node admin (3) or read-only (1) rights by its full key, or remove it (0) by its key or a "
             "prefix of it."},

    // Owner: request 07 is the group's page.
    {.group = G::Owner, .label = "Owner info", .get = "get owner.info", .set = "set owner.info {}", .kind = K::Text,
     .min = 0, .max = 119, .def = "", .effect = E::Saved,
     .help = "Contact text for the repeater's owner, given to anyone who asks. | starts a new line.", .autoRead = true},

    // Telemetry: request 03 is the group's page.
    {.group = G::Telemetry, .label = "Sensor settings", .get = "sensor list",
     .help = "The board's sensor settings. A long list ends with next:<n>: send sensor list <n> in the Console.",
     .autoRead = true},
    {.group = G::Telemetry, .label = "Read a setting", .set = "sensor get {}", .kind = K::Text, .min = 1, .max = 60,
     .words = " ", .help = "Read one sensor setting by its name."},
    {.group = G::Telemetry, .label = "Change a setting", .set = "sensor set {}", .kind = K::Text, .min = 3, .max = 131,
     .help = "Change a sensor setting: its name, a space, the value. Whether it is kept depends on the board."},

    // Radio
    {.group = G::Radio, .label = "Radio", .get = "get radio", .set = "set radio {}", .kind = K::Radio,
     .effect = E::SavedReboot, .danger = D::Confirm,
     .consequence = "After its next restart the repeater uses these radio settings: on others than this device's, "
                    "it is out of reach.",
     .help = "Frequency, bandwidth, spreading factor and coding rate.", .autoRead = true},
    {.group = G::Radio, .label = "Frequency", .get = "get freq", .help = "The radio frequency in MHz. Radio changes it.",
     .autoRead = true},
    {.group = G::Radio, .label = "TX power", .get = "get tx", .set = "set tx {}", .kind = K::Int, .min = -9, .max = 30,
     .unit = "dBm", .presets = "10|14|17|20|22", .effect = E::Saved, .danger = D::Confirm,
     .consequence = "Applied at once: too low, and this device may no longer reach the repeater.",
     .help = "Transmit power. Keep within the board's maximum.", .autoRead = true},
    {.group = G::Radio, .label = "RX boost", .get = "get radio.rxgain", .set = "set radio.rxgain {}", .kind = K::OnOff,
     .def = "on", .effect = E::Saved,
     .help = "Boosted receive gain on SX126x radios. Others answer Error: unsupported.", .autoRead = true},
    {.group = G::Radio, .label = "AGC reset", .get = "get agc.reset.interval", .set = "set agc.reset.interval {}",
     .kind = K::Int, .min = 0, .max = 1020, .unit = "s", .def = "0", .presets = "60|300", .effect = E::Saved,
     .help = "Reset the radio's automatic gain this often, rounded to 4 s. 0 = never.", .autoRead = true},
    {.group = G::Radio, .label = "Path hash size", .get = "get path.hash.mode", .set = "set path.hash.mode {}",
     .kind = K::Int, .min = 0, .max = 2, .def = "0", .presets = "1|2", .effect = E::Saved,
     .help = "Size of each hop's hash in the floods it starts: 0 = 1 byte, 1 = 2, 2 = 3.", .autoRead = true},
    {.group = G::Radio, .label = "Extra ACKs", .get = "get multi.acks", .set = "set multi.acks {}", .kind = K::Int,
     .min = 0, .max = 255, .def = "0", .presets = "1", .effect = E::Saved,
     .help = "Extra copies of each acknowledgement: a client setting, unused by a repeater.", .autoRead = true},
    {.group = G::Radio, .label = "Try radio", .set = "tempradio {}", .kind = K::TempRadio, .effect = E::Temporary,
     .danger = D::Confirm,
     .consequence = "The repeater switches to these settings for the minutes given: on others than this "
                    "device's, it is out of reach until they end.",
     .help = "Try other radio settings for some minutes, then back to the saved ones."},

    // Forwarding
    {.group = G::Forwarding, .label = "Repeat", .get = "get repeat", .set = "set repeat {}", .kind = K::OnOff, .def = "on",
     .effect = E::Saved, .danger = D::Confirm,
     .consequence = "The repeater stops forwarding every packet: it only listens.", .dangerIf = "off",
     .help = "Whether it forwards packets. Off makes it a silent listener.", .autoRead = true},
    {.group = G::Forwarding, .label = "Flood hops", .get = "get flood.max", .set = "set flood.max {}", .kind = K::Int,
     .min = 0, .max = 64, .unit = "hops", .def = "64", .presets = "8|16|32", .effect = E::Saved,
     .help = "Do not forward a flood that has travelled more hops than this.", .autoRead = true},
    {.group = G::Forwarding, .label = "Unscoped hops", .get = "get flood.max.unscoped", .set = "set flood.max.unscoped {}",
     .kind = K::Int, .min = 0, .max = 64, .unit = "hops", .def = "64", .presets = "8|16", .effect = E::Saved,
     .help = "Hop limit for floods without a region.", .autoRead = true},
    {.group = G::Forwarding, .label = "Advert hops", .get = "get flood.max.advert", .set = "set flood.max.advert {}",
     .kind = K::Int, .min = 0, .max = 64, .unit = "hops", .def = "8", .presets = "4|16", .effect = E::Saved,
     .help = "Hop limit for the adverts it forwards.", .autoRead = true},
    {.group = G::Forwarding, .label = "Loop detection", .get = "get loop.detect", .set = "set loop.detect {}",
     .kind = K::Word, .words = "off|minimal|moderate|strict", .def = "minimal", .effect = E::Saved,
     .help = "How strictly it drops floods that already passed through it.", .autoRead = true},
    {.group = G::Forwarding, .label = "Flood delay", .get = "get txdelay", .set = "set txdelay {}", .kind = K::Float,
     .min = 0, .max = 2, .def = "0.5", .presets = "1|1.5", .effect = E::Saved,
     .help = "Random wait before forwarding a flood, as a factor of its airtime.", .autoRead = true},
    {.group = G::Forwarding, .label = "Direct delay", .get = "get direct.txdelay", .set = "set direct.txdelay {}",
     .kind = K::Float, .min = 0, .max = 2, .def = "0.3", .presets = "0.2|0.5", .effect = E::Saved,
     .help = "Random wait before forwarding a direct packet, as a factor of its airtime.", .autoRead = true},
    {.group = G::Forwarding, .label = "Weak flood delay", .get = "get rxdelay", .set = "set rxdelay {}", .kind = K::Float,
     .min = 0, .max = 20, .def = "0", .presets = "3|5", .effect = E::Saved,
     .help = "Delay forwarding weaker floods, more the weaker they are. 0 = off.", .autoRead = true},
    {.group = G::Forwarding, .label = "Airtime factor", .get = "get af", .set = "set af {}", .kind = K::Float, .min = 0,
     .max = 9, .def = "1", .presets = "0|2|9", .effect = E::Saved,
     .help = "Silence after each send, as a multiple of its airtime. 1 = 50% duty cycle.", .autoRead = true},
    {.group = G::Forwarding, .label = "Duty cycle", .get = "get dutycycle", .set = "set dutycycle {}", .kind = K::Float,
     .min = 1, .max = 100, .unit = "%", .def = "50", .presets = "10|25|100", .effect = E::Saved,
     .help = "Share of the time it may transmit: the airtime factor seen another way.", .autoRead = true},
    {.group = G::Forwarding, .label = "Busy threshold", .get = "get int.thresh", .set = "set int.thresh {}",
     .kind = K::Int, .min = 0, .max = 255, .def = "0", .presets = "10|14", .effect = E::Saved,
     .help = "How far above the noise floor the channel counts as busy. 0 = off.", .autoRead = true},
    {.group = G::Forwarding, .label = "Listen first (CAD)", .get = "get cad", .set = "set cad {}", .kind = K::OnOff,
     .def = "off", .effect = E::Saved, .help = "Listen for LoRa activity in hardware before each transmission.",
     .autoRead = true},

    // Adverts
    {.group = G::Adverts, .label = "Advert now", .set = "advert", .help = "Send a flood advert now."},
    {.group = G::Adverts, .label = "Zero-hop advert", .set = "advert.zerohop", .help = "Send an advert to direct neighbours only."},
    {.group = G::Adverts, .label = "Flood advert every", .get = "get flood.advert.interval", .set = "set flood.advert.interval {}",
     .kind = K::Int, .min = 3, .max = 168, .zeroOk = true, .unit = "hours", .def = "47", .presets = "0|12|24|168",
     .effect = E::Saved, .help = "How often it sends a flood advert across the mesh. 0 = never.", .autoRead = true},
    {.group = G::Adverts, .label = "Local advert every", .get = "get advert.interval", .set = "set advert.interval {}",
     .kind = K::Int, .min = 60, .max = 240, .zeroOk = true, .unit = "minutes", .def = "0", .presets = "60|120|240",
     .effect = E::Saved,
     .help = "How often it advertises to direct neighbours. 0 = never. A new install sends every 2 minutes until "
             "its first saved change, which turns it off.",
     .autoRead = true},
    {.group = G::Adverts, .label = "Advert position", .get = "get advert.loc", .set = "set advert.loc {}", .kind = K::Word,
     .words = "none|prefs|share", .def = "prefs", .effect = E::Saved, .danger = D::Privacy,
     .help = "Whether its adverts carry a position: none, the stored one (prefs), or the GPS fix (share).",
     .autoRead = true},

    // Name and passwords
    {.group = G::Names, .label = "Name", .get = "get name", .set = "set name {}", .kind = K::Text, .min = 1, .max = 31,
     .words = "[]\\:,?*", .effect = E::Saved, .help = "The repeater's name in its adverts.", .autoRead = true},
    {.group = G::Names, .label = "Admin password", .set = "password {}", .kind = K::Text, .min = 1, .max = 15,
     .effect = E::Saved, .danger = D::Confirm,
     .consequence = "The admin password changes. This device keeps the new one; tell any other admin.",
     .help = "Change the admin password. It must differ from the guest and read-only ones.", .secret = true},
    {.group = G::Names, .label = "Guest password", .get = "get guest.password", .set = "set guest.password {}",
     .kind = K::Text, .min = 0, .max = 15, .def = "", .effect = E::Saved, .danger = D::Confirm,
     .consequence = "Guests may read the status, neighbours and base telemetry. Empty lets anyone in as a guest.",
     .help = "The guest password. Empty lets anyone log in as a guest.", .autoRead = true, .secret = true},
    {.group = G::Names, .label = "Read-only password", .get = "get ro.password", .set = "set ro.password {}",
     .kind = K::Text, .min = 0, .max = 15, .def = "", .effect = E::Saved,
     .help = "Read-only logins: status, telemetry and neighbours, no commands. Empty = off.", .autoRead = true,
     .secret = true},
    {.group = G::Names, .label = "Read-only logins", .get = "get allow.read.only", .set = "set allow.read.only {}",
     .kind = K::OnOff, .def = "off", .effect = E::Saved, .help = "A room server's setting: no effect on a repeater.",
     .autoRead = true},
    {.group = G::Names, .label = "Identity key", .set = "set prv.key {}", .kind = K::Hex, .min = 128, .max = 128,
     .effect = E::SavedReboot, .danger = D::Confirm,
     .consequence = "After its restart the repeater is another node: every client must find it and log in again.",
     .help = "Replace the repeater's private key (128 hex digits).", .secret = true},

    // Clock
    {.group = G::Clock, .label = "Clock", .get = "clock", .help = "The repeater's clock, UTC.", .autoRead = true},
    {.group = G::Clock, .label = "Sync clock", .set = "clock sync",
     .help = "Set the repeater's clock from this device's. Forward only."},
    {.group = G::Clock, .label = "Set time", .set = "time {}", .kind = K::Epoch,
     .help = "Set the clock to a Unix time, later than its own."},
    {.group = G::Clock, .label = "Reset clock, restart", .set = "clkreboot", .effect = E::Restart, .danger = D::Confirm,
     .consequence = "Its clock goes back to May 2024 and it restarts: its adverts look old until its clock is set.",
     .help = "Reset the clock to 2024 and restart. Rarely what you want.", .noReply = true},

    // GPS and position
    // `gps on` and `gps off` are commands of their own, matched by prefix: not a setting `gps <value>`, which
    // would take the Console's `gps guard` (a build's) for a bad value.
    {.group = G::Gps, .label = "GPS", .get = "gps",
     .help = "The GPS's state: on or off, active, its last fix's age, continuous or periodic.", .autoRead = true},
    {.group = G::Gps, .label = "Switch GPS on", .set = "gps on", .effect = E::Saved, .help = "Switch the GPS on. It is off on a new install."},
    {.group = G::Gps, .label = "Switch GPS off", .set = "gps off", .effect = E::Saved, .help = "Switch the GPS off."},
    {.group = G::Gps, .label = "Fix once", .set = "gps once", .help = "Take one GPS fix now."},
    {.group = G::Gps, .label = "Fix once, set clock", .set = "gps once -s", .help = "Take one GPS fix and set the clock from it."},
    {.group = G::Gps, .label = "Last fix", .get = "gps fix", .danger = D::Privacy,
     .help = "The last GPS position: the reply is the repeater's position, kept in the history."},
    {.group = G::Gps, .label = "Fix every", .get = "gps period", .set = "gps period {}", .kind = K::Duration, .min = 0,
     .max = 4294967295.0, .def = "0", .presets = "5m|15m|1h", .effect = E::Saved,
     .help = "How often to take a fix. 0 = keep the GPS on. Setting it switches the GPS on.", .autoRead = true},
    {.group = G::Gps, .label = "First fix limit", .get = "gps firstfix", .set = "gps firstfix {}", .kind = K::Duration,
     .min = 0, .max = 86400, .presets = "0|2m|5m", .effect = E::Saved,
     .help = "Give up on a first fix after this long. 0 = never.", .autoRead = true},
    {.group = G::Gps, .label = "Clock from GPS", .set = "gps sync", .help = "Set the clock from the GPS at its next fix."},
    {.group = G::Gps, .label = "Fix statistics", .get = "gps fix_stats", .help = "Time to fix, last and longest, and fixes made and missed."},
    {.group = G::Gps, .label = "GPS diagnostics", .get = "gps diag", .help = "The GPS receiver's diagnostics."},
    {.group = G::Gps, .label = "Store fix as position", .set = "gps setloc", .effect = E::Saved, .danger = D::Privacy,
     .help = "Store the current GPS fix as the repeater's position, advertised with Advert position prefs."},
    {.group = G::Gps, .label = "Latitude", .get = "get lat", .set = "set lat {}", .kind = K::Float, .min = -90, .max = 90,
     .unit = "degrees", .def = "0", .effect = E::Saved, .danger = D::Privacy,
     .help = "The stored latitude, advertised with Advert position prefs.", .autoRead = true},
    {.group = G::Gps, .label = "Longitude", .get = "get lon", .set = "set lon {}", .kind = K::Float, .min = -180,
     .max = 180, .unit = "degrees", .def = "0", .effect = E::Saved, .danger = D::Privacy,
     .help = "The stored longitude, advertised with Advert position prefs.", .autoRead = true},

    // Regions. Changes stay in RAM until `region save`, but for the default scope.
    {.group = G::Regions, .label = "Regions", .get = "region",
     .help = "The regions it knows. A list near 160 characters doesn't fit a reply and gets no answer."},
    {.group = G::Regions, .label = "Home region", .get = "region home", .set = "region home {}", .kind = K::Region,
     .min = 1, .max = 1, .effect = E::NotSaved, .help = "The repeater's home region. Save regions to keep it.",
     .autoRead = true},
    {.group = G::Regions, .label = "Default scope", .get = "region default", .set = "region default {}",
     .kind = K::Region, .min = 1, .max = 1, .def = "<null>", .effect = E::Saved,
     .help = "The region its own floods and replies are scoped to; created if missing. <null> = none.",
     .autoRead = true},
    {.group = G::Regions, .label = "Define regions", .set = "region def {}", .kind = K::Text, .min = 1, .max = 140,
     .effect = E::NotSaved, .help = "A chain of regions in one line, from the top: names separated by spaces."},
    {.group = G::Regions, .label = "Add region", .set = "region put {}", .kind = K::Region, .min = 1, .max = 2,
     .effect = E::NotSaved, .help = "Add a region: its name, then its parent's (none: the top)."},
    {.group = G::Regions, .label = "Remove region", .set = "region remove {}", .kind = K::Region, .min = 1, .max = 1,
     .effect = E::NotSaved, .help = "Remove a region that has none under it."},
    {.group = G::Regions, .label = "Allow floods", .set = "region allowf {}", .kind = K::Region, .min = 1, .max = 1,
     .effect = E::NotSaved, .help = "Forward the floods scoped to this region."},
    {.group = G::Regions, .label = "Deny floods", .set = "region denyf {}", .kind = K::Region, .min = 1, .max = 1,
     .effect = E::NotSaved, .help = "Don't forward the floods scoped to this region."},
    {.group = G::Regions, .label = "Show a region", .set = "region get {}", .kind = K::Region, .min = 1, .max = 1,
     .help = "One region, its parent, and F when its floods are forwarded."},
    {.group = G::Regions, .label = "List regions", .set = "region list {}", .kind = K::Word, .words = "allowed|denied",
     .help = "The regions whose floods it forwards, or doesn't."},
    {.group = G::Regions, .label = "Save regions", .set = "region save", .effect = E::Saved,
     .help = "Save the region table to its flash."},

    // Power and log
    {.group = G::Power, .label = "Power", .get = "power", .help = "Battery voltage and power sources.", .autoRead = true},
    {.group = G::Power, .label = "Power saving", .get = "powersaving", .set = "powersaving {}", .kind = K::OnOff,
     .def = "off", .effect = E::Saved, .help = "Let the repeater sleep between packets, to save its battery.",
     .autoRead = true},
    {.group = G::Power, .label = "Battery calibration", .get = "get adc.multiplier", .set = "set adc.multiplier {}",
     .kind = K::Float, .min = 0, .max = 100, .def = "0", .effect = E::Saved,
     .help = "A factor to correct the battery reading. 0 = the board's own.", .autoRead = true},
    {.group = G::Power, .label = "Start packet log", .set = "log start",
     .help = "Record every packet to the repeater's flash. Left on, it fills it."},
    {.group = G::Power, .label = "Stop packet log", .set = "log stop", .help = "Stop recording packets."},
    {.group = G::Power, .label = "Erase packet log", .set = "log erase", .help = "Erase the packet record. It is read only on its USB console."},
    {.group = G::Power, .label = "Clear statistics", .set = "clear stats", .help = "Reset the packet and airtime counters."},
    {.group = G::Power, .label = "Restart", .set = "reboot", .effect = E::Restart, .help = "Restart the repeater.",
     .noReply = true},
    {.group = G::Power, .label = "Switch off", .set = "poweroff", .effect = E::Restart, .danger = D::Confirm,
     .consequence = "It stays off until someone switches it on where it is.", .help = "Switch the repeater off.",
     .noReply = true},

    // Console (Q468): anything typed. Then the two commands only it sends (Q472), never listed as rows.
    {.group = G::Console, .label = "Command", .kind = K::Line, .min = 2, .max = kMaxCommand,
     .help = "Any command, as typed, with its reply. Danger commands ask first."},
    {.group = G::Console, .label = "Start OTA", .set = "start ota", .danger = D::ConsoleOnly,
     .consequence = "It opens a Wi-Fi access point with no password: anyone in range can flash the repeater until "
                    "it restarts.",
     .help = "Start a firmware update over Wi-Fi."},
    {.group = G::Console, .label = "Load regions", .set = "region load", .danger = D::ConsoleOnly,
     .consequence = "Every following line is read as a region until a blank one: send a single space to finish. "
                    "Nothing else is sent meanwhile.",
     .help = "Enter regions line by line: indented names, F where floods are allowed."},
};

// Other spellings the repeater takes for a catalogue command, so that the Console asks and masks alike.
struct Alias {
    const char* typed;
    const char* as;
};
constexpr Alias kAliases[] = {{"shutdown", "poweroff"}, {"gps advert ", "set advert.loc "}, {"gps advert", "get advert.loc"}};

constexpr const char* kGroupNames[] = {"Status", "Neighbours", "Access list", "Owner", "Telemetry", "Radio", "Forwarding",
                                       "Adverts", "Name and passwords", "Clock", "GPS and position", "Regions",
                                       "Power and log", "Console"};
static_assert(std::size(kGroupNames) == static_cast<size_t>(Group::Count));

bool startsWith(std::string_view s, std::string_view p) { return s.substr(0, p.size()) == p; }

std::string_view trim(std::string_view s) {
    while (!s.empty() && s.front() == ' ') s.remove_prefix(1);
    while (!s.empty() && s.back() == ' ') s.remove_suffix(1);
    return s;
}

// The part of a set template before its value, and whether it takes one.
std::string_view fixedPart(const char* set, bool* takesValue = nullptr) {
    std::string_view t = set;
    size_t at = t.find("{}");
    if (takesValue) *takesValue = at != std::string_view::npos;
    return at == std::string_view::npos ? t : t.substr(0, at);
}

// The '|'-separated item i of a list, or "" past its end.
std::string_view item(const char* list, int i) {
    if (!list) return {};
    std::string_view s = list;
    for (; i > 0; i--) {
        size_t bar = s.find('|');
        if (bar == std::string_view::npos) return {};
        s.remove_prefix(bar + 1);
    }
    return s.substr(0, s.find('|'));
}

int itemCount(const char* list) {
    if (!list) return 0;
    int n = 1;
    for (const char* p = list; *p; p++) n += *p == '|';
    return n;
}

// Text a v1.19.0 repeater takes: valid UTF-8 without control characters (PROTOCOL.md §1); a key typed
// on the device gives nothing else, but a pasted value might.
bool cleanText(std::string_view s) {
    for (size_t i = 0; i < s.size();) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        if (c < 0x20 || c == 0x7F) return false;
        int more = c < 0x80 ? 0 : (c & 0xE0) == 0xC0 ? 1 : (c & 0xF0) == 0xE0 ? 2 : (c & 0xF8) == 0xF0 ? 3 : -1;
        if (more < 0 || (more == 1 && c < 0xC2) || i + more >= s.size()) return false;
        for (int k = 1; k <= more; k++)
            if ((static_cast<unsigned char>(s[i + k]) & 0xC0) != 0x80) return false;
        i += more + 1;
    }
    return true;
}

bool parseInt(std::string_view s, long long& out) {
    if (s.empty()) return false;
    const char* end = s.data() + s.size();
    auto [p, ec] = std::from_chars(s.data(), end, out);
    return ec == std::errc() && p == end;
}

// A plain decimal number: digits, at most one point, a minus first; no exponent, no "nan".
bool parseFloat(std::string_view s, double& out) {
    size_t i = s.starts_with('-') ? 1 : 0, digits = 0, points = 0;
    for (size_t k = i; k < s.size(); k++) {
        if (s[k] >= '0' && s[k] <= '9') digits++;
        else if (s[k] == '.' && points++ == 0) continue;
        else return false;
    }
    if (!digits) return false;
    out = std::strtod(std::string(s).c_str(), nullptr);
    return true;
}

bool isHex(std::string_view s) {
    for (char c : s)
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))) return false;
    return true;
}

char lower(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; }

bool hexPrefixOf(std::string_view prefix, std::string_view key) {
    if (prefix.size() > key.size()) return false;
    for (size_t i = 0; i < prefix.size(); i++)
        if (lower(prefix[i]) != lower(key[i])) return false;
    return true;
}

// "N", "Ns", "Nm", "Nh" or "Nd", as the repeater's parseDuration reads it.
bool parseDuration(std::string_view s, unsigned long long& seconds) {
    if (s.empty()) return false;
    unsigned long long mult = 1;
    switch (s.back()) {
        case 's': s.remove_suffix(1); break;
        case 'm': mult = 60, s.remove_suffix(1); break;
        case 'h': mult = 3600, s.remove_suffix(1); break;
        case 'd': mult = 86400, s.remove_suffix(1); break;
        default: break;
    }
    long long n;
    if (s.empty() || s[0] == '-' || s[0] == '+' || !parseInt(s, n) || n > 4294967295LL) return false;
    seconds = static_cast<unsigned long long>(n) * mult;
    return true;
}

// RegionMap::is_name_char, upstream: letters, digits, accented characters, '-', '$' and '#'.
bool regionName(std::string_view n) {
    if (n == "*") return true;  // the wildcard, the top, found by name
    if (n.empty() || n.size() > 30) return false;
    for (char ch : n) {
        unsigned char c = static_cast<unsigned char>(ch);
        if (!(c == '-' || c == '$' || c == '#' || (c >= '0' && c <= '9') || (c >= 'A' && c != 0x7F))) return false;
    }
    return true;
}

std::string number(double v) {
    char buf[32];
    if (v == std::floor(v) && std::fabs(v) < 1e15) std::snprintf(buf, sizeof buf, "%lld", static_cast<long long>(v));
    else std::snprintf(buf, sizeof buf, "%g", v);
    return buf;
}

std::string duration(unsigned long long s) {
    if (s && s % 86400 == 0) return std::to_string(s / 86400) + "d";
    if (s && s % 3600 == 0) return std::to_string(s / 3600) + "h";
    if (s && s % 60 == 0) return std::to_string(s / 60) + "m";
    return std::to_string(s) + "s";
}

std::string withUnit(double v, const char* unit) {
    std::string s = number(v);
    if (unit) s += (unit[0] == '%' ? "" : " ") + std::string(unit);
    return s;
}

std::string range(const Command& c) {
    std::string r = withUnit(c.min, nullptr) + " to " + withUnit(c.max, c.unit);
    return c.zeroOk ? "0, or " + r : r;
}

std::string radioCheck(std::string_view v, int parts) {
    std::string_view p[5];
    int n = 0;
    for (size_t at = 0;;) {
        size_t comma = v.find(',', at);
        if (n == parts) return "Give " + std::to_string(parts) + " values separated by commas";
        p[n++] = v.substr(at, comma == std::string_view::npos ? std::string_view::npos : comma - at);
        if (comma == std::string_view::npos) break;
        at = comma + 1;
    }
    if (n != parts) return "Give " + std::to_string(parts) + " values separated by commas";
    double mhz, khz;
    long long sf, cr;
    if (!parseFloat(p[0], mhz) || mhz < 150 || mhz > 2500) return "Frequency: 150 to 2500 MHz";
    if (!parseFloat(p[1], khz) || khz < 7 || khz > 500) return "Bandwidth: 7 to 500 kHz";
    if (!parseInt(p[2], sf) || sf < 5 || sf > 12) return "Spreading factor: 5 to 12";
    if (!parseInt(p[3], cr) || cr < 5 || cr > 8) return "Coding rate: 5 to 8";
    long long mins;
    // tempradio takes any minutes over 0; a day at most here, as it is meant for a short try.
    if (parts == 5 && (!parseInt(p[4], mins) || mins < 1 || mins > 1440)) return "Minutes: 1 to 1440";
    // set radio and tempradio copy their argument into 132 bytes (PROTOCOL.md).
    if (v.size() > 131) return "Too long";
    return "";
}

std::string permissionCheck(std::string_view v, std::string_view ownKeyHex) {
    size_t space = v.find(' ');
    if (space == std::string_view::npos) return "Give a key, a space, then the permissions";
    std::string_view key = v.substr(0, space), perms = v.substr(space + 1);
    long long p;
    if (!parseInt(perms, p) || p < 0 || p > 255) return "Permissions: 0 to 255 (3 admin, 1 read-only, 0 remove)";
    if (!isHex(key) || key.size() % 2 || key.empty() || key.size() > 64) return "The key: hex digits, an even number";
    int role = static_cast<int>(p) & 3;
    if (role != 0 && key.size() != 64) return "Giving rights needs the full key, 64 hex digits";
    // Q472: the repeater's CLI is admin-only, so this device removed or made less than admin is locked out.
    if (!ownKeyHex.empty() && hexPrefixOf(key, ownKeyHex) && (role == 0 || (key.size() == 64 && role != 3)))
        return "Refused: this device would lock itself out";
    return "";
}

}  // namespace

std::span<const Command> catalog() { return kCatalog; }

const char* groupName(Group g) {
    size_t i = static_cast<size_t>(g);
    return i < std::size(kGroupNames) ? kGroupNames[i] : "";
}

std::string check(const Command& c, std::string_view value, std::string_view ownKeyHex) {
    bool takesValue = false;
    if (c.set) fixedPart(c.set, &takesValue);
    if (c.kind == Kind::Line) {
        std::string_view line = value;
        while (!line.empty() && line.front() == ' ') line.remove_prefix(1);
        // The repeater finds the `xx|` prefix only in a command over 4 bytes.
        if (line.size() < c.min) return "Too short";
        if (value.size() > c.max) return "At most " + number(c.max) + " bytes";
        if (!cleanText(value)) return "Not text the repeater takes";
        std::string_view v;
        bool set = false;
        // A catalogue command is checked as its row would be; a read (`get radio.fem.rxgain` is the board's
        // own, not `get radio`) or anything else goes as typed.
        if (const Command* e = match(value, &v, &set); e && set && e->kind != Kind::None) return check(*e, v, ownKeyHex);
        return "";
    }
    if (!c.set || !takesValue) return value.empty() ? "" : "Nothing to give";
    std::string_view t = c.kind == Kind::Text ? value : trim(value);
    std::string why;
    switch (c.kind) {
        case Kind::None: break;
        case Kind::Int: {
            long long n;
            if (!parseInt(t, n)) return "A whole number";
            if (!(c.zeroOk && n == 0) && (n < c.min || n > c.max)) why = "From " + range(c);
            break;
        }
        case Kind::Float: {
            double x;
            if (!parseFloat(t, x)) return "A number";
            if (x < c.min || x > c.max) why = "From " + range(c);
            break;
        }
        case Kind::OnOff:
            if (t != "on" && t != "off") why = "on or off";
            break;
        case Kind::Word: {
            bool found = false;
            for (int i = 0; i < itemCount(c.words); i++) found |= t == item(c.words, i);
            if (!found) {
                why = "One of:";
                for (int i = 0; i < itemCount(c.words); i++) why += (i ? ", " : " ") + std::string(item(c.words, i));
            }
            break;
        }
        case Kind::Text:
            if (t.size() < c.min) why = c.min > 1 ? "Too short" : "Can't be empty";
            else if (t.size() > c.max) why = "At most " + number(c.max) + " bytes";
            else if (!cleanText(t)) why = "Not text the repeater takes";
            else if (c.words && t.find_first_of(c.words) != std::string_view::npos)
                why = std::string(c.words) == " " ? "No spaces" : "None of " + std::string(c.words);
            break;
        case Kind::Duration: {
            unsigned long long s;
            if (!parseDuration(t, s)) return "A number, with s, m, h or d after it";
            if (s > c.max) why = "At most " + duration(static_cast<unsigned long long>(c.max));
            break;
        }
        case Kind::Radio: why = radioCheck(t, 4); break;
        case Kind::TempRadio: why = radioCheck(t, 5); break;
        case Kind::Permission: why = permissionCheck(t, ownKeyHex); break;
        case Kind::Hex:
            if (!isHex(t) || t.size() % 2) why = "Hex digits, an even number";
            else if (t.size() < c.min || t.size() > c.max)
                why = c.min == c.max ? number(c.min) + " hex digits" : number(c.min) + " to " + number(c.max) + " hex digits";
            break;
        case Kind::Epoch: {
            long long n;
            if (t.empty() || t[0] == '-' || t[0] == '+' || !parseInt(t, n) || n < 1 || n > 4294967295LL)
                why = "Seconds since 1970";
            break;
        }
        case Kind::Region: {
            int names = 0;
            for (std::string_view rest = t;; names++) {
                size_t sp = rest.find(' ');
                std::string_view name = rest.substr(0, sp);
                if (!regionName(name) && !(c.def && name == c.def)) return "A region name: letters, digits, - $ #";
                if (sp == std::string_view::npos) {
                    names++;
                    break;
                }
                rest.remove_prefix(sp + 1);
            }
            if (names < c.min || names > c.max) why = c.max > 1 ? "A name, then its parent's" : "One name";
            break;
        }
        case Kind::Line: break;
    }
    if (why.empty() && build(c, t).size() > kMaxCommand) why = "Too long";
    return why;
}

std::string build(const Command& c, std::string_view value) {
    // The repeater skips leading spaces before the `xx|` prefix, not after it.
    if (c.kind == Kind::Line) return std::string(value.substr(std::min(value.find_first_not_of(' '), value.size())));
    if (!c.set) return c.get ? c.get : "";
    std::string_view t = c.kind == Kind::Text ? value : trim(value);
    std::string_view tpl = c.set;
    size_t at = tpl.find("{}");
    if (at == std::string_view::npos) return std::string(tpl);
    return std::string(tpl.substr(0, at)) + std::string(t) + std::string(tpl.substr(at + 2));
}

int presetCount(const Command& c) { return itemCount(c.kind == Kind::OnOff ? "on|off" : c.kind == Kind::Word ? c.words : c.presets); }

std::string_view preset(const Command& c, int i) {
    return item(c.kind == Kind::OnOff ? "on|off" : c.kind == Kind::Word ? c.words : c.presets, i);
}

bool typed(const Command& c) {
    if (!c.set && c.kind != Kind::Line) return false;
    return c.kind != Kind::None && c.kind != Kind::OnOff && c.kind != Kind::Word;
}

std::string danger(const Command& c, std::string_view value) {
    if (c.kind == Kind::Line) {
        std::string_view v;
        bool set = false;
        const Command* e = match(value, &v, &set);
        return e && set ? danger(*e, v) : "";
    }
    if (c.danger != Danger::Confirm && c.danger != Danger::ConsoleOnly) return "";
    // `set repeat` takes anything but "off" as on, by its first three letters (CommonCLI).
    if (c.dangerIf && !startsWith(trim(value), c.dangerIf)) return "";
    return c.consequence ? c.consequence : "";
}

std::string help(const Command& c) {
    std::string out;
    bool takesValue = false;
    if (c.set) {
        std::string_view fixed = fixedPart(c.set, &takesValue);
        out = fixed;
        if (takesValue) {
            switch (c.kind) {
                case Kind::Int:
                case Kind::Float: out += "<" + std::string(c.zeroOk ? "0|" : "") + number(c.min) + ".." + number(c.max) + ">"; break;
                case Kind::OnOff: out += "on|off"; break;
                case Kind::Word: out += c.words; break;
                case Kind::Text: out += "<text>"; break;
                case Kind::Duration: out += "<N[s|m|h|d]>"; break;
                case Kind::Radio: out += "<MHz>,<kHz>,<SF>,<CR>"; break;
                case Kind::TempRadio: out += "<MHz>,<kHz>,<SF>,<CR>,<minutes>"; break;
                case Kind::Permission: out += "<key> <permissions>"; break;
                case Kind::Hex: out += "<hex>"; break;
                case Kind::Epoch: out += "<unix time>"; break;
                case Kind::Region: out += c.max > 1 ? "<name> [<parent>]" : "<name>"; break;
                default: break;
            }
        }
    } else if (c.get) {
        out = c.get;
    } else if (c.kind == Kind::Line) {
        out = "<any command>";
    }
    if (c.help) out += std::string("\n") + c.help;
    std::string limits;
    switch (takesValue ? c.kind : Kind::None) {
        case Kind::Int:
        case Kind::Float: limits = "From " + range(c) + "."; break;
        case Kind::Text:
            limits = "At most " + number(c.max) + " characters";
            if (c.words) limits += std::string(c.words) == " " ? ", no spaces" : ", none of " + std::string(c.words);
            limits += c.min == 0 ? "; may be empty." : ".";
            break;
        case Kind::Duration:
            limits = "Seconds, or a number then m, h or d (5m, 1h)";
            limits += c.max < 4294967295.0 ? ", at most " + duration(static_cast<unsigned long long>(c.max)) + "." : ".";
            break;
        case Kind::Radio: limits = "150-2500 MHz, 7-500 kHz, SF 5-12, CR 5-8."; break;
        case Kind::TempRadio: limits = "150-2500 MHz, 7-500 kHz, SF 5-12, CR 5-8, 1-1440 minutes."; break;
        case Kind::Permission: limits = "3 admin, 1 read-only, 0 remove. Rights need the full 64-digit key."; break;
        case Kind::Hex: limits = c.min == c.max ? number(c.min) + " hex digits." : "Up to " + number(c.max) + " hex digits."; break;
        case Kind::Epoch: limits = "Seconds since 1970."; break;
        default: break;
    }
    if (takesValue && c.kind != Kind::None) {
        if (c.def) limits += std::string(limits.empty() ? "" : " ") + "Default: " + (*c.def ? c.def : "empty") + ".";
        else if (c.get) limits += std::string(limits.empty() ? "" : " ") + "Default: set by its build.";
    }
    if (!limits.empty()) out += "\n" + limits;
    switch (c.effect) {
        case Effect::Saved: out += "\nSaved; applies at once."; break;
        case Effect::SavedReboot: out += "\nSaved; applies after it restarts."; break;
        case Effect::NotSaved: out += "\nNot saved: lost when it restarts."; break;
        case Effect::Temporary: out += "\nFor the minutes given, then undone."; break;
        case Effect::Restart: out += "\nNo reply comes back."; break;
        case Effect::None: break;
    }
    switch (c.danger) {
        case Danger::Confirm: out += std::string("\nDanger, asks first: ") + c.consequence; break;
        case Danger::ConsoleOnly: out += std::string("\nDanger, only from the Console, asks first: ") + c.consequence; break;
        case Danger::Privacy: out += "\nPrivacy: gives or advertises the repeater's position."; break;
        case Danger::None: break;
    }
    return out;
}

const Command* match(std::string_view typed, std::string_view* value, bool* command) {
    while (!typed.empty() && typed.front() == ' ') typed.remove_prefix(1);
    const std::string_view original = typed;
    std::string aliased;
    for (const Alias& a : kAliases) {
        if (startsWith(typed, a.typed)) {
            aliased = std::string(a.as) + std::string(typed.substr(std::string_view(a.typed).size()));
            typed = aliased;
            break;
        }
    }
    // As the repeater: keys and action words by prefix. The longest that fits wins, so that `gps once`
    // isn't `gps {}` with "once", and `set flood.max.advert` isn't `set flood.max`.
    const Command* best = nullptr;
    size_t bestLen = 0;
    std::string_view bestValue;
    bool bestSet = false;
    for (const Command& c : kCatalog) {
        if (c.kind == Kind::Line) continue;
        if (c.set) {
            bool takes;
            std::string_view fixed = fixedPart(c.set, &takes);
            if (startsWith(typed, fixed) && fixed.size() > bestLen) {
                best = &c, bestLen = fixed.size(), bestSet = true;
                bestValue = takes ? typed.substr(fixed.size()) : std::string_view();
            }
        }
        if (c.get && startsWith(typed, c.get) && std::string_view(c.get).size() > bestLen) {
            best = &c, bestLen = std::string_view(c.get).size(), bestSet = false;
            bestValue = {};
        }
    }
    // The value ends what was typed, alias or not.
    if (best && value) *value = bestValue.empty() ? std::string_view() : original.substr(original.size() - bestValue.size());
    if (command) *command = best && bestSet;
    return best;
}

Reply parseReply(std::string_view text) {
    Reply r;
    while (!text.empty() && text.front() == ' ') text.remove_prefix(1);
    if (startsWith(text, ">")) {
        r.kind = Reply::Kind::Value;
        text.remove_prefix(1);
        if (startsWith(text, " ")) text.remove_prefix(1);
        r.text = text;
        return r;
    }
    // The error replies of CommonCLI, CommonRadioPrefs, the GPS and the repeater (PROTOCOL.md): an older
    // repeater's own (Q476) come as `Unknown command`, `unknown config:` or `??:`.
    static constexpr std::string_view kErrors[] = {"Err", "ERR", "(ERR", "unknown config", "??:", "Unknown command",
                                                   "Bridge not supported", "Board not supported", "can't find custom var"};
    r.text = text;
    for (std::string_view e : kErrors)
        if (startsWith(text, e)) r.kind = Reply::Kind::Error;
    return r;
}

bool splitPrefix(std::string_view reply, std::string_view& prefix, std::string_view& rest) {
    if (reply.size() < kPrefixLength || reply[2] != '|') return false;
    prefix = reply.substr(0, 2);
    rest = reply.substr(kPrefixLength);
    return true;
}

std::string maskCommand(std::string_view command) {
    std::string_view prefix, rest = command;
    std::string head;
    if (splitPrefix(command, prefix, rest)) head = std::string(command.substr(0, kPrefixLength));
    std::string_view value;
    const Command* c = match(rest, &value);
    if (!c || !c->secret || value.empty()) return std::string(command);
    // The value is the end of the command (or of its alias): keep what comes before it.
    return head + std::string(rest.substr(0, rest.size() - value.size())) + "****";
}

std::string maskReply(std::string_view command, std::string_view reply) {
    std::string_view prefix, rest = reply;
    std::string head;
    if (splitPrefix(reply, prefix, rest)) head = std::string(reply.substr(0, kPrefixLength));
    // `password` repeats the new password: masked whatever it answers (Q473).
    constexpr std::string_view kNow = "password now: ";
    if (startsWith(rest, kNow)) return head + std::string(kNow) + "****";
    std::string_view cmdPrefix, cmd = command;
    splitPrefix(command, cmdPrefix, cmd);
    const Command* c = match(cmd);
    if (c && c->secret && startsWith(rest, "> ") && rest.size() > 2) return head + "> ****";
    return std::string(reply);
}

}  // namespace roro::rpt
