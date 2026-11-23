#include <unity.h>

#include <cstdio>
#include <map>
#include <string>

#include "fetch_rules.h"
#include "text_buffer.h"

using namespace roro;
using namespace roro::gemini;

void setUp() {}
void tearDown() {}

class MapStore : public KeyValueStore {
   public:
    std::map<std::string, std::string> strings;
    bool getInt(const char*, int32_t&) override { return false; }
    bool getString(const char* k, std::string& out) override {
        auto i = strings.find(k);
        if (i == strings.end()) return false;
        out = i->second;
        return true;
    }
    void putInt(const char*, int32_t) override {}
    void putString(const char* k, const std::string& v) override { strings[k] = v; }
    void remove(const char* k) override { strings.erase(k); }
};

void test_the_budget_leaves_the_floor_and_a_chunk() {
    TEST_ASSERT_EQUAL(0, (int)budget(kSteadyFloor, kSteadyFloor));
    TEST_ASSERT_EQUAL(0, (int)budget(kSteadyFloor + TextBuffer::kChunk, kSteadyFloor));
    TEST_ASSERT_EQUAL(1000, (int)budget(kSteadyFloor + TextBuffer::kChunk + 1000, kSteadyFloor));
    TEST_ASSERT_EQUAL(100 + 10 * kBytesPerLine, (int)pageCost(100, 10));
}

void test_why_a_page_in_ram_is_cut() {
    size_t plenty = 200 * 1024;
    TEST_ASSERT_EQUAL_STRING("", whyCut(0, 0, 512, plenty, plenty).c_str());
    TEST_ASSERT_EQUAL_STRING("longer than 64 KB", whyCut(kMaxBody - 100, 900, 512, plenty, plenty).c_str());
    TEST_ASSERT_EQUAL_STRING("not enough memory to keep it", whyCut(0, 0, 512, kSteadyFloor + 1000, plenty).c_str());
    TEST_ASSERT_EQUAL_STRING("not enough memory while receiving", whyCut(0, 0, 512, plenty, kTransientFloor + 1000).c_str());
}

void test_the_header_as_its_bytes_come() {
    HeaderReader h;
    const char* a = "20 text/gem";
    TEST_ASSERT_EQUAL(11, (int)h.feed(a, 11));
    TEST_ASSERT_FALSE(h.done());
    const char* b = "ini\r\n# Title\n";
    TEST_ASSERT_EQUAL(5, (int)h.feed(b, 13));  // the line end, and no more: the rest is the body's
    TEST_ASSERT_TRUE(h.done());
    TEST_ASSERT_EQUAL_STRING("20 text/gemini", h.line().c_str());
}

void test_a_header_too_long_stops() {
    HeaderReader h;
    std::string junk(HeaderReader::kMaxLength + 10, 'x');
    h.feed(junk.data(), junk.size());
    TEST_ASSERT_TRUE(h.tooLong());
    TEST_ASSERT_FALSE(h.done());
}

void test_trust_on_first_use() {
    MapStore s;
    std::string pinned;
    TEST_ASSERT_EQUAL((int)Pin::First, (int)checkPin(s, "gm1", "aa", pinned));
    TEST_ASSERT_EQUAL_STRING("aa", s.strings["gm1"].c_str());
    TEST_ASSERT_EQUAL((int)Pin::Same, (int)checkPin(s, "gm1", "aa", pinned));
    TEST_ASSERT_EQUAL((int)Pin::Changed, (int)checkPin(s, "gm1", "bb", pinned));
    TEST_ASSERT_EQUAL_STRING("aa", pinned.c_str());  // the one kept, to show beside the new one
    TEST_ASSERT_EQUAL_STRING("aa", s.strings["gm1"].c_str());  // a changed one isn't taken by itself
}

static std::string keyOf(int i) {
    char k[16];
    snprintf(k, sizeof k, "gm%012d", i);  // as long as a real one: "gm" and 12 hex digits
    return k;
}

