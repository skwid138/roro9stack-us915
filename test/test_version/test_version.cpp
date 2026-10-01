#include <unity.h>
#include <cstring>

#include "version.h"

void setUp() {}
void tearDown() {}

void test_version_is_never_empty() {
    TEST_ASSERT_TRUE(std::strlen(roro::versionString()) > 0);
}

void test_product_name() {
    TEST_ASSERT_EQUAL_STRING("roro9stack", roro::kProductName);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_version_is_never_empty);
    RUN_TEST(test_product_name);
    return UNITY_END();
}
