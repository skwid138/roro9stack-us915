#include <unity.h>

#include "../memory_store.h"
#include "event_bus.h"
#include "region_plan.h"
#include "settings_menu.h"

using namespace roro;

struct Fixture {
    MemoryStore store;
    EventBus bus;
    Settings settings{store, bus};
    SettingsMenu menu{settings};
    Fixture() { settings.load(); }
    // Opens the group the row is in: the index is into that group.
    int row(SettingsMenu::Row r) {
        int i = -1;
        return menu.reveal(r, i) ? i : -1;
    }
};

void setUp() { roro::lora::selectRegion("EU868"); }
void tearDown() { roro::lora::selectRegion("EU868"); }

void test_every_row_has_a_label() {
    Fixture f;
    TEST_ASSERT_TRUE(f.menu.count() > 0);
    for (int i = 0; i < f.menu.count(); i++) TEST_ASSERT_FALSE(f.menu.label(i).empty());
}

void test_the_groups_are_listed_first() {
    Fixture f;
    TEST_ASSERT_FALSE(f.menu.inGroup());
    TEST_ASSERT_EQUAL(5, f.menu.count());
    for (int i = 0; i < f.menu.count(); i++)
        TEST_ASSERT_EQUAL(static_cast<int>(SettingsMenu::Kind::Group), static_cast<int>(f.menu.kind(i)));
    TEST_ASSERT_EQUAL_STRING("This device", f.menu.label(0).c_str());
    TEST_ASSERT_EQUAL_STRING("Display", f.menu.label(1).c_str());
    TEST_ASSERT_FALSE(f.menu.close());  // nothing to close: Back leaves Settings
}

void test_a_group_opens_and_closes() {
    Fixture f;
    TEST_ASSERT_TRUE(f.menu.open(1));
    TEST_ASSERT_TRUE(f.menu.inGroup());
    TEST_ASSERT_EQUAL_STRING("Display", f.menu.title().c_str());
    TEST_ASSERT_EQUAL(6, f.menu.count());
    TEST_ASSERT_EQUAL_STRING("Brightness", f.menu.label(0).c_str());
    TEST_ASSERT_EQUAL_STRING("Launcher", f.menu.label(5).c_str());
    TEST_ASSERT_FALSE(f.menu.open(0));  // a row of a group isn't a group
    TEST_ASSERT_TRUE(f.menu.close());
    TEST_ASSERT_EQUAL(1, f.menu.groupIndex());  // where the selection goes back to
    TEST_ASSERT_EQUAL(5, f.menu.count());
    TEST_ASSERT_FALSE(f.menu.open(5));
}

void test_every_setting_is_in_one_group() {
    Fixture f;
    int total = 0;
    for (int g = 0; g < 5; g++) {
        TEST_ASSERT_TRUE(f.menu.open(g));
        TEST_ASSERT_TRUE(f.menu.count() > 0 && f.menu.count() <= 8);  // a title and 8 rows fit the screen
        for (int i = 0; i < f.menu.count(); i++) {
            TEST_ASSERT_FALSE(f.menu.label(i).empty());
            TEST_ASSERT_NOT_EQUAL(static_cast<int>(SettingsMenu::Kind::Group), static_cast<int>(f.menu.kind(i)));
        }
        total += f.menu.count();
        f.menu.close();
    }
    TEST_ASSERT_EQUAL(26, total);
    int i = -1;
    TEST_ASSERT_TRUE(f.menu.reveal(SettingsMenu::Row::Vpn, i));
    TEST_ASSERT_EQUAL_STRING("Network", f.menu.title().c_str());
    TEST_ASSERT_EQUAL_STRING("VPN", f.menu.label(i).c_str());
    TEST_ASSERT_TRUE(f.menu.reveal(SettingsMenu::Row::Bluetooth, i));  // M6, Q322: off by default
    TEST_ASSERT_EQUAL_STRING("Network", f.menu.title().c_str());
    TEST_ASSERT_EQUAL_STRING("Off", f.menu.value(i).c_str());
    TEST_ASSERT_FALSE(f.menu.reveal(SettingsMenu::Row::GroupDisplay, i));
}

