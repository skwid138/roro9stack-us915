#include <unity.h>

#include <cmath>

#include "volume.h"

using namespace roro::sound;

void setUp() {}
void tearDown() {}

void test_silent_at_zero_and_below() {
    TEST_ASSERT_EQUAL(0, speakerVolume(0));
    TEST_ASSERT_EQUAL(0, speakerVolume(-3));
}

// Tones' channels at 145 of 255 (-10 dB): at the usual 8, the speaker's 114 gives a beep what 64 gave it at full.
void test_usual_level_keeps_a_beep_as_it_was() {
    TEST_ASSERT_EQUAL(8, kUsualVolume);
    TEST_ASSERT_EQUAL(114, speakerVolume(kUsualVolume));
}

void test_top_is_capped_below_distortion() {
    TEST_ASSERT_EQUAL(204, speakerVolume(kLoudest));
    TEST_ASSERT_EQUAL(204, speakerVolume(kLoudest + 5));
}

// Squared by the speaker: each step about 5 dB louder than the one before.
void test_steps_are_even_in_decibels() {
    for (int level = 2; level <= kLoudest; level++) {
        double db = 40 * std::log10(double(speakerVolume(level)) / speakerVolume(level - 1));
        TEST_ASSERT_TRUE_MESSAGE(std::fabs(db - 5.0) < 0.8, "a step is not about 5 dB");
    }
}

void test_stepped_stays_in_range() {
    TEST_ASSERT_EQUAL(0, stepped(0, -1));
    TEST_ASSERT_EQUAL(1, stepped(0, 1));
    TEST_ASSERT_EQUAL(5, stepped(6, -1));
    TEST_ASSERT_EQUAL(kLoudest, stepped(kLoudest, 1));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_silent_at_zero_and_below);
    RUN_TEST(test_usual_level_keeps_a_beep_as_it_was);
    RUN_TEST(test_top_is_capped_below_distortion);
    RUN_TEST(test_steps_are_even_in_decibels);
    RUN_TEST(test_stepped_stays_in_range);
    return UNITY_END();
}
