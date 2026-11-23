#include <unity.h>

#include <cstring>
#include <map>
#include <string>

#include "../memory_store.h"
#include "event_bus.h"
#include "settings.h"

using namespace roro;


void setUp() {}
void tearDown() {}

void test_defaults_when_store_is_empty() {
    MemoryStore store;
    EventBus bus;
    Settings s(store, bus);
    s.load();
    TEST_ASSERT_FALSE(s.getBool(Setting::SetupDone));
    TEST_ASSERT_EQUAL(60, s.getInt(Setting::Brightness));
    TEST_ASSERT_EQUAL(30, s.getInt(Setting::DimTimeoutS));
    TEST_ASSERT_EQUAL(60, s.getInt(Setting::OffTimeoutS));
    TEST_ASSERT_TRUE(s.getBool(Setting::Sound));
    TEST_ASSERT_TRUE(s.getBool(Setting::ProbeMacRaw));
    TEST_ASSERT_TRUE(s.getBool(Setting::WifiEnabled));
    TEST_ASSERT_TRUE(s.getBool(Setting::GnssEnabled));     // Q58: on by default
    TEST_ASSERT_FALSE(s.getBool(Setting::CoordinatesDms));  // Q64: decimal degrees
    TEST_ASSERT_EQUAL_INT32(7, s.getInt(Setting::LoraPreset));  // MeshCore, after the seven EU868 presets
    TEST_ASSERT_FALSE(s.setInt(Setting::LoraPreset, 8));
    TEST_ASSERT_EQUAL_STRING("EU868", s.getString(Setting::Region).c_str());
    TEST_ASSERT_EQUAL_STRING("CET-1CEST,M3.5.0,M10.5.0/3", s.getString(Setting::Timezone).c_str());
}

void test_set_persists_and_survives_reload() {
    MemoryStore store;
    EventBus bus;
    {
        Settings s(store, bus);
        s.load();
        TEST_ASSERT_TRUE(s.setInt(Setting::Brightness, 80));
        TEST_ASSERT_TRUE(s.setString(Setting::LongName, "Clément"));
    }
    Settings again(store, bus);
    again.load();
    TEST_ASSERT_EQUAL(80, again.getInt(Setting::Brightness));
    TEST_ASSERT_EQUAL_STRING("Clément", again.getString(Setting::LongName).c_str());
}

void test_out_of_range_values_are_rejected_and_not_stored() {
    MemoryStore store;
    EventBus bus;
    Settings s(store, bus);
    s.load();
    TEST_ASSERT_FALSE(s.setInt(Setting::Brightness, 5));  // would make the screen unreadable
    TEST_ASSERT_FALSE(s.setInt(Setting::Brightness, 101));
    TEST_ASSERT_EQUAL(60, s.getInt(Setting::Brightness));
    TEST_ASSERT_EQUAL(0, store.ints.count(Settings::key(Setting::Brightness)));
}

void test_corrupt_stored_value_falls_back_to_default() {
    MemoryStore store;
    EventBus bus;
    store.ints[Settings::key(Setting::Brightness)] = 9999;
    Settings s(store, bus);
    s.load();
    TEST_ASSERT_EQUAL(60, s.getInt(Setting::Brightness));
}

void test_dim_timeout_must_stay_below_off_timeout() {
    MemoryStore store;
    EventBus bus;
    Settings s(store, bus);
    s.load();
    TEST_ASSERT_FALSE(s.setInt(Setting::DimTimeoutS, 60));   // off is 60
    TEST_ASSERT_FALSE(s.setInt(Setting::OffTimeoutS, 30));   // dim is 30
    TEST_ASSERT_TRUE(s.setInt(Setting::OffTimeoutS, 120));
    TEST_ASSERT_TRUE(s.setInt(Setting::DimTimeoutS, 90));
}

void test_short_name_is_one_to_four_bytes() {
    MemoryStore store;
    EventBus bus;
    Settings s(store, bus);
    s.load();
    TEST_ASSERT_FALSE(s.setString(Setting::ShortName, ""));
    TEST_ASSERT_FALSE(s.setString(Setting::ShortName, "ROROX"));
    TEST_ASSERT_TRUE(s.setString(Setting::ShortName, "RORO"));
}

