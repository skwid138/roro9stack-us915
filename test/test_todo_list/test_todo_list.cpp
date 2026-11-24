#include <unity.h>

#include "todo_list.h"

using namespace roro::todo;

void setUp() {}
void tearDown() {}

static const char* kGroceries = "# Groceries\n- [ ] milk\n- [x] bread\n\n## Fruit\n* [X] apples\n  + [ ] pears\nremember the bags\n";

void test_the_title_and_the_items() {
    List l = parse(kGroceries);
    TEST_ASSERT_EQUAL_STRING("Groceries", l.title.c_str());
    TEST_ASSERT_EQUAL(4, l.total);
    TEST_ASSERT_EQUAL(2, l.done);
    TEST_ASSERT_EQUAL(6, l.lines.size());  // the empty line left out
    TEST_ASSERT_TRUE(l.lines[0].kind == Kind::Item && !l.lines[0].checked);
    TEST_ASSERT_EQUAL_STRING("milk", l.lines[0].text.c_str());
    TEST_ASSERT_EQUAL(1, l.lines[0].index);
    TEST_ASSERT_TRUE(l.lines[1].checked);
    TEST_ASSERT_TRUE(l.lines[2].kind == Kind::Heading);
    TEST_ASSERT_EQUAL_STRING("Fruit", l.lines[2].text.c_str());
    TEST_ASSERT_TRUE(l.lines[3].kind == Kind::Item && l.lines[3].checked);  // * [X]
    TEST_ASSERT_TRUE(l.lines[4].kind == Kind::Item && !l.lines[4].checked);  // indented + [ ]
    TEST_ASSERT_TRUE(l.lines[5].kind == Kind::Text);
}

void test_the_first_line_is_the_title_whatever_it_is() {
    TEST_ASSERT_EQUAL_STRING("Plain title", parse("Plain title\n- [ ] a").title.c_str());
    TEST_ASSERT_EQUAL_STRING("Sub", titleOf("### Sub").c_str());
    TEST_ASSERT_EQUAL(0, parse("- [ ] not an item: the title\n").total);
    TEST_ASSERT_EQUAL(0, parse("").lines.size());
}

void test_not_quite_items_are_text() {
    List l = parse("T\n-[ ] a\n- [] b\n- [y] c\n- [ ]d\n");
    TEST_ASSERT_EQUAL(1, l.total);  // "- [ ]d": an item, its words right after the box
    TEST_ASSERT_EQUAL_STRING("d", l.lines[3].text.c_str());
}

void test_toggling_changes_only_the_box() {
    std::string f = kGroceries;
    TEST_ASSERT_TRUE(toggle(f, 1));
    TEST_ASSERT_EQUAL_STRING("# Groceries\n- [x] milk\n- [x] bread\n\n## Fruit\n* [X] apples\n  + [ ] pears\nremember the bags\n", f.c_str());
    TEST_ASSERT_TRUE(toggle(f, 5));
    TEST_ASSERT_EQUAL(std::string::npos, f.find("* [X]"));
    TEST_ASSERT_NOT_EQUAL(std::string::npos, f.find("* [ ] apples"));
    TEST_ASSERT_FALSE(toggle(f, 0));  // the title
    TEST_ASSERT_FALSE(toggle(f, 4));  // a heading
    TEST_ASSERT_FALSE(toggle(f, 99));
}

void test_crlf_files_keep_their_line_ends() {
    std::string f = "T\r\n- [ ] a\r\n";
    TEST_ASSERT_TRUE(toggle(f, 1));
    TEST_ASSERT_EQUAL_STRING("T\r\n- [x] a\r\n", f.c_str());
    TEST_ASSERT_EQUAL(1, parse(f).done);
}

void test_removing_the_checked_items() {
    std::string f = kGroceries;
    TEST_ASSERT_EQUAL(2, removeChecked(f));
    TEST_ASSERT_EQUAL_STRING("# Groceries\n- [ ] milk\n\n## Fruit\n  + [ ] pears\nremember the bags\n", f.c_str());
    std::string titleOnly = "- [x] a title that looks checked\n- [x] gone";
    TEST_ASSERT_EQUAL(1, removeChecked(titleOnly));
    TEST_ASSERT_EQUAL_STRING("- [x] a title that looks checked\n", titleOnly.c_str());
}

void test_enter_after_the_title_starts_an_item() {
    Enter e = onEnter("# Groceries", true);
    TEST_ASSERT_EQUAL(0, e.erase);
    TEST_ASSERT_EQUAL_STRING("\n- [ ] ", e.insert.c_str());
    e = onEnter("- [ ] milk", false);
    TEST_ASSERT_EQUAL_STRING("\n- [ ] ", e.insert.c_str());
    e = onEnter("## Fruit", false);
    TEST_ASSERT_EQUAL_STRING("\n- [ ] ", e.insert.c_str());
}

void test_enter_on_an_empty_item_takes_its_mark_away() {
    Enter e = onEnter("- [ ] ", false);
    TEST_ASSERT_EQUAL(6, e.erase);
    TEST_ASSERT_EQUAL_STRING("", e.insert.c_str());
    e = onEnter("- [ ]", false);
    TEST_ASSERT_EQUAL(5, e.erase);
    e = onEnter("- [ ] ", true);  // the first line is the title: a new item after it
    TEST_ASSERT_EQUAL(0, e.erase);
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_the_title_and_the_items);
    RUN_TEST(test_the_first_line_is_the_title_whatever_it_is);
    RUN_TEST(test_not_quite_items_are_text);
    RUN_TEST(test_toggling_changes_only_the_box);
    RUN_TEST(test_crlf_files_keep_their_line_ends);
    RUN_TEST(test_removing_the_checked_items);
    RUN_TEST(test_enter_after_the_title_starts_an_item);
    RUN_TEST(test_enter_on_an_empty_item_takes_its_mark_away);
    return UNITY_END();
}
