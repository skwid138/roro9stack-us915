#include <unity.h>

#include "gemtext_layout.h"

using namespace roro::gemini;

void setUp() {}
void tearDown() {}

// Fixed-width fonts, as on the device: 6 pixels a character, 9 in the large one.
static int measure(Font f, const std::string& s) {
    int chars = 0;
    for (unsigned char c : s)
        if ((c & 0xC0) != 0x80) chars++;
    return chars * (f == Font::Large ? 9 : 6);
}

static GemLine line(const std::string& text) {
    bool pre = false;
    return parseGemLine(text, pre);
}

void test_three_heading_levels_look_different() {
    Style h1 = styleOf(LineType::Heading1), h2 = styleOf(LineType::Heading2), h3 = styleOf(LineType::Heading3);
    TEST_ASSERT_TRUE(h1.font == Font::Large);
    TEST_ASSERT_TRUE(h2.font == Font::Bold && h2.rule);
    TEST_ASSERT_TRUE(h3.font == Font::Bold && !h3.rule);
    TEST_ASSERT_TRUE(h1.rowHeight > h2.rowHeight);
    TEST_ASSERT_TRUE(h2.ink != h3.ink);
    TEST_ASSERT_TRUE(styleOf(LineType::Text).font == Font::Body);
}

void test_a_large_heading_wraps_sooner() {
    std::string words = "# A heading of some length here";  // 29 characters of text
    auto rows = rowsOf(line(words), 180, measure);             // 20 large characters a row
    TEST_ASSERT_EQUAL(2, rows.size());
    auto asText = rowsOf(line("A heading of some length here"), 180, measure);  // 30 a row
    TEST_ASSERT_EQUAL(1, asText.size());
    TEST_ASSERT_EQUAL(2 * 16 + 2, heightOf(LineType::Heading1, rows.size()));
}

void test_list_items_and_links_hang_behind_their_mark() {
    auto rows = rowsOf(line("* one two three four five six seven"), 90, measure);  // 15 characters a row
    TEST_ASSERT_TRUE(rows.size() >= 3);
    TEST_ASSERT_EQUAL_STRING("\xC2\xB7 one two three", rows[0].c_str());
    TEST_ASSERT_EQUAL_STRING("  ", rows[1].substr(0, 2).c_str());
    auto link = rowsOf(line("=> gemini://x/ The label"), 228, measure);
    TEST_ASSERT_EQUAL_STRING("\xC2\xBB The label", link[0].c_str());
}

void test_preformatted_lines_are_one_row_and_toggles_none() {
    bool pre = false;
    GemLine toggle = parseGemLine("```", pre);
    GemLine kept = parseGemLine("a very long line that is not wrapped at all, however narrow the screen is", pre);
    TEST_ASSERT_EQUAL(0, rowsOf(toggle, 60, measure).size());
    TEST_ASSERT_EQUAL(0, heightOf(LineType::PreToggle, 0));
    TEST_ASSERT_EQUAL(1, rowsOf(kept, 60, measure).size());
}

void test_an_empty_line_is_a_blank_row() {
    auto rows = rowsOf(line(""), 228, measure);
    TEST_ASSERT_EQUAL(1, rows.size());
    TEST_ASSERT_EQUAL(13, heightOf(LineType::Text, 1));
    TEST_ASSERT_EQUAL(13 + 3, heightOf(LineType::Heading2, 1));  // the rule's room
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_three_heading_levels_look_different);
    RUN_TEST(test_a_large_heading_wraps_sooner);
    RUN_TEST(test_list_items_and_links_hang_behind_their_mark);
    RUN_TEST(test_preformatted_lines_are_one_row_and_toggles_none);
    RUN_TEST(test_an_empty_line_is_a_blank_row);
    return UNITY_END();
}