void test_long_name_is_limited_to_39_bytes() {
    MemoryStore store;
    EventBus bus;
    Settings s(store, bus);
    s.load();
    TEST_ASSERT_TRUE(s.setString(Setting::LongName, std::string(39, 'a')));
    TEST_ASSERT_FALSE(s.setString(Setting::LongName, std::string(40, 'a')));
    TEST_ASSERT_FALSE(s.setString(Setting::LongName, ""));
}

void test_only_known_regions_are_accepted() {
    MemoryStore store;
    EventBus bus;
    Settings s(store, bus);
    s.load();
    TEST_ASSERT_FALSE(s.setString(Setting::Region, "US915"));
    TEST_ASSERT_TRUE(s.setString(Setting::Region, "EU868"));
}

void test_type_mismatch_is_rejected() {
    MemoryStore store;
    EventBus bus;
    Settings s(store, bus);
    s.load();
    TEST_ASSERT_FALSE(s.setString(Setting::Brightness, "80"));
    TEST_ASSERT_FALSE(s.setInt(Setting::LongName, 3));
}

void test_change_publishes_setting_changed_once() {
    MemoryStore store;
    EventBus bus;
    Settings s(store, bus);
    s.load();
    int changes = 0;
    int32_t which = -1;
    bus.subscribe(EventType::SettingChanged, [&](const Event& e) {
        changes++;
        which = e.a;
    });

    s.setInt(Setting::Brightness, 70);
    s.setInt(Setting::Brightness, 70);  // same value: no event
    s.setInt(Setting::Brightness, 1);   // invalid: no event
    bus.dispatch();

    TEST_ASSERT_EQUAL(1, changes);
    TEST_ASSERT_EQUAL(static_cast<int32_t>(Setting::Brightness), which);
}

void test_transmit_requires_confirmed_region() {
    MemoryStore store;
    EventBus bus;
    Settings s(store, bus);
    s.load();
    TEST_ASSERT_FALSE(s.canTransmit());
    s.setBool(Setting::RegionConfirmed, true);
    TEST_ASSERT_TRUE(s.canTransmit());
}

void test_storage_keys_fit_nvs_limit() {
    for (int i = 0; i < static_cast<int>(Setting::Count); i++)
        TEST_ASSERT_TRUE(std::strlen(Settings::key(static_cast<Setting>(i))) <= 15);
}

// S1, Q108 to Q110: DNS and NTP servers, with public defaults.
void test_dns_and_ntp_defaults() {
    MemoryStore store;
    EventBus bus;
    Settings s(store, bus);
    s.load();
    TEST_ASSERT_EQUAL_STRING("9.9.9.9", s.getString(Setting::Dns1).c_str());
    TEST_ASSERT_EQUAL_STRING("1.1.1.1", s.getString(Setting::Dns2).c_str());
    TEST_ASSERT_FALSE(s.getBool(Setting::DnsAlways));
    TEST_ASSERT_EQUAL_STRING("pool.ntp.org", s.getString(Setting::Ntp1).c_str());
    TEST_ASSERT_EQUAL_STRING("time.cloudflare.com", s.getString(Setting::Ntp2).c_str());
}

void test_dns_and_ntp_are_checked() {
    MemoryStore store;
    EventBus bus;
    Settings s(store, bus);
    s.load();
    TEST_ASSERT_TRUE(s.setString(Setting::Dns1, "10.39.39.1"));
    TEST_ASSERT_FALSE(s.setString(Setting::Dns1, "dns.example"));  // an address, not a name
    TEST_ASSERT_FALSE(s.setString(Setting::Dns1, ""));             // the first one is required
    TEST_ASSERT_EQUAL_STRING("10.39.39.1", s.getString(Setting::Dns1).c_str());
    TEST_ASSERT_TRUE(s.setString(Setting::Dns2, ""));              // the second is optional
    TEST_ASSERT_FALSE(s.setString(Setting::Dns2, "1.1.1"));
    TEST_ASSERT_TRUE(s.setString(Setting::Ntp1, "10.39.39.1"));
    TEST_ASSERT_TRUE(s.setString(Setting::Ntp1, "0.be.pool.ntp.org"));
    TEST_ASSERT_FALSE(s.setString(Setting::Ntp1, "time server"));
    TEST_ASSERT_FALSE(s.setString(Setting::Ntp1, ""));
    TEST_ASSERT_TRUE(s.setString(Setting::Ntp2, ""));
}

