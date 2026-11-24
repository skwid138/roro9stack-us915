#include <unity.h>

#include "player_room.h"

using namespace roro::sound;

void setUp() {}
void tearDown() {}

static SoundInfo flac(uint32_t block, int channels, int bits) {
    SoundInfo i;
    i.format = Format::Flac;
    i.maxBlockSize = block;
    i.channels = uint8_t(channels);
    i.bits = uint8_t(bits);
    return i;
}

// WAV holds only the buffers and the task; MP3 adds its decoder; FLAC its block, twice, by the file's size.
void test_what_each_format_holds() {
    SoundInfo wav;
    wav.format = Format::Wav;
    SoundInfo mp3;
    mp3.format = Format::Mp3;
    const size_t common = 16384 + 16384 + 6144;
    TEST_ASSERT_EQUAL(common + 4608, playerBytes(wav));
    TEST_ASSERT_EQUAL(common + 23 * 1024 + 4608, playerBytes(mp3));
    // 4096 stereo 16-bit: 32 KB of 32-bit samples and 16 KB of output
    TEST_ASSERT_EQUAL(common + 32768 + 16384 + 1024, playerBytes(flac(4096, 2, 16)));
    TEST_ASSERT_EQUAL(32768, largestPiece(flac(4096, 2, 16)));
    TEST_ASSERT_EQUAL(23 * 1024, largestPiece(mp3));
}

void test_refusals_give_the_counts() {
    SoundInfo f = flac(4096, 2, 16);
    TEST_ASSERT_EQUAL_STRING("", playerShortfall(200 * 1024, 100 * 1024, f, 10 * 1024).c_str());
    TEST_ASSERT_EQUAL_STRING("80 KB free, 97 needed", playerShortfall(80 * 1024, 40 * 1024, f, 10 * 1024).c_str());
    TEST_ASSERT_EQUAL_STRING("the largest free block is 20 KB, 32 needed", playerShortfall(200 * 1024, 20 * 1024, f, 10 * 1024).c_str());
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_what_each_format_holds);
    RUN_TEST(test_refusals_give_the_counts);
    return UNITY_END();
}
