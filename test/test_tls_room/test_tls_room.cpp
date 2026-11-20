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

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_enough_of_both);
    RUN_TEST(test_too_little_free_is_said_first);
    RUN_TEST(test_a_block_too_small);
    RUN_TEST(test_a_full_record_fits_the_block);
    return UNITY_END();
}