void test_values_are_human_readable() {
    Fixture f;
    TEST_ASSERT_EQUAL_STRING("60%", f.menu.value(f.row(SettingsMenu::Row::Brightness)).c_str());
    TEST_ASSERT_EQUAL_STRING("30 s", f.menu.value(f.row(SettingsMenu::Row::DimTimeout)).c_str());
    TEST_ASSERT_EQUAL_STRING("1 min", f.menu.value(f.row(SettingsMenu::Row::OffTimeout)).c_str());
    TEST_ASSERT_EQUAL_STRING("On", f.menu.value(f.row(SettingsMenu::Row::Sound)).c_str());
    TEST_ASSERT_EQUAL_STRING("Brussels", f.menu.value(f.row(SettingsMenu::Row::Timezone)).c_str());
    TEST_ASSERT_EQUAL_STRING("Raw", f.menu.value(f.row(SettingsMenu::Row::ProbeMacs)).c_str());
}

void test_toggle_rows_flip_on_select() {
    Fixture f;
    int sound = f.row(SettingsMenu::Row::Sound);
    TEST_ASSERT_EQUAL(static_cast<int>(SettingsMenu::Kind::Toggle), static_cast<int>(f.menu.kind(sound)));
    f.menu.toggle(sound);
    TEST_ASSERT_FALSE(f.settings.getBool(Setting::Sound));
}

void test_the_theme_and_its_side() {
    Fixture f;
    int theme = f.row(SettingsMenu::Row::Theme), side = f.row(SettingsMenu::Row::ThemeLight);
    TEST_ASSERT_EQUAL_STRING("roro9stack", f.menu.value(theme).c_str());
    TEST_ASSERT_EQUAL(7, static_cast<int>(f.menu.choices(theme).size()));
    TEST_ASSERT_EQUAL(0, f.menu.currentChoice(theme));
    TEST_ASSERT_EQUAL_STRING("", f.menu.choose(theme, 2).c_str());
    TEST_ASSERT_EQUAL_INT32(2, f.settings.getInt(Setting::Theme));
    TEST_ASSERT_EQUAL_STRING("Dracula", f.menu.value(theme).c_str());
    TEST_ASSERT_EQUAL_STRING("Dark", f.menu.value(side).c_str());
    f.menu.toggle(side);
    TEST_ASSERT_TRUE(f.settings.getBool(Setting::ThemeLight));
    TEST_ASSERT_EQUAL_STRING("Light", f.menu.value(side).c_str());
}

void test_the_launcher_is_a_grid_or_a_list() {
    Fixture f;
    int launcher = f.row(SettingsMenu::Row::Launcher);
    TEST_ASSERT_EQUAL_STRING("Grid", f.menu.value(launcher).c_str());
    f.menu.toggle(launcher);
    TEST_ASSERT_TRUE(f.settings.getBool(Setting::LauncherList));
    TEST_ASSERT_EQUAL_STRING("List", f.menu.value(launcher).c_str());
}

void test_choice_rows_list_options_and_mark_the_current_one() {
    Fixture f;
    int tz = f.row(SettingsMenu::Row::Timezone);
    TEST_ASSERT_EQUAL(static_cast<int>(SettingsMenu::Kind::Choice), static_cast<int>(f.menu.kind(tz)));
    auto options = f.menu.choices(tz);
    TEST_ASSERT_TRUE(options.size() >= 3);
    TEST_ASSERT_EQUAL_STRING("Brussels", options[f.menu.currentChoice(tz)].c_str());
}

void test_choosing_applies_the_setting() {
    Fixture f;
    int tz = f.row(SettingsMenu::Row::Timezone);
    auto options = f.menu.choices(tz);
    int utc = -1;
    for (size_t i = 0; i < options.size(); i++)
        if (options[i] == "UTC") utc = static_cast<int>(i);
    TEST_ASSERT_TRUE(f.menu.choose(tz, utc).empty());
    TEST_ASSERT_EQUAL_STRING("UTC0", f.settings.getString(Setting::Timezone).c_str());
}

