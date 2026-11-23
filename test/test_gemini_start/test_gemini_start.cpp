#include <unity.h>

#include <string>
#include <vector>

#include "start_page.h"

using namespace roro::gemini;

void setUp() {}
void tearDown() {}

static std::vector<SavedPage> pages(int n, const char* host = "capsule.example") {
    std::vector<SavedPage> out;
    for (int i = 0; i < n; i++)
        out.push_back({std::string(kSavedRoot) + "/" + host + "/page-number-" + std::to_string(i) + ".gmi", 1700000000 + i});
    return out;
}

static size_t count(const std::string& text, const std::string& what) {
    size_t n = 0;
    for (size_t at = text.find(what); at != std::string::npos; at = text.find(what, at + 1)) n++;
    return n;
}

void test_everything_fits_in_a_large_room() {
    std::vector<SavedPage> saved = pages(3, "a.example");
    saved.push_back({std::string(kSavedRoot) + "/b.example/x.gmi", 1800000000});
    std::string doc = startPage("=> gemini://one.example/ One\n", true, saved, 0, 64 * 1024);
    TEST_ASSERT_EQUAL(1, count(doc, "gemini://one.example/"));
    TEST_ASSERT_EQUAL(4, count(doc, "=> file://"));
    TEST_ASSERT_TRUE(doc.find("### b.example") < doc.find("### a.example"));  // its page is the newest
    TEST_ASSERT_TRUE(doc.find("page-number-2") < doc.find("page-number-0"));  // newest first
    TEST_ASSERT_EQUAL(0, count(doc, "more"));
    TEST_ASSERT_TRUE(doc.find("## Start here") != std::string::npos);
}

// Beside Bluetooth the room is small: the page stays within it and says what it left out.
void test_a_small_room_is_kept_and_what_is_left_out_is_counted() {
    std::vector<SavedPage> saved = pages(150);
    size_t room = 4 * 1024;
    std::string doc = startPage("", true, saved, 50, room);
    TEST_ASSERT_TRUE(doc.size() <= room);
    size_t shown = count(doc, "=> file://");
    TEST_ASSERT_TRUE(shown > 10 && shown < 150);
    std::string more = "… and " + std::to_string(150 - shown + 50) + " more";
    TEST_ASSERT_TRUE(doc.find(more) != std::string::npos);
    TEST_ASSERT_TRUE(doc.find("## Start here") != std::string::npos);
}

void test_bookmarks_past_the_room_are_counted_too() {
    std::string bookmarks;
    for (int i = 0; i < 200; i++) bookmarks += "=> gemini://site" + std::to_string(i) + ".example/ A bookmark\n";
    std::vector<SavedPage> none;
    std::string doc = startPage(bookmarks, true, none, 0, 2048);
    TEST_ASSERT_TRUE(doc.size() <= 2048);
    size_t shown = count(doc, "=> gemini://site");
    TEST_ASSERT_TRUE(doc.find("… and " + std::to_string(200 - shown) + " more in /gemini/bookmarks.gmi") != std::string::npos);
}

void test_no_card_and_no_room_still_make_a_page() {
    std::vector<SavedPage> none;
    std::string doc = startPage("", false, none, 0, 0);
    TEST_ASSERT_TRUE(doc.find("No SD card") != std::string::npos);
    TEST_ASSERT_TRUE(doc.find("## Start here") != std::string::npos);
}

void test_the_list_read_is_sized_to_the_room() {
    TEST_ASSERT_EQUAL(kMaxSavedListed, savedToRead(64 * 1024));
    TEST_ASSERT_EQUAL(32, savedToRead(4 * 1024));
    TEST_ASSERT_EQUAL(0, savedToRead(100));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_everything_fits_in_a_large_room);
    RUN_TEST(test_a_small_room_is_kept_and_what_is_left_out_is_counted);
    RUN_TEST(test_bookmarks_past_the_room_are_counted_too);
    RUN_TEST(test_no_card_and_no_room_still_make_a_page);
    RUN_TEST(test_the_list_read_is_sized_to_the_room);
    return UNITY_END();
}
