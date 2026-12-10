#pragma once

#include <array>
#include <utility>
#include <initializer_list>
#include <string>

#include "event_bus.h"
#include "key_value_store.h"

namespace roro {

enum class Setting : uint8_t {
    SetupDone,        // bool: first-boot wizard completed
    LongName,         // string, 1..39 bytes
    Region,           // string, a Region the radio is made for (lora::findRegion): "EU868", "US915"
    RegionConfirmed,  // bool: nothing transmits until true
    Timezone,         // string, POSIX TZ
    Brightness,       // int, 10..100 %
    DimTimeoutS,      // int, 5..600, below OffTimeoutS
    OffTimeoutS,      // int, 10..3600, above DimTimeoutS
    Sound,            // bool
    ProbeMacRaw,      // bool: probe-request Logs keep raw MAC addresses
    WifiEnabled,      // bool: the Wi-Fi Service stays Connected when a Saved Network is in range
    GnssEnabled,      // bool: the GNSS Service reads the receiver (M2, Q58)
    CoordinatesDms,   // bool: show degrees, minutes and seconds instead of decimal degrees (Q64)
    LoraPreset,       // int: the LoRa Scanner's preset, an index into lora::scanPreset (M3, Q95): MeshCore by default
    Dns1,             // string: the first DNS server, an IPv4 address (S1, Q108, Q109)
    Dns2,             // string: the second, or empty
    DnsAlways,        // bool: use them on Automatic (DHCP) networks too, instead of DHCP's
    Ntp1,             // string: the first NTP server, a host name or an IPv4 address (S1, Q110)
    Ntp2,             // string: the second, or empty
    GnssQuietForLora, // bool: put the GNSS receiver in standby while the LoRa radio listens (issue #20)
    CheckUpdates,     // bool: look for a newer release on Gitea once a day (R1, Q165)
    DebugConsole,     // bool: the Debug Console listens on Wi-Fi (ADR 0010, Q189: off unless switched on)
    DebugToken,       // string: its token, tidied (debug_auth.h); empty until the console is first switched on
    HelpTold,         // bool: this device has been told about the help key once (issue #69, Q201)
    VpnConfig,        // string: the WireGuard tunnel as a .conf (wg_config.h), private key included: never shown (issue #8)
    VpnAuto,          // bool: the tunnel starts whenever Wi-Fi is connected (Q247: off unless switched on)
    SshHosts,         // string: the SSH App's saved hosts, one user@host[:port] a line (issue #2, ssh_hosts.h)
    SshKnown,         // string: the fingerprint each server showed first, one "host:port fingerprint" a line
    SshKey,           // string: this device's own SSH private key, as OpenSSH writes one: never shown
    SshPublic,        // string: its public half, the line to put in a server's authorized_keys
    SshFont,          // int: the terminal's font, 0 (smallest) to 4
    LauncherList,     // bool: the Launcher is a list of names instead of a grid of icons (issue #9)
    Theme,            // int: the colour theme, an index into ui::palette (issue #10)
    ThemeLight,       // bool: its light side instead of its dark one
    InstallUpdates,   // bool: a newer release found by the daily check is installed without being asked for (issue #52)
    MeshEnabled,      // bool: the Mesh Service listens in the background (M4, Q290: on by default)
    MeshChannels,     // string: the channels added to Public, one a line: "#name", or "name<TAB>32 hex digits" (mesh_channels.h)
    MeshSound,        // bool: a message on a mesh channel sounds like any other (Q301: off, it only shows)
    MeshSend,         // bool: the mesh sends as well as listens (M5, Q316: off; Mesh is then "Sending")
    MeshKey,          // string: this device's MeshCore key, 192 hex digits (mesh_identity.h): never shown
    MeshPosition,     // int: where adverts say it is: 0 nowhere, 1 exactly, 2 rounded to 0.01 degree (Q307, Q317)
    Bluetooth,        // bool: the MeshCore app over Bluetooth (M6, Q322: off). Read before setup() too
    MeshRooms,        // string: the rooms' and repeaters' passwords, one "16 hex digits<TAB>password" a line (mesh_passwords.h, Q341, Q463): never shown
    Volume,           // int: how loud every sound is, 0 (silent) to 10 (lib/sound/src/volume.h)
    MeshPathHash,     // int: upstream's path hash mode, 0-2: the floods the mesh starts ask for (n + 1)-byte hashes (M7, Q490)
    RegionConfirmedId,  // string: the Region confirmed, when it isn't EU868 (whose confirmation stays RegionConfirmed); else empty
    Count
};

// Typed, validated settings in internal flash. Every accepted change is persisted immediately and
// announced with a SettingChanged event; rejected values leave the current value untouched.
class Settings {
   public:
    Settings(KeyValueStore& store, EventBus& bus);

    // Reads every setting; missing or invalid stored values fall back to defaults.
    void load();

    int32_t getInt(Setting s) const;
    bool getBool(Setting s) const;
    const std::string& getString(Setting s) const;

    bool setInt(Setting s, int32_t value);
    bool setBool(Setting s, bool value);
    bool setString(Setting s, const std::string& value);
    // Several strings together: each checked first, then all set, or none (DNS's and NTP's two servers).
    bool setStrings(std::initializer_list<std::pair<Setting, std::string>> values);

    // May the radio transmit at all: the Region is confirmed, and it's the one the radio works in, chosen at
    // start-up (lora::activeRegion()). The one rule: the radio's gate and the mesh's Sending both ask it (re-check
    // item 11).
    bool canTransmit() const;
    // Whether the Region kept here is the one the radio works in; false after another is chosen, until a restart.
    bool regionActive() const;

    // Whether the Region kept here is confirmed. EU868's confirmation is RegionConfirmed (region_ok), as it always
    // was; any other Region's is RegionConfirmedId, and region_ok is then false. A firmware from before that Region
    // (a rollback, an older release) reads an unknown Region as EU868, unconfirmed, and transmits nothing.
    bool regionConfirmed() const;
    // Chooses the Region and confirms it (the setup wizard, Settings). Each write leaves the store safe if it is the
    // last: region_ok goes false first, and true again only last, and only for EU868. False for an unknown Region.
    bool confirmRegion(const std::string& id);

    static const char* key(Setting s);
    static int32_t maxLength(Setting s);  // a string setting's, in bytes

   private:
    struct Value {
        int32_t i = 0;
        std::string str;
    };

    bool validInt(Setting s, int32_t value) const;
    bool validString(Setting s, const std::string& value) const;
    void changed(Setting s);

    KeyValueStore& store_;
    EventBus& bus_;
    std::array<Value, static_cast<size_t>(Setting::Count)> values_;
};

}  // namespace roro
