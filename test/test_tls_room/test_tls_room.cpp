#include <unity.h>

#include "tls_room.h"

using namespace roro::net;

void setUp() {}
void tearDown() {}

void test_enough_of_both() {
    TEST_ASSERT_EQUAL_STRING("", tlsShortfall(80 * 1024, kTlsRecordBlock, 80 * 1024).c_str());
    TEST_ASSERT_EQUAL_STRING("", tlsShortfall(200000, 50000, 60 * 1024).c_str());
}

void test_too_little_free_is_said_first() {
    TEST_ASSERT_EQUAL_STRING("38 KB free, 70 needed", tlsShortfall(38 * 1024 + 900, 1000, 70 * 1024).c_str());
    TEST_ASSERT_EQUAL_STRING("79 KB free, 80 needed", tlsShortfall(80 * 1024 - 1, 50000, 80 * 1024).c_str());
}

void test_a_block_too_small() {
    TEST_ASSERT_EQUAL_STRING("the largest free block is 16 KB, 17 needed", tlsShortfall(90000, kTlsRecordBlock - 1, 60 * 1024).c_str());
    TEST_ASSERT_EQUAL_STRING("the largest free block is 0 KB, 17 needed", tlsShortfall(90000, 0, 60 * 1024).c_str());
}

void test_a_full_record_fits_the_block() {
    TEST_ASSERT_TRUE(kTlsRecordBlock >= 16749 + 64);  // the record's buffer, and room for the allocator's header
}

// SSH and SCP (75 KB, a session's 63 KB peak and some) beside IRC: IRC's next record is kept free too.
void test_beside_irc_needs_a_record_more() {
    constexpr size_t kSsh = 75 * 1024;
    TEST_ASSERT_EQUAL_UINT32(kSsh, needBesideIrc(kSsh, false));
    TEST_ASSERT_EQUAL_UINT32(kSsh + kTlsRecordBlock, needBesideIrc(kSsh, true));
}

void test_room_beside_irc_says_what_to_close() {
    constexpr size_t kSsh = 75 * 1024;
    TEST_ASSERT_EQUAL_STRING("", roomBesideIrc(kSsh, kSsh, false, "").c_str());
    TEST_ASSERT_EQUAL_STRING("", roomBesideIrc(kSsh + kTlsRecordBlock, kSsh, true, "").c_str());
    // Enough alone, not beside IRC: IRC is what to close.
    TEST_ASSERT_EQUAL_STRING("Not enough memory beside IRC (84 KB free, 92 needed): close IRC first",
                             roomBesideIrc(84 * 1024 + 500, kSsh, true, "close IRC").c_str());
    // Not enough even alone: what holds the memory now (memory::advice).
    TEST_ASSERT_EQUAL_STRING("Not enough memory (60 KB free, 92 needed): switch Bluetooth off",
                             roomBesideIrc(60 * 1024, kSsh, true, "switch Bluetooth off").c_str());
    TEST_ASSERT_EQUAL_STRING("Not enough memory (60 KB free, 75 needed): try again in a moment",
                             roomBesideIrc(60 * 1024, kSsh, false, "").c_str());
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_enough_of_both);
    RUN_TEST(test_too_little_free_is_said_first);
    RUN_TEST(test_a_block_too_small);
    RUN_TEST(test_a_full_record_fits_the_block);
    RUN_TEST(test_beside_irc_needs_a_record_more);
    RUN_TEST(test_room_beside_irc_says_what_to_close);
    return UNITY_END();
}
