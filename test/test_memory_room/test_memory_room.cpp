#include <unity.h>

#include "memory_room.h"

using namespace roro::memory;

void setUp() {}
void tearDown() {}

// ADR 0012: with Bluetooth on, it is what holds the memory, and it is what the user is told about.
void test_bluetooth_comes_first_and_says_it_takes_a_restart() {
    TEST_ASSERT_EQUAL_STRING("switch Bluetooth off (Settings > Network; it takes a restart)",
                             advice(Bluetooth | Irc | Gemini).c_str());
    TEST_ASSERT_EQUAL_STRING("Not enough memory (38 KB free, 60 needed): switch Bluetooth off (Settings > Network; it takes a restart)",
                             refusal("38 KB free, 60 needed", Bluetooth | Mesh, Irc).c_str());
}

void test_only_what_is_open_is_named() {
    TEST_ASSERT_EQUAL_STRING("close IRC", advice(Irc).c_str());
    TEST_ASSERT_EQUAL_STRING("close SSH or the Gemini page", advice(Gemini | Ssh).c_str());
    TEST_ASSERT_EQUAL_STRING("close SSH, IRC or the Gemini page", advice(Gemini | Ssh | Irc | Mesh).c_str());
}

void test_the_one_asking_is_never_told_to_close_itself() {
    TEST_ASSERT_EQUAL_STRING("close the mesh", advice(Irc | Mesh, Irc).c_str());
    TEST_ASSERT_EQUAL_STRING("", advice(Bluetooth, Bluetooth).c_str());
}

// The Player isn't closed but stopped: said apart, after what can be closed.
void test_the_player_is_stopped_not_closed() {
    TEST_ASSERT_EQUAL_STRING("stop the Player", advice(Player).c_str());
    TEST_ASSERT_EQUAL_STRING("close IRC, or stop the Player", advice(Irc | Player).c_str());
    TEST_ASSERT_EQUAL_STRING("switch Bluetooth off (Settings > Network; it takes a restart)", advice(Bluetooth | Player).c_str());
    TEST_ASSERT_EQUAL_STRING("close IRC", advice(Irc | Player, Player).c_str());
}

void test_with_nothing_open_it_says_to_wait() {
    TEST_ASSERT_EQUAL_STRING("", advice(0).c_str());
    TEST_ASSERT_EQUAL_STRING("Not enough memory (12 KB free, 55 needed): try again in a moment",
                             refusal("12 KB free, 55 needed", 0).c_str());
    TEST_ASSERT_EQUAL_STRING("Not enough memory: close IRC", refusal("", Irc).c_str());
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_bluetooth_comes_first_and_says_it_takes_a_restart);
    RUN_TEST(test_only_what_is_open_is_named);
    RUN_TEST(test_the_one_asking_is_never_told_to_close_itself);
    RUN_TEST(test_the_player_is_stopped_not_closed);
    RUN_TEST(test_with_nothing_open_it_says_to_wait);
    return UNITY_END();
}