// ADR 0010: off, and no token, until the owner switches the console on. A stored value that isn't
// valid counts as missing, so a damaged store can't switch it on or leave a weak token.
void test_the_debug_console_is_off_and_has_no_token_by_default() {
    MemoryStore store;
    EventBus bus;
    Settings s(store, bus);
    s.load();
    TEST_ASSERT_FALSE(s.getBool(Setting::DebugConsole));
    TEST_ASSERT_EQUAL_STRING("", s.getString(Setting::DebugToken).c_str());

    MemoryStore damaged;
    damaged.ints["debug_on"] = 7;            // not a bool
    damaged.strings["debug_token"] = "1234";  // too short
    Settings d(damaged, bus);
    d.load();
    TEST_ASSERT_FALSE(d.getBool(Setting::DebugConsole));
    TEST_ASSERT_EQUAL_STRING("", d.getString(Setting::DebugToken).c_str());
}

void test_a_debug_token_must_be_valid_or_empty() {
    MemoryStore store;
    EventBus bus;
    Settings s(store, bus);
    s.load();
    TEST_ASSERT_FALSE(s.setString(Setting::DebugToken, "1234"));
    TEST_ASSERT_FALSE(s.setString(Setting::DebugToken, "k7qf-3m2x-9wbd-ht4p-6rnc"));  // not tidied
    TEST_ASSERT_TRUE(s.setString(Setting::DebugToken, "K7QF3M2X9WBDHT4P6RNC"));
    TEST_ASSERT_TRUE(s.setBool(Setting::DebugConsole, true));
    Settings again(store, bus);
    again.load();
    TEST_ASSERT_TRUE(again.getBool(Setting::DebugConsole));
    TEST_ASSERT_EQUAL_STRING("K7QF3M2X9WBDHT4P6RNC", again.getString(Setting::DebugToken).c_str());
    TEST_ASSERT_TRUE(again.setString(Setting::DebugToken, ""));  // forgotten
}

// Both screen timeouts as Settings > Display stores them, read back after a restart. load() used to
// check Dim after against Screen off after before that one was read (0), so a stored dim never
// came back, and a stored 30 s off then failed against the defaulted dim.
static void restartsWith(int32_t dim, int32_t off) {
    MemoryStore store;
    EventBus bus;
    {
        Settings s(store, bus);
        s.load();
        TEST_ASSERT_TRUE(s.setInt(Setting::OffTimeoutS, 3600));  // above any dim, so any dim can go next
        TEST_ASSERT_TRUE(s.setInt(Setting::DimTimeoutS, dim));
        TEST_ASSERT_TRUE(s.setInt(Setting::OffTimeoutS, off));
    }
    Settings again(store, bus);
    again.load();
    TEST_ASSERT_EQUAL_INT32(dim, again.getInt(Setting::DimTimeoutS));
    TEST_ASSERT_EQUAL_INT32(off, again.getInt(Setting::OffTimeoutS));
}

void test_the_screen_timeouts_survive_a_restart() {
    restartsWith(15, 60);
    restartsWith(15, 30);
    restartsWith(120, 300);
    restartsWith(5, 10);  // `short`
    restartsWith(30, 60);
    restartsWith(599, 600);
    restartsWith(600, 3600);

    MemoryStore store;  // stored as numbers only, the way NVS hands them back
    store.ints["dim_s"] = 15;
    store.ints["off_s"] = 30;
    EventBus bus;
    Settings s(store, bus);
    s.load();
    TEST_ASSERT_EQUAL_INT32(15, s.getInt(Setting::DimTimeoutS));
    TEST_ASSERT_EQUAL_INT32(30, s.getInt(Setting::OffTimeoutS));
}

static void loadsAs(const int32_t* storedDim, const int32_t* storedOff, int32_t dim, int32_t off) {
    MemoryStore store;
    if (storedDim) store.ints["dim_s"] = *storedDim;
    if (storedOff) store.ints["off_s"] = *storedOff;
    EventBus bus;
    Settings s(store, bus);
    s.load();
    TEST_ASSERT_EQUAL_INT32(dim, s.getInt(Setting::DimTimeoutS));
    TEST_ASSERT_EQUAL_INT32(off, s.getInt(Setting::OffTimeoutS));
    // The repair is stored, so what Settings shows is what the next restart reads.
    Settings again(store, bus);
    again.load();
    TEST_ASSERT_EQUAL_INT32(dim, again.getInt(Setting::DimTimeoutS));
    TEST_ASSERT_EQUAL_INT32(off, again.getInt(Setting::OffTimeoutS));
}

