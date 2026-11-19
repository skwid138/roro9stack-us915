#include <unity.h>

#include <string>

#include "console_lines.h"

using namespace roro::debug;

void setUp() {}
void tearDown() {}

void test_the_lines_with_a_secret() {
    TEST_ASSERT_TRUE(carriesSecret("debug token ABCDEFGHIJKLMNOP"));
    TEST_ASSERT_TRUE(carriesSecret("mesh key import 0011aabb"));
    TEST_ASSERT_TRUE(carriesSecret("mesh login a1b2 hunter2"));
    TEST_ASSERT_TRUE(carriesSecret("mesh channel add priv\t00112233445566778899aabbccddeeff"));
    TEST_ASSERT_TRUE(carriesSecret("wifi add Home\tcorrect horse"));
}

void test_the_lines_without_one() {
    TEST_ASSERT_FALSE(carriesSecret("debug token new"));
    TEST_ASSERT_FALSE(carriesSecret("debug on"));
    TEST_ASSERT_FALSE(carriesSecret("mesh key export"));  // its reply is the secret: kept out of the ring elsewhere
    TEST_ASSERT_FALSE(carriesSecret("mesh login a1b2"));  // the password kept is used
    TEST_ASSERT_FALSE(carriesSecret("mesh channel add #open"));
    TEST_ASSERT_FALSE(carriesSecret("wifi add Home"));
    TEST_ASSERT_FALSE(carriesSecret("ls /"));
    TEST_ASSERT_FALSE(carriesSecret(""));
}

// runCommand trims the line before it reads it, so the test must too: " debug token X" sets the token.
void test_spaces_around_the_line_do_not_hide_a_secret() {
    TEST_ASSERT_TRUE(carriesSecret(" debug token ABCDEFGHIJKLMNOP"));
    TEST_ASSERT_TRUE(carriesSecret("\tmesh key import 0011"));
    TEST_ASSERT_TRUE(carriesSecret("  mesh login a1b2 pw  "));
    TEST_ASSERT_FALSE(carriesSecret(" debug token new "));
}

void test_the_secret_is_left_out_of_what_is_shown() {
    TEST_ASSERT_EQUAL_STRING("debug token ...", withoutSecret("debug token ABCDEFGHIJKLMNOP").c_str());
    TEST_ASSERT_EQUAL_STRING("mesh key import ...", withoutSecret(" mesh key import 0011aabb").c_str());
    TEST_ASSERT_EQUAL_STRING("mesh login a1b2 ...", withoutSecret("mesh login a1b2 hunter2").c_str());
    TEST_ASSERT_EQUAL_STRING("mesh channel add priv ...", withoutSecret("mesh channel add priv\t0011").c_str());
    TEST_ASSERT_EQUAL_STRING("wifi add Home ...", withoutSecret("wifi add Home\tcorrect horse").c_str());
    TEST_ASSERT_EQUAL_STRING("ls /", withoutSecret("ls /").c_str());
}

void test_hex_two_digits_a_byte() {
    uint8_t out[4];
    size_t n = 99;
    TEST_ASSERT_TRUE(parseHexBytes("00aBff10", out, sizeof out, n));
    TEST_ASSERT_EQUAL(4, n);
    TEST_ASSERT_EQUAL_HEX8(0x00, out[0]);
    TEST_ASSERT_EQUAL_HEX8(0xab, out[1]);
    TEST_ASSERT_EQUAL_HEX8(0xff, out[2]);
    TEST_ASSERT_EQUAL_HEX8(0x10, out[3]);
}

// `lora tx hello` used to send 00 00: a typo must not become a packet on the air.
void test_anything_else_is_refused() {
    uint8_t out[4];
    size_t n = 99;
    TEST_ASSERT_FALSE(parseHexBytes("hello", out, sizeof out, n));
    TEST_ASSERT_EQUAL(0, n);
    TEST_ASSERT_FALSE(parseHexBytes("abc", out, sizeof out, n));  // an odd digit
    TEST_ASSERT_FALSE(parseHexBytes("", out, sizeof out, n));
    TEST_ASSERT_FALSE(parseHexBytes("00 11", out, sizeof out, n));
    TEST_ASSERT_FALSE(parseHexBytes("0g", out, sizeof out, n));
    TEST_ASSERT_FALSE(parseHexBytes("0011223344", out, sizeof out, n));  // 5 bytes, 4 at most
    TEST_ASSERT_EQUAL(0, n);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_the_lines_with_a_secret);
    RUN_TEST(test_the_lines_without_one);
    RUN_TEST(test_spaces_around_the_line_do_not_hide_a_secret);
    RUN_TEST(test_the_secret_is_left_out_of_what_is_shown);
    RUN_TEST(test_hex_two_digits_a_byte);
    RUN_TEST(test_anything_else_is_refused);
    return UNITY_END();
}