// One NVS entry per capsule ever visited filled the space shared with every setting (review #5).
void test_pins_are_kept_for_the_capsules_used_last() {
    MapStore s;
    std::string pinned;
    for (int i = 0; i < (int)kMaxPins; i++) checkPin(s, keyOf(i), "fp", pinned);
    TEST_ASSERT_EQUAL((int)kMaxPins + 1, (int)s.strings.size());  // the pins and their order
    checkPin(s, keyOf(0), "fp", pinned);  // visited again: kept longest now
    checkPin(s, keyOf(100), "fp", pinned);  // one more: the least recently used goes
    TEST_ASSERT_EQUAL((int)kMaxPins + 1, (int)s.strings.size());
    TEST_ASSERT_TRUE(s.strings.count(keyOf(0)));
    TEST_ASSERT_FALSE(s.strings.count(keyOf(1)));
    TEST_ASSERT_TRUE(s.strings.count(keyOf(100)));
}

void test_an_accepted_certificate_is_pinned_as_used() {
    MapStore s;
    std::string pinned;
    checkPin(s, keyOf(1), "old", pinned);
    TEST_ASSERT_EQUAL((int)Pin::Changed, (int)checkPin(s, keyOf(1), "new", pinned));
    setPin(s, keyOf(1), "new");  // gemini trust
    TEST_ASSERT_EQUAL((int)Pin::Same, (int)checkPin(s, keyOf(1), "new", pinned));
    TEST_ASSERT_EQUAL_STRING(keyOf(1).c_str(), s.strings[kPinOrder].c_str());  // once in the order
}

void test_redirects() {
    Hop h = nextHop("gemini://host/dir", "/dir/", 0);
    TEST_ASSERT_EQUAL_STRING("gemini://host/dir/", h.next.c_str());
    TEST_ASSERT_EQUAL_STRING("", h.error.c_str());
    h = nextHop("gemini://host/a", "https://host/a", 0);
    TEST_ASSERT_EQUAL_STRING("", h.next.c_str());
    TEST_ASSERT_EQUAL_STRING("Redirect to another protocol: https://host/a", h.error.c_str());
    TEST_ASSERT_EQUAL_STRING("", nextHop("gemini://h/a", "/b", kMaxRedirects - 1).error.c_str());  // the fifth is followed
    TEST_ASSERT_EQUAL_STRING("Too many redirects", nextHop("gemini://h/a", "/b", kMaxRedirects).error.c_str());
}

void test_a_saved_pages_first_line() {
    std::string line = savedMark("gemini://host/dir/", "2026-11-23 18:00"), url, date;
    TEST_ASSERT_TRUE(parseSavedMark(line + "\r", url, date));
    TEST_ASSERT_EQUAL_STRING("gemini://host/dir/", url.c_str());
    TEST_ASSERT_EQUAL_STRING("2026-11-23 18:00", date.c_str());
    TEST_ASSERT_FALSE(parseSavedMark("# Just a page", url, date));
    TEST_ASSERT_EQUAL_STRING("", url.c_str());
}

// One line of 16 KB or more grew one block the heap may not have: cut at kMaxLine (review #5).
void test_a_very_long_line_is_cut() {
    TextBuffer t;
    std::string longLine(20000, 'a');
    t.append(longLine.data(), longLine.size());
    t.append("\nnext\n", 6);
    TEST_ASSERT_EQUAL(2, (int)t.lineCount());
    TEST_ASSERT_EQUAL((int)TextBuffer::kMaxLine, (int)t.line(0).size());
    TEST_ASSERT_EQUAL_STRING("next", t.line(1).c_str());
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_the_budget_leaves_the_floor_and_a_chunk);
    RUN_TEST(test_why_a_page_in_ram_is_cut);
    RUN_TEST(test_the_header_as_its_bytes_come);
    RUN_TEST(test_a_header_too_long_stops);
    RUN_TEST(test_trust_on_first_use);
    RUN_TEST(test_pins_are_kept_for_the_capsules_used_last);
    RUN_TEST(test_an_accepted_certificate_is_pinned_as_used);
    RUN_TEST(test_redirects);
    RUN_TEST(test_a_saved_pages_first_line);
    RUN_TEST(test_a_very_long_line_is_cut);
    return UNITY_END();
}
