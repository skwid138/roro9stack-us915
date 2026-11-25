#include "cli.h"

#include <helpers/TxtDataHelpers.h>

#include <algorithm>
#include <iterator>

#include "version.h"

namespace roro::companion {

namespace {

constexpr std::string_view kNotAllowed = "Not allowed here";
constexpr std::string_view kUnknown = "Unknown command";
constexpr std::string_view kZoneRange = "Error, must be from -12 to +14";  // upstream's

// What upstream's companion runs and the device won't (Q428, Q431): the radio, the PIN, Wi-Fi and the
// power stay Settings' and the device's. Matched as upstream matches them: these exactly...
constexpr std::string_view kRefusedExact[] = {
    "poweroff", "shutdown",
    "get af", "get dutycycle", "get int.thresh", "get cad", "get radio.rxgain", "get rxdelay",
    "get agc.reset.interval", "get path.hash.mode", "get multi.acks", "get txdelay", "get direct.txdelay",
    "get wifi.ssid", "get wifi.pwd", "get wifi.enabled", "get wifi.status", "get wifi.ip", "set wifi.clear",
};
// ...and these by their start, a value after them.
constexpr std::string_view kRefusedPrefix[] = {
    "set radio ", "set tx ", "set pin ",
    "set af ", "set dutycycle ", "set int.thresh ", "set cad ", "set radio.rxgain ", "set rxdelay ",
    "set agc.reset.interval ", "set path.hash.mode ", "set multi.acks ", "set txdelay ", "set direct.txdelay ",
    "set wifi.ssid ", "set wifi.pwd ", "set wifi.enabled ",
};

constexpr std::string_view kSetName = "set name ";
constexpr std::string_view kSetZone = "set tz.offset ";

bool refused(std::string_view c) {
    return std::ranges::find(kRefusedExact, c) != std::end(kRefusedExact) ||
           std::ranges::any_of(kRefusedPrefix, [c](std::string_view p) { return c.starts_with(p); });
}

// The owner's changes (Q431): a node allowed CLI only reads.
bool ownersOnly(std::string_view c) {
    return c == "reboot" || c == "get tz.offset" || c.starts_with(kSetName) || c.starts_with(kSetZone);
}

// Upstream's "get tx" also answers "get tx <anything>", not "get txdelay".
bool isGetTx(std::string_view c) { return c.starts_with("get tx") && (c.size() == 6 || c[6] == ' '); }

std::string radioText(const CliRadio& r) {
    // As upstream's CommonRadioPrefs: its settings are floats in MHz and kHz, written by its helpers.
    std::string out = StrHelper::ftoa(r.freqKhz / 1000.0f);
    out += ',';
    out += StrHelper::ftoa3(r.bwHz / 1000.0f);
    return out + ',' + std::to_string(r.sf) + ',' + std::to_string(r.cr);
}

std::string uptimeText(uint32_t s) {
    if (s < 60) return std::to_string(s) + "s";
    if (s < 3600) return std::to_string(s / 60) + "m";
    if (s < 86400) return std::to_string(s / 3600) + "h" + std::to_string(s % 3600 / 60) + "m";
    return std::to_string(s / 86400) + "d" + std::to_string(s % 86400 / 3600) + "h";
}

std::string batteryText(const CliStatus& s) {
    if (s.batteryPercent >= 0) return std::to_string(s.batteryPercent) + "%";
    if (s.batteryMv > 0) return std::to_string(s.batteryMv) + " mV";
    return "unknown";
}

std::string statusText(CliDevice& device) {
    CliStatus s = device.status();
    uint64_t airtime = s.airtimeShareMs ? uint64_t(s.airtimeUsedMs) * 100 / s.airtimeShareMs : 0;
    return std::string("> ") + kProductName + " " + device.version() + ", up " + uptimeText(s.upSeconds) +
           ", battery " + batteryText(s) + ", " + (s.sending ? "sending" : "listening") + ", airtime " +
           std::to_string(airtime) + "% of the hour's share";
}

// Whole hours, signed, within upstream's range; false otherwise. Stricter than upstream's atof, which
// takes "abc" for 0 and so would move the clock to UTC.
bool parseHours(std::string_view text, int& hours) {
    bool negative = !text.empty() && text[0] == '-';
    if (!text.empty() && (text[0] == '-' || text[0] == '+')) text.remove_prefix(1);
    if (text.empty() || text.size() > 2) return false;
    int value = 0;
    for (char ch : text) {
        if (ch < '0' || ch > '9') return false;
        value = value * 10 + (ch - '0');
    }
    hours = negative ? -value : value;
    return hours >= -12 && hours <= 14;
}

std::string setZone(std::string_view text, CliDevice& device) {
    int hours = 0;
    if (!parseHours(text, hours)) return std::string(kZoneRange);
    // A zone already that far off now is kept, with its summer time: the phone only knows the offset.
    if (device.utcOffsetMinutes() == hours * 60) return "OK";
    std::string error = device.setTimeZone(fixedZoneRule(hours));
    return error.empty() ? "OK" : error;
}

CliReply answer(std::string_view c, CliDevice& device) {
    if (c == "ver") return {device.version() + " (Build: " + device.buildDate() + ")"};
    if (c == "board") return {device.board()};
    if (c == "get name") return {"> " + device.meshName()};
    if (c == "get radio") return {"> " + radioText(device.radio())};
    if (c == "get freq") return {std::string("> ") + StrHelper::ftoa(device.radio().freqKhz / 1000.0f)};
    if (isGetTx(c)) return {"> " + std::to_string(device.txPowerDbm())};
    if (c == "status") return {statusText(device)};
    if (c.starts_with(kSetName)) {
        std::string error = device.setMeshName(c.substr(kSetName.size()));
        return {error.empty() ? "OK" : error};
    }
    // Upstream's field is whole hours: a zone half an hour off says the hours, towards zero.
    if (c == "get tz.offset") return {"> " + std::to_string(device.utcOffsetMinutes() / 60)};
    if (c.starts_with(kSetZone)) return {setZone(c.substr(kSetZone.size()), device)};
    if (c == "reboot") return {"OK - rebooting", true};
    return {std::string(kUnknown)};
}

// At most kMaxCliReply bytes, ending on a whole UTF-8 character.
void cut(std::string& text) {
    if (text.size() <= kMaxCliReply) return;
    size_t n = kMaxCliReply;
    while (n > 0 && (static_cast<uint8_t>(text[n]) & 0xC0) == 0x80) --n;
    text.resize(n);
}

}  // namespace

CliReply runCli(std::string_view command, CliCaller caller, CliDevice& device) {
    command = command.substr(0, command.find('\0'));  // upstream's text is a C string
    while (command.starts_with(' ')) command.remove_prefix(1);
    // Upstream's "xx|" prefix: the app's way to match a reply to its command, given back as it came.
    std::string_view prefix;
    if (command.size() > 4 && command[2] == '|') {
        prefix = command.substr(0, 3);
        command.remove_prefix(3);
    }
    CliReply reply;
    if (refused(command) || (caller == CliCaller::Node && ownersOnly(command)))
        reply.text = kNotAllowed;
    else
        reply = answer(command, device);
    reply.text.insert(0, prefix);
    cut(reply.text);
    return reply;
}

std::string fixedZoneRule(int hours) {
    int size = hours < 0 ? -hours : hours;
    std::string name = std::string(hours < 0 ? "-" : "+") + (size < 10 ? "0" : "") + std::to_string(size);
    return "<" + name + ">" + std::to_string(-hours);
}

}  // namespace roro::companion