// A stored pair whose dim isn't below its off: Screen off after is kept and Dim after goes back to
// 30 s, or both go back to 30 s / 60 s if 30 s isn't below it. The old load() left pairs like this:
// a dim lost at a restart, then a Screen off after chosen against the 30 s shown.
void test_a_stored_pair_out_of_order_keeps_screen_off_when_it_can() {
    const int32_t d5 = 5, d60 = 60, d120 = 120, d300 = 300, o10 = 10, o30 = 30, o60 = 60, o120 = 120, o3600 = 3600;
    loadsAs(&d60, &o30, 30, 60);      // 30 s is not below 30 s: both defaults
    loadsAs(&d120, &o60, 30, 60);     // off kept, dim back to 30 s
    loadsAs(&d120, &o120, 30, 120);   // off kept, dim back to 30 s
    loadsAs(&d300, &o30, 30, 60);
    loadsAs(&d120, nullptr, 30, 60);  // only a dim stored, not below the default off
    loadsAs(nullptr, &o10, 30, 60);   // only an off stored, not above the default dim
    loadsAs(&d5, nullptr, 5, 60);     // fine as a pair: kept
    loadsAs(nullptr, &o3600, 30, 3600);
    const int32_t bad = 9999;         // out of range: that one alone falls back, as before
    loadsAs(&bad, &o120, 30, 120);
    loadsAs(&d5, &bad, 5, 60);
}

// The console's `normal` (src/main.cpp) sets dim 30, off 60, dim 30: one at a time, each checked
// against the other's current value. That reaches 30 s / 60 s from every pair Settings allows.
void test_dim_30_off_60_dim_30_reaches_30_60_from_every_pair() {
    const int32_t dims[] = {5, 10, 15, 29, 30, 31, 59, 60, 120, 300, 599, 600};
    const int32_t offs[] = {10, 11, 30, 31, 60, 61, 120, 300, 600, 601, 1800, 3600};
    int checked = 0;
    for (int32_t dim : dims)
        for (int32_t off : offs) {
            if (dim >= off) continue;
            MemoryStore store;
            EventBus bus;
            Settings s(store, bus);
            s.load();
            TEST_ASSERT_TRUE(s.setInt(Setting::OffTimeoutS, 3600));
            TEST_ASSERT_TRUE(s.setInt(Setting::DimTimeoutS, dim));
            TEST_ASSERT_TRUE(s.setInt(Setting::OffTimeoutS, off));

            s.setInt(Setting::DimTimeoutS, 30);
            s.setInt(Setting::OffTimeoutS, 60);
            s.setInt(Setting::DimTimeoutS, 30);
            TEST_ASSERT_EQUAL_INT32(30, s.getInt(Setting::DimTimeoutS));
            TEST_ASSERT_EQUAL_INT32(60, s.getInt(Setting::OffTimeoutS));
            checked++;
        }
    TEST_ASSERT_EQUAL(91, checked);
}

// Values are stored under these keys, and kDefinitions is matched to the enum by position: a row
// moved or missing in one of the two lists would read another setting's stored value. Every key, in
// enum order; a new Setting adds its key here. src/platform/ble_link.cpp reads "ble_on" itself.
// Both or neither (review #7): a refused second server leaves the first as it was, and nothing is written.
void test_several_strings_are_set_together_or_not_at_all() {
    MemoryStore store;
    EventBus bus;
    Settings s(store, bus);
    s.load();
    TEST_ASSERT_FALSE(s.setStrings({{Setting::Dns1, "8.8.8.8"}, {Setting::Dns2, "not an address"}}));
    TEST_ASSERT_EQUAL_STRING("9.9.9.9", s.getString(Setting::Dns1).c_str());
    TEST_ASSERT_EQUAL_STRING("1.1.1.1", s.getString(Setting::Dns2).c_str());
    TEST_ASSERT_TRUE(s.setStrings({{Setting::Dns1, "8.8.8.8"}, {Setting::Dns2, "8.8.4.4"}}));
    TEST_ASSERT_EQUAL_STRING("8.8.8.8", s.getString(Setting::Dns1).c_str());
    TEST_ASSERT_EQUAL_STRING("8.8.4.4", s.getString(Setting::Dns2).c_str());
    Settings again(store, bus);
    again.load();
    TEST_ASSERT_EQUAL_STRING("8.8.4.4", again.getString(Setting::Dns2).c_str());
}

