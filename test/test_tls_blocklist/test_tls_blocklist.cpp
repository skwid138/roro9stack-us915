#include <unity.h>

#include "tls_blocklist.h"

using namespace roro::net;

void setUp() {}
void tearDown() {}

void test_the_listed_hosts_are_blocked() {
    TEST_ASSERT_TRUE(tlsBlocked("eridu.eu.org"));
    TEST_ASSERT_TRUE(tlsBlocked("jeffrey.cam"));
    TEST_ASSERT_TRUE(tlsBlocked("koremoon.duckdns.org"));
}

void test_any_case_and_a_trailing_dot() {
    TEST_ASSERT_TRUE(tlsBlocked("Jeffrey.CAM"));
    TEST_ASSERT_TRUE(tlsBlocked("eridu.eu.org."));
}

void test_other_hosts_are_not() {
    TEST_ASSERT_FALSE(tlsBlocked(""));
    TEST_ASSERT_FALSE(tlsBlocked("."));
    TEST_ASSERT_FALSE(tlsBlocked("geminiprotocol.net"));
    TEST_ASSERT_FALSE(tlsBlocked("sub.jeffrey.cam"));      // not its subdomains
    TEST_ASSERT_FALSE(tlsBlocked("jeffrey.cam.example"));  // nor a longer name
    TEST_ASSERT_FALSE(tlsBlocked("duckdns.org"));
    TEST_ASSERT_FALSE(tlsBlocked("eridu.eu.org.."));
}

void test_the_reason_names_the_host() {
    TEST_ASSERT_EQUAL_STRING("jeffrey.cam is blocked: it sends its TLS handshake in pieces this device can't put together", tlsBlockedReason("jeffrey.cam").c_str());
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_the_listed_hosts_are_blocked);
    RUN_TEST(test_any_case_and_a_trailing_dot);
    RUN_TEST(test_other_hosts_are_not);
    RUN_TEST(test_the_reason_names_the_host);
    return UNITY_END();
}
