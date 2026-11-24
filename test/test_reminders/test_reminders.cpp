#include <unity.h>

#include <cstdlib>
#include <cstring>
#include <ctime>

#include "reminder_book.h"

using namespace roro::reminders;

void setUp() {
    setenv("TZ", "CET-1CEST,M3.5.0,M10.5.0/3", 1);  // Brussels
    tzset();
}
void tearDown() {}

static Reminder at(const char* name, int64_t when, Repeat repeat = Repeat::Once) {
    Reminder r;
    r.name = name;
    r.at = when;
    r.repeat = repeat;
    return r;
}

void test_local_time_both_ways() {
    int64_t t = fromLocal(2026, 11, 25, 14, 30);
    int y, mo, d, h, mi;
    toLocal(t, y, mo, d, h, mi);
    TEST_ASSERT_EQUAL(2026, y);
    TEST_ASSERT_EQUAL(11, mo);
    TEST_ASSERT_EQUAL(25, d);
    TEST_ASSERT_EQUAL(14, h);
    TEST_ASSERT_EQUAL(30, mi);
    TEST_ASSERT_EQUAL(1795613400, t);  // 13:30 UTC in winter
}

void test_the_file_both_ways() {
    ReminderBook b;
    Reminder r = at("Dentist", fromLocal(2026, 11, 25, 14, 30));
    r.description = "Bring the | card";
    b.add(r);
    b.add(at("Pills", fromLocal(2026, 11, 26, 8, 0), Repeat::Daily));
    std::string text = b.toText();
    TEST_ASSERT_EQUAL_STRING("# Reminders\n- 2026-11-25 14:30 once | Dentist | Bring the / card\n- 2026-11-26 08:00 daily | Pills | \n",
                             text.c_str());
    ReminderBook back;
    TEST_ASSERT_EQUAL(0, back.fromText(text));
    TEST_ASSERT_EQUAL(2, back.all().size());
    TEST_ASSERT_EQUAL_STRING("Bring the / card", back.all()[0].description.c_str());
    TEST_ASSERT_TRUE(back.all()[1].repeat == Repeat::Daily);
    TEST_ASSERT_EQUAL(fromLocal(2026, 11, 26, 8, 0), back.all()[1].at);
}

void test_lines_it_cannot_read_are_kept_at_the_end() {
    ReminderBook b;
    size_t skipped = b.fromText("# Reminders\nrubbish\n- 2026-13-01 10:00 once | Bad month |\r\n- 2026-11-01 10:00 once |  |\n"
                                "x 2026-11-20 08:00 once | Call the bank\n");
    TEST_ASSERT_EQUAL(3, skipped);
    TEST_ASSERT_EQUAL(1, b.all().size());
    TEST_ASSERT_TRUE(b.all()[0].done);
    TEST_ASSERT_EQUAL_STRING("", b.all()[0].description.c_str());
    TEST_ASSERT_EQUAL(3, b.unread().size());
    TEST_ASSERT_EQUAL_STRING("- 2026-13-01 10:00 once | Bad month |", b.unread()[1].c_str());  // as it was, the CR aside
    TEST_ASSERT_EQUAL_STRING("# Reminders\nx 2026-11-20 08:00 once | Call the bank | \n# Not read:\nrubbish\n"
                             "- 2026-13-01 10:00 once | Bad month |\n- 2026-11-01 10:00 once |  |\n",
                             b.toText().c_str());
}

