#include <unity.h>

#include <initializer_list>

#include "storage_mode.h"

using namespace roro::storage;

void setUp() {}
void tearDown() {}

static Layer of(View v, bool question = false, bool reading = false, bool working = false) {
    return layerOf(Mode{v, question, reading, working});
}

void test_the_list_and_a_name() {
    TEST_ASSERT_EQUAL((int)Layer::Browse, (int)of(View::Browse));
    TEST_ASSERT_EQUAL((int)Layer::Name, (int)of(View::Name));
}

void test_whole_screens_come_first() {
    for (View v : {View::NoMemory, View::Share, View::Maintenance, View::Editor, View::Viewer}) {
        Layer l = of(v, true, true, true);  // whatever else is going on underneath
        TEST_ASSERT_NOT_EQUAL((int)Layer::Question, (int)l);
        TEST_ASSERT_NOT_EQUAL((int)Layer::Reading, (int)l);
        TEST_ASSERT_NOT_EQUAL((int)Layer::Working, (int)l);
    }
    TEST_ASSERT_EQUAL((int)Layer::Editor, (int)of(View::Editor, true));
}

void test_a_question_is_over_the_list_and_the_details() {
    TEST_ASSERT_EQUAL((int)Layer::Question, (int)of(View::Browse, true, false, true));
    TEST_ASSERT_EQUAL((int)Layer::Question, (int)of(View::Details, true));
    TEST_ASSERT_EQUAL((int)Layer::Question, (int)of(View::Name, true));
}

// The details count a folder while shown: the count is theirs, not a Working screen of its own.
void test_details_over_their_own_count() {
    TEST_ASSERT_EQUAL((int)Layer::Details, (int)of(View::Details, false, false, true));
}

// Reading isn't Working: Back can't stop a listing, and the help mustn't say it does (review #4).
void test_reading_is_not_working() {
    TEST_ASSERT_EQUAL((int)Layer::Reading, (int)of(View::Browse, false, true, false));
    TEST_ASSERT_EQUAL((int)Layer::Reading, (int)of(View::Browse, false, true, true));
    TEST_ASSERT_EQUAL((int)Layer::Working, (int)of(View::Browse, false, false, true));
    TEST_ASSERT_EQUAL((int)Layer::Working, (int)of(View::Name, false, false, true));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_the_list_and_a_name);
    RUN_TEST(test_whole_screens_come_first);
    RUN_TEST(test_a_question_is_over_the_list_and_the_details);
    RUN_TEST(test_details_over_their_own_count);
    RUN_TEST(test_reading_is_not_working);
    return UNITY_END();
}
