#include <unity.h>

#include <set>

#include "play_queue.h"

using namespace roro::sound;

void setUp() {}
void tearDown() {}

static std::vector<std::string> five() { return {"a.mp3", "b.mp3", "c.flac", "d.wav", "e.mp3"}; }

void test_plays_on_from_the_chosen_one_and_stops_at_the_end() {
    PlayQueue q;
    q.set(five(), 3, false, false, 1);
    TEST_ASSERT_EQUAL_STRING("d.wav", q.current().c_str());
    TEST_ASSERT_EQUAL(4, q.place());
    TEST_ASSERT_TRUE(q.next());
    TEST_ASSERT_EQUAL_STRING("e.mp3", q.current().c_str());
    TEST_ASSERT_FALSE(q.next());  // the end: it stays on the last
    TEST_ASSERT_EQUAL_STRING("e.mp3", q.current().c_str());
}

void test_repeat_starts_again() {
    PlayQueue q;
    q.set(five(), 4, false, true, 1);
    TEST_ASSERT_TRUE(q.next());
    TEST_ASSERT_EQUAL_STRING("a.mp3", q.current().c_str());
    TEST_ASSERT_TRUE(q.previous());
    TEST_ASSERT_EQUAL_STRING("e.mp3", q.current().c_str());
}

void test_previous_at_the_first_without_repeat() {
    PlayQueue q;
    q.set(five(), 0, false, false, 1);
    TEST_ASSERT_FALSE(q.previous());
    TEST_ASSERT_EQUAL_STRING("a.mp3", q.current().c_str());
}

void test_shuffled_the_chosen_one_plays_first_and_every_one_once() {
    PlayQueue q;
    q.set(five(), 2, true, false, 12345);
    TEST_ASSERT_EQUAL_STRING("c.flac", q.current().c_str());
    TEST_ASSERT_EQUAL(1, q.place());
    std::set<std::string> seen{q.current()};
    while (q.next()) seen.insert(q.current());
    TEST_ASSERT_EQUAL(5, seen.size());
}

void test_shuffle_off_goes_on_in_name_order_from_the_one_playing() {
    PlayQueue q;
    q.set(five(), 0, true, false, 7);
    q.next();
    std::string playing = q.current();
    q.setShuffle(false, 0);
    TEST_ASSERT_EQUAL_STRING(playing.c_str(), q.current().c_str());
    int index = q.currentIndex();
    if (index < 4) {
        q.next();
        TEST_ASSERT_EQUAL(index + 1, q.currentIndex());
    }
}

void test_one_that_doesnt_play_is_dropped() {
    PlayQueue q;
    q.set(five(), 1, false, false, 1);
    TEST_ASSERT_TRUE(q.dropCurrent());
    TEST_ASSERT_EQUAL_STRING("c.flac", q.current().c_str());
    TEST_ASSERT_EQUAL(4, q.count());
    q.set({"only.mp3"}, 0, false, false, 1);
    TEST_ASSERT_FALSE(q.dropCurrent());
    TEST_ASSERT_TRUE(q.empty());
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_plays_on_from_the_chosen_one_and_stops_at_the_end);
    RUN_TEST(test_repeat_starts_again);
    RUN_TEST(test_previous_at_the_first_without_repeat);
    RUN_TEST(test_shuffled_the_chosen_one_plays_first_and_every_one_once);
    RUN_TEST(test_shuffle_off_goes_on_in_name_order_from_the_one_playing);
    RUN_TEST(test_one_that_doesnt_play_is_dropped);
    return UNITY_END();
}