void test_a_strings_length_comes_from_the_table() {
    TEST_ASSERT_EQUAL(4, Settings::maxLength(Setting::ShortName));
    TEST_ASSERT_EQUAL(39, Settings::maxLength(Setting::LongName));
    TEST_ASSERT_EQUAL(0, Settings::maxLength(Setting::Brightness));  // not a string
}

void test_every_setting_keeps_its_storage_key() {
    const char* const keys[] = {
        "setup_done", "long_name", "short_name", "region", "region_ok", "timezone", "brightness",
        "dim_s", "off_s", "sound", "probe_mac_raw", "wifi_on", "gnss_on", "coord_dms", "lora_preset",
        "dns1", "dns2", "dns_always", "ntp1", "ntp2", "gnss_quiet", "check_updates", "debug_on",
        "debug_token", "help_told", "vpn_config", "vpn_auto", "ssh_hosts", "ssh_known", "ssh_key",
        "ssh_public", "ssh_font", "launcher_list", "theme", "theme_light", "auto_install", "mesh_on",
        "mesh_channels", "mesh_sound", "mesh_send", "mesh_key", "mesh_pos", "ble_on", "mesh_rooms",
    };
    TEST_ASSERT_EQUAL(static_cast<int>(Setting::Count), static_cast<int>(sizeof(keys) / sizeof(keys[0])));
    TEST_ASSERT_EQUAL_STRING("dim_s", Settings::key(Setting::DimTimeoutS));
    TEST_ASSERT_EQUAL_STRING("off_s", Settings::key(Setting::OffTimeoutS));
    TEST_ASSERT_EQUAL_STRING("debug_on", Settings::key(Setting::DebugConsole));
    TEST_ASSERT_EQUAL_STRING("debug_token", Settings::key(Setting::DebugToken));
    TEST_ASSERT_EQUAL_STRING("mesh_send", Settings::key(Setting::MeshSend));
    TEST_ASSERT_EQUAL_STRING("mesh_key", Settings::key(Setting::MeshKey));
    TEST_ASSERT_EQUAL_STRING("ble_on", Settings::key(Setting::Bluetooth));
    TEST_ASSERT_EQUAL_STRING("mesh_rooms", Settings::key(Setting::MeshRooms));
    for (int i = 0; i < static_cast<int>(Setting::Count); i++)
        TEST_ASSERT_EQUAL_STRING_MESSAGE(keys[i], Settings::key(static_cast<Setting>(i)), keys[i]);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_defaults_when_store_is_empty);
    RUN_TEST(test_set_persists_and_survives_reload);
    RUN_TEST(test_out_of_range_values_are_rejected_and_not_stored);
    RUN_TEST(test_corrupt_stored_value_falls_back_to_default);
    RUN_TEST(test_dim_timeout_must_stay_below_off_timeout);
    RUN_TEST(test_short_name_is_one_to_four_bytes);
    RUN_TEST(test_long_name_is_limited_to_39_bytes);
    RUN_TEST(test_only_known_regions_are_accepted);
    RUN_TEST(test_type_mismatch_is_rejected);
    RUN_TEST(test_change_publishes_setting_changed_once);
    RUN_TEST(test_transmit_requires_confirmed_region);
    RUN_TEST(test_storage_keys_fit_nvs_limit);
    RUN_TEST(test_dns_and_ntp_defaults);
    RUN_TEST(test_dns_and_ntp_are_checked);
    RUN_TEST(test_the_debug_console_is_off_and_has_no_token_by_default);
    RUN_TEST(test_a_debug_token_must_be_valid_or_empty);
    RUN_TEST(test_the_screen_timeouts_survive_a_restart);
    RUN_TEST(test_a_stored_pair_out_of_order_keeps_screen_off_when_it_can);
    RUN_TEST(test_dim_30_off_60_dim_30_reaches_30_60_from_every_pair);
    RUN_TEST(test_every_setting_keeps_its_storage_key);
    RUN_TEST(test_several_strings_are_set_together_or_not_at_all);
    RUN_TEST(test_a_strings_length_comes_from_the_table);
    return UNITY_END();
}
