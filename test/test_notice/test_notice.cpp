#include <unity.h>

#include "notice.h"

using namespace roro;

void setUp() {}
void tearDown() {}

void test_shown_for_its_time_then_gone_once() {
    Notice n;
    n.say("Copied", 1000);
    TEST_ASSERT_TRUE(n.shown());
    TEST_ASSERT_FALSE(n.expired(1000 + Notice::kShownMs - 1));
    TEST_ASSERT_TRUE(n.expired(1000 + Notice::kShownMs));
    TEST_ASSERT_FALSE(n.shown());
    TEST_ASSERT_FALSE(n.expired(1000 + Notice::kShownMs + 1));  // once: no redraw at every pass after
    TEST_ASSERT_FALSE(n.expired(200000));
}

// A key handled after the pass read the time: its say() is later than the pass's nowMs.
void test_a_say_later_than_the_pass_is_not_old() {
    Notice n;
    n.say("Sorted by name", 5003);
    TEST_ASSERT_FALSE(n.expired(5000));
    TEST_ASSERT_TRUE(n.shown());
}

void test_a_new_say_starts_the_time_again() {
    Notice n;
    n.say("one", 0);
    n.say("two", 3000);
    TEST_ASSERT_FALSE(n.expired(Notice::kShownMs));
    TEST_ASSERT_EQUAL_STRING("two", n.text().c_str());
    TEST_ASSERT_TRUE(n.expired(3000 + Notice::kShownMs));
}

void test_across_the_clock_wrapping() {
    Notice n;
    n.say("x", 0xFFFFFF00u);
    TEST_ASSERT_FALSE(n.expired(0x00000010u));
    TEST_ASSERT_TRUE(n.expired(0xFFFFFF00u + Notice::kShownMs));
}

void test_cleared_is_not_expired() {
    Notice n(3000);
    n.say("x", 0);
    n.clear();
    TEST_ASSERT_FALSE(n.expired(10000));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_shown_for_its_time_then_gone_once);
    RUN_TEST(test_a_say_later_than_the_pass_is_not_old);
    RUN_TEST(test_a_new_say_starts_the_time_again);
    RUN_TEST(test_across_the_clock_wrapping);
    RUN_TEST(test_cleared_is_not_expired);
    return UNITY_END();
}
