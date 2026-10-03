#include <unity.h>

#include "network_list_view.h"

using namespace roro;

void setUp() {}
void tearDown() {}

static std::vector<ScanEntry> sample() {
    return {
        {"beta", "b", 6, -70, false, "WPA2"},
        {"alpha", "a", 11, -50, true, "open"},
        {"", "h", 1, -60, false, "WPA2"},   // hidden
        {"Gamma", "g", 6, -45, false, "WPA3"},
    };
}

static std::vector<std::string> names(const std::vector<ScanEntry>& e, const std::vector<int>& idx) {
    std::vector<std::string> out;
    for (int i : idx) out.push_back(e[i].ssid);
    return out;
}

void test_sort_by_signal_strongest_first() {
    auto e = sample();
    auto idx = orderNetworks(e, WifiSort::Signal, {});
    TEST_ASSERT_EQUAL(4, idx.size());
    TEST_ASSERT_EQUAL_STRING("Gamma", e[idx[0]].ssid.c_str());  // -45
    TEST_ASSERT_EQUAL_STRING("alpha", e[idx[1]].ssid.c_str());  // -50
    TEST_ASSERT_EQUAL_STRING("beta", e[idx[3]].ssid.c_str());   // -70
}

void test_sort_by_channel_then_signal() {
    auto e = sample();
    auto idx = orderNetworks(e, WifiSort::Channel, {});
    TEST_ASSERT_EQUAL(1, e[idx[0]].channel);   // channel 1 first
    TEST_ASSERT_EQUAL(6, e[idx[1]].channel);   // then channel 6...
    TEST_ASSERT_EQUAL_STRING("Gamma", e[idx[1]].ssid.c_str());  // -45 beats -70 on ch 6
    TEST_ASSERT_EQUAL(11, e[idx[3]].channel);
}

void test_sort_by_name_case_insensitive_hidden_last() {
    auto e = sample();
    auto idx = orderNetworks(e, WifiSort::Name, {});
    auto n = names(e, idx);
    TEST_ASSERT_EQUAL_STRING("alpha", n[0].c_str());
    TEST_ASSERT_EQUAL_STRING("beta", n[1].c_str());
    TEST_ASSERT_EQUAL_STRING("Gamma", n[2].c_str());
    TEST_ASSERT_EQUAL_STRING("", n[3].c_str());  // hidden last
}

void test_filter_open_only() {
    auto e = sample();
    auto idx = orderNetworks(e, WifiSort::Signal, {true, false, -100});
    TEST_ASSERT_EQUAL(1, idx.size());
    TEST_ASSERT_EQUAL_STRING("alpha", e[idx[0]].ssid.c_str());
}

void test_filter_hide_hidden_and_weak() {
    auto e = sample();
    NetworkFilter f;
    f.hideHidden = true;
    f.minRssi = -60;
    auto idx = orderNetworks(e, WifiSort::Signal, f);
    // keeps Gamma(-45), alpha(-50); drops beta(-70) and the hidden(-60 is not < -60, but hidden)
    for (int i : idx) TEST_ASSERT_FALSE(e[i].ssid.empty());
    TEST_ASSERT_EQUAL(2, idx.size());
}

void test_sort_cycles() {
    TEST_ASSERT_EQUAL(static_cast<int>(WifiSort::Channel), static_cast<int>(nextSort(WifiSort::Signal)));
    TEST_ASSERT_EQUAL(static_cast<int>(WifiSort::Name), static_cast<int>(nextSort(WifiSort::Channel)));
    TEST_ASSERT_EQUAL(static_cast<int>(WifiSort::Signal), static_cast<int>(nextSort(WifiSort::Name)));
    TEST_ASSERT_EQUAL_STRING("signal", sortName(WifiSort::Signal));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_sort_by_signal_strongest_first);
    RUN_TEST(test_sort_by_channel_then_signal);
    RUN_TEST(test_sort_by_name_case_insensitive_hidden_last);
    RUN_TEST(test_filter_open_only);
    RUN_TEST(test_filter_hide_hidden_and_weak);
    RUN_TEST(test_sort_cycles);
    return UNITY_END();
}
