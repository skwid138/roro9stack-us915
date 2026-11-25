#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

// The device's answers to CLI commands (M7, Q428, Q430, Q431): one handler for a node the owner allows
// remote CLI (bit 0x10, by the mesh) and for the owner's bonded phone (RUN_CLI_COMMAND). Parsed as
// upstream's companion parses them at our pin, with its exact reply strings (lib/companion/PROTOCOL.md,
// "handleCommand parsing"); what the device won't run is refused, never half done.
namespace roro::companion {

enum class CliCaller { Node, Owner };

// Longest reply, its "xx|" prefix included: what one CLI_DATA message carries on air.
constexpr size_t kMaxCliReply = 165;

struct CliRadio {
    uint32_t freqKhz = 0;
    uint32_t bwHz = 0;
    uint8_t sf = 0, cr = 0;  // cr: the coding rate's denominator, 5 to 8
};

// What `status` tells (Q430): never a position, nothing about other nodes.
struct CliStatus {
    uint32_t upSeconds = 0;  // since the start
    int batteryPercent = -1;  // -1 when not known
    uint16_t batteryMv = 0;  // 0 when not known; said only without a percent
    bool sending = false;  // Mesh is Sending; Listening otherwise
    uint32_t airtimeUsedMs = 0, airtimeShareMs = 0;  // in the last hour, of what the Region allows
};

// What the CLI needs from the device. The rules for a change are the device's (Settings'): it answers
// "" when the change is made, or why not.
class CliDevice {
   public:
    virtual ~CliDevice() = default;
    virtual std::string version() = 0;  // "v0.36.0"
    virtual std::string buildDate() = 0;  // as upstream writes it: "25 Nov 2026"
    virtual std::string board() = 0;
    virtual std::string meshName() = 0;
    virtual CliRadio radio() = 0;
    virtual int txPowerDbm() = 0;
    virtual CliStatus status() = 0;
    virtual std::string setMeshName(std::string_view name) = 0;
    virtual int utcOffsetMinutes() = 0;  // the time zone's, now (summer time included); east positive
    virtual std::string setTimeZone(std::string_view posixRule) = 0;
};

struct CliReply {
    std::string text;  // at most kMaxCliReply bytes, never cut inside a UTF-8 character
    bool reboot = false;  // restart once the reply is sent
};

CliReply runCli(std::string_view command, CliCaller caller, CliDevice& device);

// The POSIX TZ rule of a fixed zone `hours` east of UTC, without summer time: "<+03>-3" (POSIX counts
// west of UTC as positive, so the sign is the other way round).
std::string fixedZoneRule(int hours);

}  // namespace roro::companion
