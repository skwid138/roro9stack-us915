#include <unity.h>

#include "../memory_store.h"
#include "saved_networks.h"

using namespace roro;

void setUp() {}
void tearDown() {}

void test_empty_store_has_no_networks() {
    MemoryStore store;
    SavedNetworks n(store);
    n.load();
    TEST_ASSERT_EQUAL(0, n.count());
}

void test_added_networks_survive_reload() {
    MemoryStore store;
    {
        SavedNetworks n(store);
        n.load();
        TEST_ASSERT_TRUE(n.add("home", "password1").empty());
        TEST_ASSERT_TRUE(n.add("cafe", "").empty());  // open network
    }
    SavedNetworks again(store);
    again.load();
    TEST_ASSERT_EQUAL(2, again.count());
    TEST_ASSERT_EQUAL_STRING("home", again.at(0).ssid.c_str());
    TEST_ASSERT_EQUAL_STRING("password1", again.at(0).password.c_str());
    TEST_ASSERT_EQUAL_STRING("", again.at(1).password.c_str());
}

void test_adding_an_existing_ssid_updates_its_password() {
    MemoryStore store;
    SavedNetworks n(store);
    n.load();
    n.add("home", "password1");
    n.add("home", "password2");
    TEST_ASSERT_EQUAL(1, n.count());
    TEST_ASSERT_EQUAL_STRING("password2", n.at(0).password.c_str());
}

void test_at_most_eight_networks() {
    MemoryStore store;
    SavedNetworks n(store);
    n.load();
    for (int i = 0; i < 8; i++) TEST_ASSERT_TRUE(n.add("net" + std::to_string(i), "").empty());
    TEST_ASSERT_FALSE(n.add("ninth", "").empty());
    TEST_ASSERT_EQUAL(8, n.count());
}

void test_forget_removes_and_persists() {
    MemoryStore store;
    SavedNetworks n(store);
    n.load();
    n.add("a", "");
    n.add("b", "");
    n.add("c", "");
    n.forget("b");
    SavedNetworks again(store);
    again.load();
    TEST_ASSERT_EQUAL(2, again.count());
    TEST_ASSERT_EQUAL_STRING("a", again.at(0).ssid.c_str());
    TEST_ASSERT_EQUAL_STRING("c", again.at(1).ssid.c_str());
}

void test_validation_follows_wifi_limits() {
    MemoryStore store;
    SavedNetworks n(store);
    n.load();
    TEST_ASSERT_FALSE(n.add("", "").empty());                    // SSID 1..32 bytes
    TEST_ASSERT_FALSE(n.add(std::string(33, 's'), "").empty());
    TEST_ASSERT_FALSE(n.add("home", "short").empty());           // WPA: 8..63, or empty for open
    TEST_ASSERT_FALSE(n.add("home", std::string(64, 'p')).empty());
    TEST_ASSERT_TRUE(n.add(std::string(32, 's'), std::string(63, 'p')).empty());
}

void test_hidden_flag_survives_reload() {
    MemoryStore store;
    {
        SavedNetworks n(store);
        n.load();
        n.add("secret", "password1", true);
    }
    SavedNetworks again(store);
    again.load();
    TEST_ASSERT_TRUE(again.at(0).hidden);
}

void test_find() {
    MemoryStore store;
    SavedNetworks n(store);
    n.load();
    n.add("home", "password1");
    TEST_ASSERT_NOT_NULL(n.find("home"));
    TEST_ASSERT_NULL(n.find("other"));
}

// S1, Q105: each Saved Network is Automatic (DHCP) or Fixed, and remembers which.
void test_new_network_is_automatic() {
    MemoryStore store;
    SavedNetworks nets(store);
    nets.add("home", "password1");
    TEST_ASSERT_FALSE(nets.find("home")->fixed);
}

void test_ip_setting_survives_reload() {
    MemoryStore store;
    SavedNetworks nets(store);
    nets.add("home", "password1");
    nets.add("bench", "");
    roro::net::FixedIp f;
    TEST_ASSERT_EQUAL_STRING("", roro::net::parseFixed("10.39.39.13/24 10.39.39.1", f).c_str());
    TEST_ASSERT_EQUAL_STRING("", nets.setIp("bench", &f).c_str());

    SavedNetworks again(store);
    again.load();
    TEST_ASSERT_FALSE(again.find("home")->fixed);
    TEST_ASSERT_TRUE(again.find("bench")->fixed);
    TEST_ASSERT_EQUAL_STRING("10.39.39.13/24 10.39.39.1", roro::net::formatFixed(again.find("bench")->ip).c_str());

    TEST_ASSERT_EQUAL_STRING("", again.setIp("bench", nullptr).c_str());  // back to Automatic
    SavedNetworks third(store);
    third.load();
    TEST_ASSERT_FALSE(third.find("bench")->fixed);
}

void test_ip_setting_is_checked() {
    MemoryStore store;
    SavedNetworks nets(store);
    nets.add("bench", "");
    roro::net::FixedIp bad{0x0A272700, 24, 0};  // 10.39.39.0: the network's own address
    TEST_ASSERT_EQUAL_STRING("10.39.39.0 is the network's own address", nets.setIp("bench", &bad).c_str());
    TEST_ASSERT_FALSE(nets.find("bench")->fixed);
    roro::net::FixedIp ok{0x0A27270D, 24, 0};
    TEST_ASSERT_EQUAL_STRING("Not a saved network", nets.setIp("nowhere", &ok).c_str());
}

// Forgetting a network moves the ones after it: each keeps its own setting.
void test_ip_setting_follows_its_network() {
    MemoryStore store;
    SavedNetworks nets(store);
    nets.add("a", "");
    nets.add("b", "");
    nets.add("c", "");
    roro::net::FixedIp f{0x0A27270D, 24, 0};
    nets.setIp("c", &f);
    nets.forget("a");
    SavedNetworks again(store);
    again.load();
    TEST_ASSERT_FALSE(again.find("b")->fixed);
    TEST_ASSERT_TRUE(again.find("c")->fixed);
    // And changing the password keeps it.
    again.add("c", "password2");
    TEST_ASSERT_TRUE(again.find("c")->fixed);
}

// A stored setting that no longer passes the checks falls back to Automatic.
void test_bad_stored_ip_setting_is_ignored() {
    MemoryStore store;
    SavedNetworks nets(store);
    nets.add("bench", "");
    store.strings["net0_ip"] = "10.39.39.13/99";
    SavedNetworks again(store);
    again.load();
    TEST_ASSERT_FALSE(again.find("bench")->fixed);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_empty_store_has_no_networks);
    RUN_TEST(test_added_networks_survive_reload);
    RUN_TEST(test_adding_an_existing_ssid_updates_its_password);
    RUN_TEST(test_at_most_eight_networks);
    RUN_TEST(test_forget_removes_and_persists);
    RUN_TEST(test_validation_follows_wifi_limits);
    RUN_TEST(test_hidden_flag_survives_reload);
    RUN_TEST(test_find);
    RUN_TEST(test_new_network_is_automatic);
    RUN_TEST(test_ip_setting_survives_reload);
    RUN_TEST(test_ip_setting_is_checked);
    RUN_TEST(test_ip_setting_follows_its_network);
    RUN_TEST(test_bad_stored_ip_setting_is_ignored);
    return UNITY_END();
}
