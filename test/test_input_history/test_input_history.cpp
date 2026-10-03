#include <unity.h>

#include "input_history.h"

using namespace roro;

void setUp() {}
void tearDown() {}

void test_up_brings_back_previous_lines_newest_first() {
    InputHistory h(10);
    h.add("one");
    h.add("two");
    std::string line;
    TEST_ASSERT_TRUE(h.up("", line));
    TEST_ASSERT_EQUAL_STRING("two", line.c_str());
    TEST_ASSERT_TRUE(h.up("two", line));
    TEST_ASSERT_EQUAL_STRING("one", line.c_str());
    TEST_ASSERT_FALSE(h.up("one", line));  // nothing older
}

void test_down_returns_to_the_draft_being_typed() {
    InputHistory h(10);
    h.add("one");
    std::string line;
    h.up("half typed", line);
    TEST_ASSERT_TRUE(h.down(line));
    TEST_ASSERT_EQUAL_STRING("half typed", line.c_str());
    TEST_ASSERT_FALSE(h.down(line));  // already at the draft
}

void test_adding_resets_browsing_and_skips_repeats_and_empty_lines() {
    InputHistory h(10);
    h.add("same");
    h.add("same");
    h.add("");
    std::string line;
    h.up("", line);
    TEST_ASSERT_FALSE(h.up(line, line));  // only one entry kept
    h.add("next");
    TEST_ASSERT_TRUE(h.up("", line));
    TEST_ASSERT_EQUAL_STRING("next", line.c_str());
}

void test_keeps_only_the_most_recent_lines() {
    InputHistory h(2);
    h.add("a");
    h.add("b");
    h.add("c");
    std::string line;
    h.up("", line);
    h.up(line, line);
    TEST_ASSERT_EQUAL_STRING("b", line.c_str());
    TEST_ASSERT_FALSE(h.up(line, line));
}

void test_empty_history_does_nothing() {
    InputHistory h(5);
    std::string line = "draft";
    TEST_ASSERT_FALSE(h.up("draft", line));
    TEST_ASSERT_FALSE(h.down(line));
    TEST_ASSERT_EQUAL_STRING("draft", line.c_str());
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_up_brings_back_previous_lines_newest_first);
    RUN_TEST(test_down_returns_to_the_draft_being_typed);
    RUN_TEST(test_adding_resets_browsing_and_skips_repeats_and_empty_lines);
    RUN_TEST(test_keeps_only_the_most_recent_lines);
    RUN_TEST(test_empty_history_does_nothing);
    return UNITY_END();
}