void test_choice_that_breaks_a_rule_is_refused_with_a_reason() {
    Fixture f;
    int dim = f.row(SettingsMenu::Row::DimTimeout);
    auto options = f.menu.choices(dim);
    int fiveMinutes = -1;
    for (size_t i = 0; i < options.size(); i++)
        if (options[i] == "5 min") fiveMinutes = static_cast<int>(i);
    TEST_ASSERT_TRUE(fiveMinutes >= 0);
    std::string error = f.menu.choose(dim, fiveMinutes);  // screen off is 1 min
    TEST_ASSERT_FALSE(error.empty());
    TEST_ASSERT_EQUAL(30, f.settings.getInt(Setting::DimTimeoutS));
}

void test_brightness_steps_with_left_right_within_bounds() {
    Fixture f;
    int b = f.row(SettingsMenu::Row::Brightness);
    TEST_ASSERT_EQUAL(static_cast<int>(SettingsMenu::Kind::Slider), static_cast<int>(f.menu.kind(b)));
    f.menu.adjust(b, +1);
    TEST_ASSERT_EQUAL(70, f.settings.getInt(Setting::Brightness));
    for (int i = 0; i < 10; i++) f.menu.adjust(b, -1);
    TEST_ASSERT_EQUAL(10, f.settings.getInt(Setting::Brightness));
}

// The Volume, beside Sound & LED: a step at a time, 0 (Muted) to 10.
void test_volume_steps_and_says_muted() {
    Fixture f;
    int v = f.row(SettingsMenu::Row::Volume);
    TEST_ASSERT_EQUAL(f.row(SettingsMenu::Row::Sound) + 1, v);
    TEST_ASSERT_EQUAL(static_cast<int>(SettingsMenu::Kind::Slider), static_cast<int>(f.menu.kind(v)));
    TEST_ASSERT_EQUAL_STRING("8/10", f.menu.value(v).c_str());
    for (int i = 0; i < 12; i++) f.menu.adjust(v, +1);
    TEST_ASSERT_EQUAL(10, f.settings.getInt(Setting::Volume));
    for (int i = 0; i < 12; i++) f.menu.adjust(v, -1);
    TEST_ASSERT_EQUAL(0, f.settings.getInt(Setting::Volume));
    TEST_ASSERT_EQUAL_STRING("Muted", f.menu.value(v).c_str());
}

void test_wifi_is_a_page() {
    Fixture f;
    int wifi = f.row(SettingsMenu::Row::Wifi);
    TEST_ASSERT_TRUE(wifi >= 0);
    TEST_ASSERT_EQUAL(static_cast<int>(SettingsMenu::Kind::Page), static_cast<int>(f.menu.kind(wifi)));
    TEST_ASSERT_EQUAL_STRING("On", f.menu.value(wifi).c_str());
}

void test_the_debug_console_is_a_page_that_says_off() {
    Fixture f;
    int row = f.row(SettingsMenu::Row::DebugConsole);
    TEST_ASSERT_TRUE(row >= 0);
    TEST_ASSERT_EQUAL(static_cast<int>(SettingsMenu::Kind::Page), static_cast<int>(f.menu.kind(row)));
    TEST_ASSERT_EQUAL_STRING("Debug Console", f.menu.label(row).c_str());
    TEST_ASSERT_EQUAL_STRING("Off", f.menu.value(row).c_str());  // Q189
    f.settings.setBool(Setting::DebugConsole, true);
    TEST_ASSERT_EQUAL_STRING("On", f.menu.value(row).c_str());
}

void test_the_name_is_a_text_row_with_its_byte_limit() {
    Fixture f;
    int name = f.row(SettingsMenu::Row::LongName);
    TEST_ASSERT_EQUAL_STRING("Name", f.menu.label(name).c_str());
    TEST_ASSERT_EQUAL(static_cast<int>(SettingsMenu::Kind::Text), static_cast<int>(f.menu.kind(name)));
    TEST_ASSERT_EQUAL(39, f.menu.maxBytes(name));
    TEST_ASSERT_FALSE(f.menu.setText(name, std::string(40, 'x')).empty());
    TEST_ASSERT_TRUE(f.menu.setText(name, "roro9").empty());
    TEST_ASSERT_EQUAL_STRING("roro9", f.menu.value(name).c_str());
}