void test_a_bad_line_survives_read_save_read() {
    ReminderBook b;
    b.fromText("- 2026-11-25 14:30 once | Dentist |\n  tomorrow: the bins!\n- 2026-11-26 08:00 daily | Pills |\n");
    std::string saved = b.toText();
    ReminderBook again;
    TEST_ASSERT_EQUAL(1, again.fromText(saved));  // "# Not read:" is a comment, nothing more
    TEST_ASSERT_EQUAL(2, again.all().size());
    TEST_ASSERT_EQUAL_STRING("  tomorrow: the bins!", again.unread()[0].c_str());
    TEST_ASSERT_EQUAL_STRING(saved.c_str(), again.toText().c_str());  // unchanged, however often it's saved
    again.add(at("Call the bank", fromLocal(2026, 11, 27, 9, 0)));
    TEST_ASSERT_EQUAL_STRING("# Reminders\n- 2026-11-25 14:30 once | Dentist | \n- 2026-11-26 08:00 daily | Pills | \n"
                             "- 2026-11-27 09:00 once | Call the bank | \n# Not read:\n  tomorrow: the bins!\n",
                             again.toText().c_str());
}

void test_a_line_kept_is_read_once_it_can_be() {
    ReminderBook b;
    TEST_ASSERT_EQUAL(1, b.fromText("# Reminders\n- 2026-11-25 14:30 once | Dentist |\n# Not read:\n- 2026-11-26 08:00 daily | Pills |\n"
                                    "rubbish\n"));
    TEST_ASSERT_EQUAL(2, b.all().size());
    TEST_ASSERT_EQUAL_STRING("Pills", b.all()[1].name.c_str());
    TEST_ASSERT_EQUAL_STRING("rubbish", b.unread()[0].c_str());

    // Over a hundred: kept as well, not read.
    std::string text;
    for (size_t i = 0; i <= ReminderBook::kMost; i++) text += "- 2026-11-25 14:30 once | r" + std::to_string(i) + " |\n";
    TEST_ASSERT_EQUAL(1, b.fromText(text));
    TEST_ASSERT_EQUAL(ReminderBook::kMost, b.all().size());
    TEST_ASSERT_EQUAL_STRING("- 2026-11-25 14:30 once | r100 |", b.unread()[0].c_str());
}

static const char* kFile = "# Reminders\n- 2026-11-25 14:30 once | Dentist | Bring the card\n- 2026-11-26 08:00 daily | Pills | \n"
                           "x 2026-11-20 08:00 once | Call the bank | \n";

void test_an_add_while_loading_survives_the_load() {
    ReminderBook b;  // at start: empty, the file on its way
    b.loading();
    TEST_ASSERT_TRUE(b.isLoading());
    uint32_t id = b.add(at("Bins", fromLocal(2026, 11, 25, 19, 0)));
    TEST_ASSERT_TRUE(b.changedWhileLoading());
    b.fromText(kFile);
    TEST_ASSERT_FALSE(b.isLoading());
    TEST_ASSERT_FALSE(b.changedWhileLoading());
    TEST_ASSERT_EQUAL(4, b.all().size());
    TEST_ASSERT_NOT_NULL(b.find(id));  // its id kept: the App may hold it
    TEST_ASSERT_EQUAL_STRING("Bins", b.find(id)->name.c_str());
    TEST_ASSERT_NOT_NULL(strstr(b.toText().c_str(), "- 2026-11-25 19:00 once | Bins | \n"));

    // A load after it is a plain read again: nothing made again.
    b.fromText(kFile);
    TEST_ASSERT_EQUAL(3, b.all().size());
}

void test_changes_while_loading_are_made_again_on_what_is_read() {
    ReminderBook b;
    b.fromText(kFile);
    uint32_t dentist = b.all()[0].id, pills = b.all()[1].id;
    b.loading();  // a card back, say
    Reminder moved = *b.find(dentist);
    moved.at = fromLocal(2026, 11, 25, 16, 0);
    TEST_ASSERT_TRUE(b.update(moved));
    TEST_ASSERT_TRUE(b.remove(pills));
    TEST_ASSERT_EQUAL(1, b.clearDone());
    b.loading();  // a second load meanwhile: the same changes, still kept
    b.fromText(std::string(kFile) + "- 2026-12-01 10:00 once | Made on a computer |\n");
    TEST_ASSERT_EQUAL(2, b.all().size());
    TEST_ASSERT_EQUAL(dentist, b.all()[0].id);
    TEST_ASSERT_EQUAL(fromLocal(2026, 11, 25, 16, 0), b.all()[0].at);
    TEST_ASSERT_EQUAL_STRING("Made on a computer", b.all()[1].name.c_str());
}

