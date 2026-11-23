#include <unity.h>

#include <string>
#include <vector>

#include "file_names.h"
#include "in_use.h"

using namespace roro::files;

void setUp() {}
void tearDown() {}

static bool has(const std::vector<std::string>& v, const std::string& s) {
    for (const auto& x : v)
        if (x == s) return true;
    return false;
}

void test_held_while_written_then_not() {
    InUse u;
    {
        InUse::Hold h = u.hold("/gnss/track.gpx");
        TEST_ASSERT_TRUE(h);
        TEST_ASSERT_TRUE(has(u.under("/gnss/track.gpx", false), "/gnss/track.gpx"));
        TEST_ASSERT_FALSE(whyReadOnly("/gnss/track.gpx", u.under("/gnss/track.gpx", false)).empty());
    }
    TEST_ASSERT_TRUE(u.under("/gnss/track.gpx", false).empty());  // released with its Hold
}

void test_a_folder_holds_what_is_inside() {
    InUse u;
    InUse::Hold h = u.hold("/updates/a.ota.part");
    TEST_ASSERT_TRUE(has(u.under("/updates", true), "/updates/a.ota.part"));
    TEST_ASSERT_TRUE(u.under("/notes", true).empty());
    TEST_ASSERT_TRUE(u.under("/updates/b.ota", false).empty());  // another file in the same folder
    TEST_ASSERT_FALSE(whyReadOnly("/updates", u.under("/updates", true)).empty());  // a folder can't go with it
}

void test_a_rule_for_files_that_come_and_go() {
    InUse u;
    u.addRule([](const std::string& path, bool folder) {
        std::vector<std::string> v;
        if (folder && isInside(path, "/irc")) v.push_back(joinPath(path, "2026-11-23.log"));
        return v;
    });
    TEST_ASSERT_TRUE(has(u.under("/irc/libera/#roro", true), "/irc/libera/#roro/2026-11-23.log"));
    TEST_ASSERT_TRUE(u.under("/notes", true).empty());
}

void test_a_hold_moves_and_releases_once() {
    InUse u;
    InUse::Hold a = u.hold("/x");
    InUse::Hold b = std::move(a);
    TEST_ASSERT_FALSE(a);
    TEST_ASSERT_TRUE(b);
    a.release();  // nothing: it gave its file away
    TEST_ASSERT_FALSE(u.under("/x", false).empty());
    b = u.hold("/y");  // the old one goes as the new one comes
    TEST_ASSERT_TRUE(u.under("/x", false).empty());
    TEST_ASSERT_FALSE(u.under("/y", false).empty());
}

void test_the_same_file_held_twice() {
    InUse u;
    InUse::Hold a = u.hold("/x"), b = u.hold("/x");
    a.release();
    TEST_ASSERT_FALSE(u.under("/x", false).empty());  // still held by the other
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_held_while_written_then_not);
    RUN_TEST(test_a_folder_holds_what_is_inside);
    RUN_TEST(test_a_rule_for_files_that_come_and_go);
    RUN_TEST(test_a_hold_moves_and_releases_once);
    RUN_TEST(test_the_same_file_held_twice);
    return UNITY_END();
}