// Issue #20: the GNSS receiver raises the LoRa radio's noise floor by 8 dB while it runs. Pausing
// it while the radio listens is offered, and off unless chosen (GNSS on by default: M2, Q58).
void test_pause_gnss_for_lora_is_off_by_default() {
    Fixture f;
    int quiet = f.row(SettingsMenu::Row::GnssQuiet);
    TEST_ASSERT_EQUAL_STRING("Pause GNSS for LoRa", f.menu.label(quiet).c_str());
    TEST_ASSERT_EQUAL_STRING("Off", f.menu.value(quiet).c_str());
    f.menu.toggle(quiet);
    TEST_ASSERT_TRUE(f.settings.getBool(Setting::GnssQuietForLora));
    TEST_ASSERT_EQUAL_STRING("On", f.menu.value(quiet).c_str());
    TEST_ASSERT_TRUE(f.settings.getBool(Setting::GnssEnabled));  // the GNSS switch itself is untouched
}

// R1, Q165: the device looks for a newer release once a day. It installs nothing by itself, so it
// is on unless switched off.
void test_installing_updates_by_itself_is_off_by_default() {
    Fixture f;
    int row = f.row(SettingsMenu::Row::InstallUpdates);
    TEST_ASSERT_EQUAL_STRING("Install updates", f.menu.label(row).c_str());
    TEST_ASSERT_EQUAL_STRING("When asked", f.menu.value(row).c_str());
    f.menu.toggle(row);
    TEST_ASSERT_TRUE(f.settings.getBool(Setting::InstallUpdates));
    TEST_ASSERT_EQUAL_STRING("By itself", f.menu.value(row).c_str());
}

void test_check_for_updates_is_on_by_default() {
    Fixture f;
    int row = f.row(SettingsMenu::Row::CheckUpdates);
    TEST_ASSERT_EQUAL_STRING("Check for updates", f.menu.label(row).c_str());
    TEST_ASSERT_EQUAL_STRING("Daily", f.menu.value(row).c_str());
    f.menu.toggle(row);
    TEST_ASSERT_FALSE(f.settings.getBool(Setting::CheckUpdates));
    TEST_ASSERT_EQUAL_STRING("Off", f.menu.value(row).c_str());
}

void test_gnss_and_coordinate_rows_toggle() {
    Fixture f;
    int gnss = f.row(SettingsMenu::Row::Gnss), coords = f.row(SettingsMenu::Row::Coordinates);
    TEST_ASSERT_EQUAL_STRING("On", f.menu.value(gnss).c_str());
    TEST_ASSERT_EQUAL_STRING("Decimal", f.menu.value(coords).c_str());
    f.menu.toggle(gnss);
    f.menu.toggle(coords);
    TEST_ASSERT_FALSE(f.settings.getBool(Setting::GnssEnabled));
    TEST_ASSERT_TRUE(f.settings.getBool(Setting::CoordinatesDms));
    TEST_ASSERT_EQUAL_STRING("Off", f.menu.value(gnss).c_str());
    TEST_ASSERT_EQUAL_STRING("Deg min sec", f.menu.value(coords).c_str());
}

void test_mesh_rows() {  // M4 Q290, Q301; M5 Q316, Q307, Q317
    Fixture f;
    int mesh = f.row(SettingsMenu::Row::Mesh), sound = f.row(SettingsMenu::Row::MeshSound),
        position = f.row(SettingsMenu::Row::MeshPosition);
    TEST_ASSERT_EQUAL_STRING("Mesh", f.menu.label(mesh).c_str());
    TEST_ASSERT_EQUAL_STRING("Listening", f.menu.value(mesh).c_str());  // on, and sending nothing, by default
    TEST_ASSERT_EQUAL_STRING("Silent", f.menu.value(sound).c_str());    // shown, not heard
    TEST_ASSERT_EQUAL_STRING("Not sent", f.menu.value(position).c_str());
    TEST_ASSERT_EQUAL_size_t(3, f.menu.choices(mesh).size());

    f.settings.setBool(Setting::RegionConfirmed, false);
    TEST_ASSERT_EQUAL_STRING("Confirm the Region first: nothing transmits before", f.menu.choose(mesh, 2).c_str());
    TEST_ASSERT_FALSE(f.settings.getBool(Setting::MeshSend));
    f.settings.setBool(Setting::RegionConfirmed, true);
    TEST_ASSERT_EQUAL_STRING("", f.menu.choose(mesh, 2).c_str());
    TEST_ASSERT_TRUE(f.settings.getBool(Setting::MeshEnabled));
    TEST_ASSERT_TRUE(f.settings.getBool(Setting::MeshSend));
    TEST_ASSERT_EQUAL_STRING("Sending", f.menu.value(mesh).c_str());
    f.menu.choose(mesh, 0);
    TEST_ASSERT_FALSE(f.settings.getBool(Setting::MeshEnabled));
    TEST_ASSERT_FALSE(f.settings.getBool(Setting::MeshSend));
    TEST_ASSERT_EQUAL_STRING("Off", f.menu.value(mesh).c_str());

    f.menu.choose(position, 2);
    TEST_ASSERT_EQUAL_INT(2, f.settings.getInt(Setting::MeshPosition));
    TEST_ASSERT_EQUAL_STRING("Rounded, ~1 km", f.menu.value(position).c_str());
    f.menu.toggle(sound);
    TEST_ASSERT_TRUE(f.settings.getBool(Setting::MeshSound));
}

