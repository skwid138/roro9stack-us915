#include <unity.h>

#include "question.h"

using namespace roro;

void setUp() {}
void tearDown() {}

enum class Ask { None, Delete, Advert };

static KeyEvent key(Key k) { return KeyEvent::of(k); }

void test_closed_until_asked() {
    Question<Ask> q;
    TEST_ASSERT_FALSE(q.open());
    TEST_ASSERT_FALSE(q.onKey(key(Key::Select)));  // not consumed: the App has it
    TEST_ASSERT_FALSE(q.answer().has_value());
}

void test_the_action_is_the_second_button() {
    Question<Ask> q;
    q.ask(Ask::Delete, {"Cancel", "Delete"});
    TEST_ASSERT_TRUE(q.isAbout(Ask::Delete));
    TEST_ASSERT_FALSE(q.answer().has_value());  // nothing yet
    q.onKey(key(Key::Right));
    TEST_ASSERT_TRUE(q.onKey(key(Key::Select)));
    TEST_ASSERT_FALSE(q.open());  // answered: closed
    auto a = q.answer();
    TEST_ASSERT_TRUE(a.has_value());
    TEST_ASSERT_TRUE(a->what == Ask::Delete);
    TEST_ASSERT_TRUE(a->confirmed());
    TEST_ASSERT_FALSE(q.answer().has_value());  // once
}

void test_back_is_not_the_first_button() {
    Question<Ask> q;
    q.ask(Ask::Delete, {"Keep the note", "Use the copy"});
    q.onKey(key(Key::Back));
    auto a = q.answer();
    TEST_ASSERT_TRUE(a->cancelled);
    TEST_ASSERT_FALSE(a->chose(0));
    TEST_ASSERT_FALSE(a->confirmed());
    q.ask(Ask::Delete, {"Keep the note", "Use the copy"});
    q.onKey(key(Key::Select));
    a = q.answer();
    TEST_ASSERT_FALSE(a->cancelled);
    TEST_ASSERT_TRUE(a->chose(0));
}

// The Mesh App's bug of 2026-11 (an advert flag outliving its question): what was asked goes with it.
void test_a_new_question_replaces_what_was_asked() {
    Question<Ask> q;
    q.ask(Ask::Advert, {"Cancel", "Send"});
    q.close();  // left without an answer
    TEST_ASSERT_FALSE(q.isAbout(Ask::Advert));
    q.ask(Ask::Delete, {"Cancel", "Remove"});
    q.onKey(key(Key::Right));
    q.onKey(key(Key::Select));
    TEST_ASSERT_TRUE(q.answer()->what == Ask::Delete);
}

void test_one_question_apps_need_no_enum() {
    Question<> q;
    q.ask(Asked::It, {"Cancel", "Forget"});
    TEST_ASSERT_TRUE(q.open());
    TEST_ASSERT_EQUAL_STRING("Forget", q.dialog().buttons()[1].c_str());
    q.onKey(key(Key::Tab));
    q.onKey(key(Key::Select));
    TEST_ASSERT_TRUE(q.answer()->confirmed());
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_closed_until_asked);
    RUN_TEST(test_the_action_is_the_second_button);
    RUN_TEST(test_back_is_not_the_first_button);
    RUN_TEST(test_a_new_question_replaces_what_was_asked);
    RUN_TEST(test_one_question_apps_need_no_enum);
    return UNITY_END();
}
