#include <unity.h>

#include "cleanup_plan.h"

using namespace roro;

void setUp() {}
void tearDown() {}

static const int kToday = 20728;  // 2026-10-02

static std::vector<StoredFile> files() {
    return {
        {"/irc/libera/#roro/2026-10-01.log", 1000},   // 1 day old
        {"/irc/libera/#roro/2026-08-01.log", 2000},   // 62 days
        {"/irc/libera/#roro/2025-09-01.log", 4000},   // 396 days
        {"/irc/libera/#roro/undated.log", 8000},
    };
}

void test_age_cutoffs_select_strictly_older_files() {
    auto plan = CleanupPlan::make(files(), CleanupAge::OneMonth, kToday);
    TEST_ASSERT_EQUAL(2, plan.paths.size());
    TEST_ASSERT_EQUAL(6000, plan.bytes);
}

void test_a_year_keeps_everything_younger() {
    auto plan = CleanupPlan::make(files(), CleanupAge::OneYear, kToday);
    TEST_ASSERT_EQUAL(1, plan.paths.size());
    TEST_ASSERT_EQUAL_STRING("/irc/libera/#roro/2025-09-01.log", plan.paths[0].c_str());
}

void test_undated_files_only_go_with_everything() {
    auto plan = CleanupPlan::make(files(), CleanupAge::Everything, kToday);
    TEST_ASSERT_EQUAL(4, plan.paths.size());
    TEST_ASSERT_EQUAL(15000, plan.bytes);
}

void test_nothing_to_delete_is_an_empty_plan() {
    auto plan = CleanupPlan::make({{"/irc/a/b/2026-10-02.log", 10}}, CleanupAge::OneMonth, kToday);
    TEST_ASSERT_TRUE(plan.paths.empty());
    TEST_ASSERT_EQUAL(0, plan.bytes);
}

void test_notes_are_never_selected() {
    auto plan = CleanupPlan::make({{"/notes/2020-01-01.log", 10}}, CleanupAge::Everything, kToday);
    TEST_ASSERT_TRUE(plan.paths.empty());
}

// A file being written right now (a Track or Capture being recorded, today's IRC Log) is left
// alone, and counted, so the page can say so (Q130).
void test_files_being_written_are_kept() {
    std::vector<StoredFile> tracks = {
        {"/gnss/tracks/20261001-071500.gpx", 100},
        {"/gnss/tracks/20261002-081500.gpx", 200},  // being recorded
    };
    auto live = [](const std::string& path) { return path == "/gnss/tracks/20261002-081500.gpx"; };
    auto plan = CleanupPlan::make(tracks, CleanupAge::Everything, kToday, live);
    TEST_ASSERT_EQUAL(1, plan.paths.size());
    TEST_ASSERT_EQUAL_STRING("/gnss/tracks/20261001-071500.gpx", plan.paths[0].c_str());
    TEST_ASSERT_EQUAL(100, plan.bytes);
    TEST_ASSERT_EQUAL(1, plan.inUse);
}

void test_todays_irc_log_is_kept_while_irc_runs() {
    auto live = [](const std::string& path) { return path == "/irc/libera/#roro/2026-10-01.log"; };
    auto plan = CleanupPlan::make(files(), CleanupAge::Everything, kToday, live);
    TEST_ASSERT_EQUAL(3, plan.paths.size());
    TEST_ASSERT_EQUAL(14000, plan.bytes);
    TEST_ASSERT_EQUAL(1, plan.inUse);
    for (auto& p : plan.paths) TEST_ASSERT_TRUE(p != "/irc/libera/#roro/2026-10-01.log");
}

// Only what the age would select is counted as kept: a young file in use isn't news.
void test_a_file_in_use_the_age_leaves_alone_is_not_counted() {
    auto live = [](const std::string& path) { return path == "/irc/libera/#roro/2026-10-01.log"; };
    auto plan = CleanupPlan::make(files(), CleanupAge::OneMonth, kToday, live);
    TEST_ASSERT_EQUAL(2, plan.paths.size());
    TEST_ASSERT_EQUAL(0, plan.inUse);
}

void test_without_a_rule_nothing_is_in_use() {
    auto plan = CleanupPlan::make(files(), CleanupAge::Everything, kToday);
    TEST_ASSERT_EQUAL(4, plan.paths.size());
    TEST_ASSERT_EQUAL(0, plan.inUse);
}

// At Delete: what the question named, less what started being written while it was up. A file
// the question said is kept stays kept, even if its recording stopped meanwhile.
void test_at_delete_only_what_was_confirmed_and_is_still_free() {
    std::vector<StoredFile> tracks = {
        {"/gnss/tracks/20261001-071500.gpx", 100},
        {"/gnss/tracks/20261002-081500.gpx", 200},  // being recorded when asked
        {"/gnss/tracks/20261003-091500.gpx", 300},
    };
    auto asked = CleanupPlan::make(tracks, CleanupAge::Everything, kToday,
                                   [](const std::string& path) { return path == "/gnss/tracks/20261002-081500.gpx"; });
    // Meanwhile that recording stopped and another started.
    auto now = [](const std::string& path) { return path == "/gnss/tracks/20261003-091500.gpx"; };
    auto paths = asked.stillFree(now);
    TEST_ASSERT_EQUAL(1, paths.size());
    TEST_ASSERT_EQUAL_STRING("/gnss/tracks/20261001-071500.gpx", paths[0].c_str());

    TEST_ASSERT_EQUAL(2, asked.stillFree(nullptr).size());
    TEST_ASSERT_TRUE(asked.stillFree([](const std::string&) { return true; }).empty());
}

void test_categories_cover_logs_and_captures_but_not_notes() {
    bool notes = false;
    for (auto& c : kCleanupCategories) notes |= std::string(c.folder) == "/notes";
    TEST_ASSERT_FALSE(notes);
    TEST_ASSERT_TRUE(sizeof(kCleanupCategories) / sizeof(kCleanupCategories[0]) >= 3);
}

void test_size_formatting() {
    TEST_ASSERT_EQUAL_STRING("512 B", formatBytes(512).c_str());
    TEST_ASSERT_EQUAL_STRING("1.5 KB", formatBytes(1536).c_str());
    TEST_ASSERT_EQUAL_STRING("340 MB", formatBytes(340ull * 1024 * 1024).c_str());
    TEST_ASSERT_EQUAL_STRING("2.1 GB", formatBytes(2254857830ull).c_str());
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_age_cutoffs_select_strictly_older_files);
    RUN_TEST(test_a_year_keeps_everything_younger);
    RUN_TEST(test_undated_files_only_go_with_everything);
    RUN_TEST(test_nothing_to_delete_is_an_empty_plan);
    RUN_TEST(test_notes_are_never_selected);
    RUN_TEST(test_files_being_written_are_kept);
    RUN_TEST(test_todays_irc_log_is_kept_while_irc_runs);
    RUN_TEST(test_a_file_in_use_the_age_leaves_alone_is_not_counted);
    RUN_TEST(test_without_a_rule_nothing_is_in_use);
    RUN_TEST(test_at_delete_only_what_was_confirmed_and_is_still_free);
    RUN_TEST(test_categories_cover_logs_and_captures_but_not_notes);
    RUN_TEST(test_size_formatting);
    return UNITY_END();
}
