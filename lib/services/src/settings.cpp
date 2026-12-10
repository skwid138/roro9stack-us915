#include "settings.h"

#include "debug_auth.h"
#include "ipv4.h"
#include "region_plan.h"
#include "wg_config.h"

namespace roro {

namespace {

enum class Kind : uint8_t { Bool, Int, String };

struct Definition {
    Setting setting;  // which one: its place in the table must be its place in the enum (checked below)
    const char* key;  // in NVS: never renamed, or devices lose it (test_settings pins every one)
    Kind kind;
    int32_t defaultInt;
    const char* defaultString;
    int32_t min;
    int32_t max;  // for strings: max length in bytes
};

// In the Setting enum's order; each row says which it is, and the build checks it (architecture review #7:
// a row moved in one list and not the other compiled, and gave a setting another's default).
constexpr Definition kDefinitions[] = {
    {Setting::SetupDone, "setup_done", Kind::Bool, 0, nullptr, 0, 1},
    {Setting::LongName, "long_name", Kind::String, 0, "", 1, 39},
    {Setting::Region, "region", Kind::String, 0, "EU868", 1, 8},
    {Setting::RegionConfirmed, "region_ok", Kind::Bool, 0, nullptr, 0, 1},
    {Setting::Timezone, "timezone", Kind::String, 0, "CET-1CEST,M3.5.0,M10.5.0/3", 1, 63},
    {Setting::Brightness, "brightness", Kind::Int, 60, nullptr, 10, 100},
    {Setting::DimTimeoutS, "dim_s", Kind::Int, 30, nullptr, 5, 600},
    {Setting::OffTimeoutS, "off_s", Kind::Int, 60, nullptr, 10, 3600},
    {Setting::Sound, "sound", Kind::Bool, 1, nullptr, 0, 1},
    {Setting::ProbeMacRaw, "probe_mac_raw", Kind::Bool, 1, nullptr, 0, 1},
    {Setting::WifiEnabled, "wifi_on", Kind::Bool, 1, nullptr, 0, 1},
    {Setting::GnssEnabled, "gnss_on", Kind::Bool, 1, nullptr, 0, 1},
    {Setting::CoordinatesDms, "coord_dms", Kind::Bool, 0, nullptr, 0, 1},
    {Setting::LoraPreset, "lora_preset", Kind::Int, 7, nullptr, 0, 7},  // MeshCore, after the 7 Meshtastic ones
    {Setting::Dns1, "dns1", Kind::String, 0, "9.9.9.9", 7, 15},  // Quad9
    {Setting::Dns2, "dns2", Kind::String, 0, "1.1.1.1", 0, 15},  // Cloudflare
    {Setting::DnsAlways, "dns_always", Kind::Bool, 0, nullptr, 0, 1},
    {Setting::Ntp1, "ntp1", Kind::String, 0, "pool.ntp.org", 1, 63},
    {Setting::Ntp2, "ntp2", Kind::String, 0, "time.cloudflare.com", 0, 63},
    {Setting::GnssQuietForLora, "gnss_quiet", Kind::Bool, 0, nullptr, 0, 1},  // off: GNSS stays on, as decided in M2 (Q58)
    {Setting::CheckUpdates, "check_updates", Kind::Bool, 1, nullptr, 0, 1},  // on: it only looks, and says so (R1, Q165)
    {Setting::DebugConsole, "debug_on", Kind::Bool, 0, nullptr, 0, 1},  // off: nothing listens until the owner says so (Q189)
    {Setting::DebugToken, "debug_token", Kind::String, 0, "", 0, 64},  // empty, or a valid token
    {Setting::HelpTold, "help_told", Kind::Bool, 0, nullptr, 0, 1},
    {Setting::VpnConfig, "vpn_config", Kind::String, 0, "", 0, 900},  // empty, or a .conf that parses
    {Setting::VpnAuto, "vpn_auto", Kind::Bool, 0, nullptr, 0, 1},
    {Setting::SshHosts, "ssh_hosts", Kind::String, 0, "", 0, 800},
    {Setting::SshKnown, "ssh_known", Kind::String, 0, "", 0, 2400},
    {Setting::SshKey, "ssh_key", Kind::String, 0, "", 0, 800},
    {Setting::SshPublic, "ssh_public", Kind::String, 0, "", 0, 200},
    {Setting::SshFont, "ssh_font", Kind::Int, 1, nullptr, 0, 4},
    {Setting::LauncherList, "launcher_list", Kind::Bool, 0, nullptr, 0, 1},  // off: the grid
    {Setting::Theme, "theme", Kind::Int, 0, nullptr, 0, 6},  // roro9stack's own; ui::kThemeCount of them
    {Setting::ThemeLight, "theme_light", Kind::Bool, 0, nullptr, 0, 1},
    {Setting::InstallUpdates, "auto_install", Kind::Bool, 0, nullptr, 0, 1},  // off: what runs here changes only when someone says so
    {Setting::MeshEnabled, "mesh_on", Kind::Bool, 1, nullptr, 0, 1},  // on: it only listens (M4, Q290)
    {Setting::MeshChannels, "mesh_channels", Kind::String, 0, "", 0, 480},  // checked by the Mesh Service; 7 private channels with long names fit
    {Setting::MeshSound, "mesh_sound", Kind::Bool, 0, nullptr, 0, 1},  // off: a channel can be busy (Q301)
    {Setting::MeshSend, "mesh_send", Kind::Bool, 0, nullptr, 0, 1},  // off: nothing transmits until the owner says so (Q316)
    {Setting::MeshKey, "mesh_key", Kind::String, 0, "", 0, 192},  // empty until the mesh first sends; checked by the Mesh Service
    {Setting::MeshPosition, "mesh_pos", Kind::Int, 0, nullptr, 0, 2},  // nowhere (Q307)
    {Setting::Bluetooth, "ble_on", Kind::Bool, 0, nullptr, 0, 1},  // off (Q322); src/platform/ble_link.cpp reads it before setup(), by Settings::key()
    {Setting::MeshRooms, "mesh_rooms", Kind::String, 0, "", 0, 400},  // 12 rooms and repeaters (Q341, Q463); checked by mesh_passwords.h
    {Setting::Volume, "volume", Kind::Int, 8, nullptr, 0, 10},  // 8: a beep as loud as before there was a Volume (volume.h)
    {Setting::MeshPathHash, "mesh_path_hash", Kind::Int, 0, nullptr, 0, 2},  // 1-byte hashes, upstream's default; set from the phone's app (Q490)
    {Setting::RegionConfirmedId, "region_conf", Kind::String, 0, "", 0, 8},  // empty: no Region but EU868 confirmed
};
static_assert(sizeof(kDefinitions) / sizeof(kDefinitions[0]) == static_cast<size_t>(Setting::Count),
              "every Setting needs a definition");
constexpr bool inEnumOrder() {
    for (size_t i = 0; i < static_cast<size_t>(Setting::Count); i++)
        if (kDefinitions[i].setting != static_cast<Setting>(i)) return false;
    return true;
}
static_assert(inEnumOrder(), "kDefinitions must be in the Setting enum's order: a row is out of place");

const Definition& def(Setting s) { return kDefinitions[static_cast<size_t>(s)]; }

bool inRange(Setting s, int32_t value) {
    const auto& d = def(s);
    return d.kind != Kind::String && value >= d.min && value <= d.max;
}

}  // namespace

Settings::Settings(KeyValueStore& store, EventBus& bus) : store_(store), bus_(bus) {}

const char* Settings::key(Setting s) { return def(s).key; }

void Settings::load() {
    for (size_t i = 0; i < values_.size(); i++) {
        auto s = static_cast<Setting>(i);
        const auto& d = def(s);
        auto& v = values_[i];
        if (d.kind == Kind::String) {
            v.str = d.defaultString;
            std::string stored;
            if (store_.getString(d.key, stored) && validString(s, stored)) v.str = stored;
        } else {
            v.i = d.defaultInt;
            int32_t stored;
            if (store_.getInt(d.key, stored) && inRange(s, stored)) v.i = stored;
        }
    }
    // Dim after must come before Screen off after: checked once both are in, not in enum order,
    // where dim was checked against an off not yet read (0). A pair out of order keeps Screen off
    // after if the default dim is below it; otherwise both go back to their defaults. The repair
    // is stored, so the next restart reads what Settings shows.
    auto& dim = values_[static_cast<size_t>(Setting::DimTimeoutS)].i;
    auto& off = values_[static_cast<size_t>(Setting::OffTimeoutS)].i;
    if (dim >= off) {
        dim = def(Setting::DimTimeoutS).defaultInt;
        if (dim >= off) off = def(Setting::OffTimeoutS).defaultInt;
        store_.putInt(key(Setting::DimTimeoutS), dim);
        store_.putInt(key(Setting::OffTimeoutS), off);
    }
}

int32_t Settings::getInt(Setting s) const { return values_[static_cast<size_t>(s)].i; }
bool Settings::getBool(Setting s) const { return getInt(s) != 0; }
const std::string& Settings::getString(Setting s) const { return values_[static_cast<size_t>(s)].str; }

bool Settings::validInt(Setting s, int32_t value) const {
    if (!inRange(s, value)) return false;
    if (s == Setting::DimTimeoutS) return value < getInt(Setting::OffTimeoutS);
    if (s == Setting::OffTimeoutS) return value > getInt(Setting::DimTimeoutS);
    return true;
}

bool Settings::canTransmit() const { return regionConfirmed() && regionActive(); }

bool Settings::regionConfirmed() const {
    const lora::RegionPlan* r = lora::findRegion(getString(Setting::Region));
    if (!r) return false;
    return r->legacy ? getBool(Setting::RegionConfirmed) : getString(Setting::RegionConfirmedId) == r->id;
}

bool Settings::confirmRegion(const std::string& id) {
    const lora::RegionPlan* r = lora::findRegion(id);
    if (!r) return false;
    setBool(Setting::RegionConfirmed, false);
    setString(Setting::RegionConfirmedId, r->legacy ? "" : r->id);
    setString(Setting::Region, r->id);
    if (r->legacy) setBool(Setting::RegionConfirmed, true);
    return true;
}

bool Settings::regionActive() const { return getString(Setting::Region) == lora::activeRegion().id; }

bool Settings::validString(Setting s, const std::string& value) const {
    const auto& d = def(s);
    if (d.kind != Kind::String) return false;
    if (value.size() < static_cast<size_t>(d.min) || value.size() > static_cast<size_t>(d.max)) return false;
    if (s == Setting::Region) return lora::findRegion(value) != nullptr;
    if (s == Setting::RegionConfirmedId) return value.empty() || lora::findRegion(value) != nullptr;
    uint32_t address;
    if (s == Setting::Dns1) return net::parseIpv4(value, address);
    if (s == Setting::Dns2) return value.empty() || net::parseIpv4(value, address);
    if (s == Setting::Ntp1) return net::validHost(value);
    if (s == Setting::Ntp2) return value.empty() || net::validHost(value);
    if (s == Setting::DebugToken) return value.empty() || debug::validToken(value);
    if (s == Setting::VpnConfig) {
        net::WgConfig config;
        return value.empty() || net::parseWgConf(value, config).empty();
    }
    return true;
}

bool Settings::setInt(Setting s, int32_t value) {
    if (def(s).kind == Kind::Bool) return false;
    if (!validInt(s, value)) return false;
    if (getInt(s) == value) return true;
    values_[static_cast<size_t>(s)].i = value;
    store_.putInt(key(s), value);
    changed(s);
    return true;
}

bool Settings::setBool(Setting s, bool value) {
    if (def(s).kind != Kind::Bool) return false;
    if (getBool(s) == value) return true;
    values_[static_cast<size_t>(s)].i = value ? 1 : 0;
    store_.putInt(key(s), value ? 1 : 0);
    changed(s);
    return true;
}

bool Settings::setString(Setting s, const std::string& value) {
    if (!validString(s, value)) return false;
    if (getString(s) == value) return true;
    values_[static_cast<size_t>(s)].str = value;
    store_.putString(key(s), value);
    changed(s);
    return true;
}

bool Settings::setStrings(std::initializer_list<std::pair<Setting, std::string>> values) {
    for (const auto& v : values)
        if (!validString(v.first, v.second)) return false;
    for (const auto& v : values) setString(v.first, v.second);
    return true;
}

int32_t Settings::maxLength(Setting s) { return def(s).kind == Kind::String ? def(s).max : 0; }

void Settings::changed(Setting s) {
    bus_.publish(Event::withText(EventType::SettingChanged, key(s), static_cast<int32_t>(s)));
}

}  // namespace roro
