#include <unity.h>

#include "clock_model.h"
#include "notification_log.h"

using namespace roro;

void setUp() { ClockModel::applyTimezone("UTC0"); }
void tearDown() {}

static void add(NotificationLog& log, const std::string& text, uint32_t ms = 0) {
    log.add(text, NotificationLevel::Info, NotificationSource::None, ms);
}

void test_newest_first() {
    NotificationLog log;
    add(log, "first");
    add(log, "second");
    TEST_ASSERT_EQUAL(2, log.entries().size());
    TEST_ASSERT_EQUAL_STRING("second", log.entries()[0].text.c_str());
    TEST_ASSERT_EQUAL_STRING("first", log.entries()[1].text.c_str());
}

void test_keeps_the_last_fifty() {
    NotificationLog log;
    for (int i = 0; i < 60; i++) add(log, std::to_string(i));
    TEST_ASSERT_EQUAL(NotificationLog::kCapacity, log.entries().size());
    TEST_ASSERT_EQUAL_STRING("59", log.entries().front().text.c_str());
    TEST_ASSERT_EQUAL_STRING("10", log.entries().back().text.c_str());
    TEST_ASSERT_EQUAL(50, log.unseen());
}

void test_unseen_counts_until_seen() {
    NotificationLog log;
    add(log, "a");
    add(log, "b");
    TEST_ASSERT_EQUAL(2, log.unseen());
    log.markSeen();
    TEST_ASSERT_EQUAL(0, log.unseen());
    add(log, "c");
    TEST_ASSERT_EQUAL(1, log.unseen());
}

void test_remove_and_clear() {
    NotificationLog log;
    add(log, "a");
    add(log, "b");
    add(log, "c");
    log.remove(1);  // "b"
    TEST_ASSERT_EQUAL(2, log.entries().size());
    TEST_ASSERT_EQUAL_STRING("c", log.entries()[0].text.c_str());
    TEST_ASSERT_EQUAL_STRING("a", log.entries()[1].text.c_str());
    log.remove(5);  // nothing there: nothing happens
    TEST_ASSERT_EQUAL(2, log.entries().size());
    log.clear();
    TEST_ASSERT_TRUE(log.entries().empty());
    TEST_ASSERT_EQUAL(0, log.unseen());
}

void test_changed_once_after_each_change() {
    NotificationLog log;
    TEST_ASSERT_FALSE(log.takeChanged());
    add(log, "a");
    TEST_ASSERT_TRUE(log.takeChanged());
    TEST_ASSERT_FALSE(log.takeChanged());
    log.remove(0);
    TEST_ASSERT_TRUE(log.takeChanged());
}

void test_before_the_clock_is_set_an_age() {
    TEST_ASSERT_EQUAL_STRING("now", notificationWhen(1000, 30000, -1).c_str());
    TEST_ASSERT_EQUAL_STRING("12 min ago", notificationWhen(0, 12 * 60000 + 5000, -1).c_str());
}

void test_today_the_time_another_day_the_date_too() {
    const int64_t noon = 1795521600;  // 2026-11-24 12:00:00 UTC (a Tuesday)
    TEST_ASSERT_EQUAL_STRING("12:00", notificationWhen(100000, 100000, noon).c_str());
    TEST_ASSERT_EQUAL_STRING("11:28", notificationWhen(0, 32 * 60000, noon).c_str());  // 32 min before
    // 13 hours before noon: the day before
    TEST_ASSERT_EQUAL_STRING("11-23 23:00", notificationWhen(0, 13u * 3600000u, noon).c_str());
}

void test_an_entry_from_before_the_clock_gets_its_time_once_it_is_set() {
    // Came at 5 s of uptime; the clock was set later and says 12:00 at 65 s: it came at 11:59.
    TEST_ASSERT_EQUAL_STRING("11:59", notificationWhen(5000, 65000, 1795521600).c_str());
}

void test_uptime_wrapping_round() {
    // Came just before uptime wrapped round (49.7 days), shown just after: 2 minutes.
    TEST_ASSERT_EQUAL_STRING("2 min ago", notificationWhen(0xFFFFFFFFu - 59999u, 60000, -1).c_str());
}

void test_each_source_opens_its_app() {
    TEST_ASSERT_NULL(notificationApp(NotificationSource::None));
    TEST_ASSERT_EQUAL_STRING("irc", notificationApp(NotificationSource::Irc));
    TEST_ASSERT_EQUAL_STRING("mesh", notificationApp(NotificationSource::Mesh));
    TEST_ASSERT_EQUAL_STRING("storage", notificationApp(NotificationSource::Storage));
    TEST_ASSERT_EQUAL_STRING("settings", notificationApp(NotificationSource::Settings));
    TEST_ASSERT_EQUAL_STRING("player", notificationApp(NotificationSource::Player));
}

void test_the_event_carries_level_and_source() {
    Event e = Event::notification("hello", NotificationLevel::Warning, NotificationSource::Gnss);
    TEST_ASSERT_EQUAL(static_cast<int>(EventType::Notification), static_cast<int>(e.type));
    TEST_ASSERT_EQUAL(static_cast<int>(NotificationLevel::Warning), e.a);
    TEST_ASSERT_EQUAL(static_cast<int>(NotificationSource::Gnss), e.b);
    TEST_ASSERT_EQUAL_STRING("hello", e.text);
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_newest_first);
    RUN_TEST(test_keeps_the_last_fifty);
    RUN_TEST(test_unseen_counts_until_seen);
    RUN_TEST(test_remove_and_clear);
    RUN_TEST(test_changed_once_after_each_change);
    RUN_TEST(test_before_the_clock_is_set_an_age);
    RUN_TEST(test_today_the_time_another_day_the_date_too);
    RUN_TEST(test_an_entry_from_before_the_clock_gets_its_time_once_it_is_set);
    RUN_TEST(test_uptime_wrapping_round);
    RUN_TEST(test_each_source_opens_its_app);
    RUN_TEST(test_the_event_carries_level_and_source);
    return UNITY_END();
}