// The Region row offers EU868 then US915. One chosen since start-up is kept and confirmed, but the radio takes it at
// the next start: until then Sending is refused, and says why.
void test_region_row_and_a_region_chosen_since_start_up() {
    Fixture f;
    int region = f.row(SettingsMenu::Row::Region);
    TEST_ASSERT_EQUAL_size_t(2, f.menu.choices(region).size());
    TEST_ASSERT_TRUE(f.menu.choices(region)[0].find("EU868") == 0);
    TEST_ASSERT_TRUE(f.menu.choices(region)[1].find("US915") == 0);
    TEST_ASSERT_EQUAL_STRING("", f.menu.choose(region, 1).c_str());
    TEST_ASSERT_EQUAL_STRING("US915", f.settings.getString(Setting::Region).c_str());
    TEST_ASSERT_TRUE(f.settings.regionConfirmed());
    TEST_ASSERT_FALSE(f.settings.getBool(Setting::RegionConfirmed));
    int mesh = f.row(SettingsMenu::Row::Mesh);
    TEST_ASSERT_EQUAL_STRING("Restart to use the new Region: nothing transmits before", f.menu.choose(mesh, 2).c_str());
    TEST_ASSERT_FALSE(f.settings.getBool(Setting::MeshSend));
    roro::lora::selectRegion(f.settings.getString(Setting::Region));  // what the next start does
    TEST_ASSERT_EQUAL_STRING("", f.menu.choose(mesh, 2).c_str());
    TEST_ASSERT_TRUE(f.settings.getBool(Setting::MeshSend));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_every_row_has_a_label);
    RUN_TEST(test_the_groups_are_listed_first);
    RUN_TEST(test_a_group_opens_and_closes);
    RUN_TEST(test_every_setting_is_in_one_group);
    RUN_TEST(test_values_are_human_readable);
    RUN_TEST(test_toggle_rows_flip_on_select);
    RUN_TEST(test_the_launcher_is_a_grid_or_a_list);
    RUN_TEST(test_the_theme_and_its_side);
    RUN_TEST(test_choice_rows_list_options_and_mark_the_current_one);
    RUN_TEST(test_choosing_applies_the_setting);
    RUN_TEST(test_choice_that_breaks_a_rule_is_refused_with_a_reason);
    RUN_TEST(test_brightness_steps_with_left_right_within_bounds);
    RUN_TEST(test_wifi_is_a_page);
    RUN_TEST(test_the_name_is_a_text_row_with_its_byte_limit);
    RUN_TEST(test_pause_gnss_for_lora_is_off_by_default);
    RUN_TEST(test_check_for_updates_is_on_by_default);
    RUN_TEST(test_installing_updates_by_itself_is_off_by_default);
    RUN_TEST(test_gnss_and_coordinate_rows_toggle);
    RUN_TEST(test_mesh_rows);
    RUN_TEST(test_region_row_and_a_region_chosen_since_start_up);
    RUN_TEST(test_volume_steps_and_says_muted);
    RUN_TEST(test_the_debug_console_is_a_page_that_says_off);
    return UNITY_END();
}