void test_a_change_to_one_the_file_no_longer_has_is_kept() {
    ReminderBook b;
    b.fromText(kFile);
    uint32_t dentist = b.all()[0].id;
    b.loading();
    Reminder r = *b.find(dentist);
    r.description = "And the letter";
    b.update(r);
    b.fromText("- 2026-12-01 10:00 once | Another card |\n");  // another card went in
    TEST_ASSERT_EQUAL(2, b.all().size());
    TEST_ASSERT_EQUAL_STRING("And the letter", b.find(dentist)->description.c_str());
}

void test_ids_kept_across_another_time_zone() {
    ReminderBook b;
    b.fromText(kFile);
    uint32_t dentist = b.all()[0].id, pills = b.all()[1].id;
    int64_t wasAt = b.find(dentist)->at;
    setenv("TZ", "GMT0", 1);  // the same lines, read again, at other times
    tzset();
    b.loading();
    Reminder r = *b.find(pills);
    r.name = "Pills, two";
    r.at = fromLocal(2026, 11, 26, 9, 0);
    b.update(r);
    b.fromText(kFile);
    TEST_ASSERT_EQUAL(3, b.all().size());
    TEST_ASSERT_EQUAL(dentist, b.all()[0].id);
    TEST_ASSERT_EQUAL(wasAt + 3600, b.find(dentist)->at);  // 14:30 here is an hour later than in Brussels
    TEST_ASSERT_EQUAL_STRING("Pills, two", b.find(pills)->name.c_str());
    TEST_ASSERT_EQUAL(fromLocal(2026, 11, 26, 9, 0), b.find(pills)->at);
}

void test_a_one_off_fires_once_and_is_done() {
    ReminderBook b;
    int64_t t = fromLocal(2026, 11, 25, 14, 30);
    b.add(at("Dentist", t));
    TEST_ASSERT_EQUAL(0, b.due(t - 1).size());
    auto fired = b.due(t + 10);
    TEST_ASSERT_EQUAL(1, fired.size());
    TEST_ASSERT_FALSE(fired[0].missed);
    TEST_ASSERT_TRUE(b.all()[0].done);
    TEST_ASSERT_EQUAL(0, b.due(t + 100).size());
}

void test_one_due_long_ago_is_missed_and_fires_once() {
    ReminderBook b;
    int64_t t = fromLocal(2026, 11, 20, 8, 0);
    b.add(at("Pills", t, Repeat::Daily));
    int64_t now = fromLocal(2026, 11, 24, 21, 0);
    auto fired = b.due(now);
    TEST_ASSERT_EQUAL(1, fired.size());  // not once for each day missed
    TEST_ASSERT_TRUE(fired[0].missed);
    TEST_ASSERT_EQUAL(t, fired[0].at);
    TEST_ASSERT_EQUAL(fromLocal(2026, 11, 25, 8, 0), b.all()[0].at);  // the next one after now
    TEST_ASSERT_FALSE(b.all()[0].done);
}

void test_repeats_keep_their_hour_across_a_clock_change() {
    // Saturday 24 October 2026, 08:00; the clocks go back on the night of the 25th.
    int64_t sat = fromLocal(2026, 10, 24, 8, 0);
    int64_t sun = nextAfter(sat, Repeat::Daily);
    int y, mo, d, h, mi;
    toLocal(sun, y, mo, d, h, mi);
    TEST_ASSERT_EQUAL(25, d);
    TEST_ASSERT_EQUAL(8, h);  // still 8:00, though the day was 25 hours long
    TEST_ASSERT_EQUAL(25 * 3600, sun - sat);
    toLocal(nextAfter(sat, Repeat::Weekly), y, mo, d, h, mi);
    TEST_ASSERT_EQUAL(31, d);
    TEST_ASSERT_EQUAL(8, h);
    toLocal(nextAfter(fromLocal(2026, 12, 31, 20, 0), Repeat::Daily), y, mo, d, h, mi);
    TEST_ASSERT_EQUAL(2027, y);
    TEST_ASSERT_EQUAL(1, mo);
    TEST_ASSERT_EQUAL(1, d);
}

