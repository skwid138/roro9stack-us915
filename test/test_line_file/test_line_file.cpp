#include <unity.h>

#include <cstring>
#include <string>

#include "line_file.h"

using namespace roro::gemini;

void setUp() {}
void tearDown() {}

static ReadAt over(const std::string& file, int* reads = nullptr) {
    return [&file, reads](uint32_t offset, uint8_t* into, size_t len) -> size_t {
        if (reads) (*reads)++;
        if (offset >= file.size()) return 0;
        size_t n = std::min(len, file.size() - offset);
        std::memcpy(into, file.data() + offset, n);
        return n;
    };
}
static auto all = [](size_t, size_t) { return true; };

static std::string numbered(int count) {
    std::string s;
    for (int i = 0; i < count; i++) s += "line " + std::to_string(i) + "\n";
    return s;
}

void test_a_small_file_is_all_in_the_first_window() {
    std::string file = "# Title\nsome text\n=> next.gmi Next";  // no last newline
    TextBuffer text;
    LineIndex index = indexLines(over(file), text, all);
    TEST_ASSERT_EQUAL(3, index.totalLines);
    TEST_ASSERT_FALSE(index.windowed);
    TEST_ASSERT_EQUAL(3, text.lineCount());
    TEST_ASSERT_EQUAL_STRING("=> next.gmi Next", text.line(2).c_str());
    TEST_ASSERT_EQUAL(1, index.starts.size());
}

void test_a_big_file_is_windowed_and_indexed_every_64_lines() {
    std::string file = numbered(1000);
    TextBuffer text;
    LineIndex index = indexLines(over(file), text, [](size_t, size_t lines) { return lines <= 100; });
    TEST_ASSERT_EQUAL(1000, index.totalLines);
    TEST_ASSERT_TRUE(index.windowed);
    TEST_ASSERT_EQUAL(100, text.lineCount());
    TEST_ASSERT_EQUAL(16, index.starts.size());  // lines 0, 64, ... 960
    TEST_ASSERT_EQUAL(file.find("line 64\n"), index.starts[1]);
}

void test_another_window_from_the_index() {
    std::string file = numbered(1000);
    TextBuffer first, window;
    LineIndex index = indexLines(over(file), first, [](size_t, size_t lines) { return lines <= 100; });
    readLines(over(file), index, 640, window, [](size_t, size_t lines) { return lines <= 100; });
    TEST_ASSERT_EQUAL(100, window.lineCount());
    TEST_ASSERT_EQUAL_STRING("line 640", window.line(0).c_str());
    TEST_ASSERT_EQUAL_STRING("line 739", window.line(99).c_str());
    TextBuffer tail;
    readLines(over(file), index, 990, tail, all);  // to the end
    TEST_ASSERT_EQUAL(10, tail.lineCount());
    TEST_ASSERT_EQUAL_STRING("line 999", tail.line(9).c_str());
}

void test_the_budget_counts_bytes() {
    std::string file = numbered(50);
    TextBuffer text;
    LineIndex index = indexLines(over(file), text, [](size_t bytes, size_t) { return bytes <= 40; });
    TEST_ASSERT_TRUE(index.windowed);
    TEST_ASSERT_TRUE(text.bytes() <= 40);
    TEST_ASSERT_EQUAL(50, index.totalLines);
}

void test_preformatted_blocks_are_marked_in_the_index() {
    std::string file;
    for (int i = 0; i < 60; i++) file += "text\n";
    file += "```\n";  // line 60 opens a block
    for (int i = 0; i < 10; i++) file += "kept\n";  // 61..70: line 64 is inside it
    file += "```\nafter\n";
    TextBuffer text;
    LineIndex index = indexLines(over(file), text, all);
    TEST_ASSERT_EQUAL(0u, index.starts[0] & kInPre);
    TEST_ASSERT_EQUAL(kInPre, index.starts[1] & kInPre);
    TEST_ASSERT_TRUE(preAt(over(file), index, 64));
    TEST_ASSERT_TRUE(preAt(over(file), index, 70));
    TEST_ASSERT_FALSE(preAt(over(file), index, 72));  // after the closing ```
    TEST_ASSERT_FALSE(preAt(over(file), index, 10));
}

void test_where_a_line_starts_and_which_line_an_offset_is_in() {
    std::string file = numbered(200);
    TextBuffer text;
    uint32_t at = static_cast<uint32_t>(file.find("line 150\n")) + 3;  // inside line 150
    LineIndex index = indexLines(over(file), text, all, at);
    TEST_ASSERT_EQUAL(150, index.foundLine);
    TEST_ASSERT_EQUAL(file.find("line 130\n"), offsetOfLine(over(file), index, 130));
    TEST_ASSERT_EQUAL(UINT32_MAX, offsetOfLine(over(file), index, 5000));
}

void test_a_very_long_line_is_cut_and_the_next_one_kept() {
    std::string file = std::string(20000, 'x') + "\nshort\n";
    TextBuffer text;
    LineIndex index = indexLines(over(file), text, all);
    TEST_ASSERT_EQUAL(2, index.totalLines);
    TEST_ASSERT_EQUAL(kMaxLineBytes, text.line(0).size());
    TEST_ASSERT_EQUAL_STRING("short", text.line(1).c_str());
}

void test_an_empty_file_and_crlf() {
    std::string empty;
    TextBuffer a;
    TEST_ASSERT_EQUAL(0, indexLines(over(empty), a, all).totalLines);
    std::string crlf = "one\r\ntwo\r\n";
    TextBuffer b;
    TEST_ASSERT_EQUAL(2, indexLines(over(crlf), b, all).totalLines);
    TEST_ASSERT_EQUAL_STRING("one", b.line(0).c_str());
}

void test_it_reads_in_pieces_not_byte_by_byte() {
    std::string file = numbered(1000);  // about 9 KB
    int reads = 0;
    TextBuffer text;
    indexLines(over(file, &reads), text, all);
    TEST_ASSERT_TRUE(reads <= static_cast<int>(file.size() / 512) + 2);
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_a_small_file_is_all_in_the_first_window);
    RUN_TEST(test_a_big_file_is_windowed_and_indexed_every_64_lines);
    RUN_TEST(test_another_window_from_the_index);
    RUN_TEST(test_the_budget_counts_bytes);
    RUN_TEST(test_preformatted_blocks_are_marked_in_the_index);
    RUN_TEST(test_where_a_line_starts_and_which_line_an_offset_is_in);
    RUN_TEST(test_a_very_long_line_is_cut_and_the_next_one_kept);
    RUN_TEST(test_an_empty_file_and_crlf);
    RUN_TEST(test_it_reads_in_pieces_not_byte_by_byte);
    return UNITY_END();
}