void test_sorted_upcoming_soonest_then_done_latest() {
    ReminderBook b;
    int64_t now = fromLocal(2026, 11, 24, 12, 0);
    b.add(at("later", now + 7200));
    b.add(at("soon", now + 600));
    Reminder old = at("old", now - 86400);
    old.done = true;
    b.add(old);
    Reminder older = at("older", now - 2 * 86400);
    older.done = true;
    b.add(older);
    auto s = b.sorted();
    TEST_ASSERT_EQUAL_STRING("soon", s[0]->name.c_str());
    TEST_ASSERT_EQUAL_STRING("later", s[1]->name.c_str());
    TEST_ASSERT_EQUAL_STRING("old", s[2]->name.c_str());
    TEST_ASSERT_EQUAL_STRING("older", s[3]->name.c_str());
    TEST_ASSERT_EQUAL(2, b.pending());
    TEST_ASSERT_EQUAL(2, b.clearDone());
    TEST_ASSERT_EQUAL(2, b.all().size());
}

void test_add_update_remove() {
    ReminderBook b;
    uint32_t id = b.add(at("a", 1000));
    Reminder r = *b.find(id);
    r.name = "b";
    TEST_ASSERT_TRUE(b.update(r));
    TEST_ASSERT_EQUAL_STRING("b", b.find(id)->name.c_str());
    TEST_ASSERT_TRUE(b.remove(id));
    TEST_ASSERT_NULL(b.find(id));
    for (size_t i = 0; i < ReminderBook::kMost; i++) b.add(at("x", 1000));
    TEST_ASSERT_EQUAL(0, b.add(at("one too many", 1000)));
}

void test_when_it_shows() {
    int64_t now = fromLocal(2026, 11, 24, 12, 0);  // a Tuesday
    TEST_ASSERT_EQUAL_STRING("in 25 min", whenText(now + 25 * 60 - 30, now).c_str());
    TEST_ASSERT_EQUAL_STRING("in 3 h", whenText(now + 3 * 3600, now).c_str());
    TEST_ASSERT_EQUAL_STRING("Thu 14:30", whenText(fromLocal(2026, 11, 26, 14, 30), now).c_str());
    TEST_ASSERT_EQUAL_STRING("15 Dec 09:00", whenText(fromLocal(2026, 12, 15, 9, 0), now).c_str());
    TEST_ASSERT_EQUAL_STRING("3 Jan 2027 09:00", whenText(fromLocal(2027, 1, 3, 9, 0), now).c_str());
    TEST_ASSERT_EQUAL_STRING("Mon 08:00", whenText(fromLocal(2026, 11, 23, 8, 0), now).c_str());  // the past
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_local_time_both_ways);
    RUN_TEST(test_the_file_both_ways);
    RUN_TEST(test_lines_it_cannot_read_are_kept_at_the_end);
    RUN_TEST(test_a_bad_line_survives_read_save_read);
    RUN_TEST(test_a_line_kept_is_read_once_it_can_be);
    RUN_TEST(test_an_add_while_loading_survives_the_load);
    RUN_TEST(test_changes_while_loading_are_made_again_on_what_is_read);
    RUN_TEST(test_a_change_to_one_the_file_no_longer_has_is_kept);
    RUN_TEST(test_ids_kept_across_another_time_zone);
    RUN_TEST(test_a_one_off_fires_once_and_is_done);
    RUN_TEST(test_one_due_long_ago_is_missed_and_fires_once);
    RUN_TEST(test_repeats_keep_their_hour_across_a_clock_change);
    RUN_TEST(test_sorted_upcoming_soonest_then_done_latest);
    RUN_TEST(test_add_update_remove);
    RUN_TEST(test_when_it_shows);
    return UNITY_END();
}
