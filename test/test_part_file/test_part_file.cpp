#include <unity.h>

#include <map>
#include <string>

#include "part_file.h"

using namespace roro;
using namespace roro::files;

void setUp() {}
void tearDown() {}

// A card in memory that fails when told to.
class MemoryCard : public CardPort {
   public:
    std::map<std::string, std::string> files;
    std::map<std::string, bool> folders{{"/", true}};
    uint64_t free = 1 << 30;
    int failAppends = 0;        // the next n appends fail, after writing half
    bool halfWrites = true;     // false: a failed append writes nothing
    bool refuseRename = false;
    bool refuseFolder = false;

    bool exists(const std::string& p) override { return files.count(p) || folders.count(p); }
    bool size(const std::string& p, uint32_t& s) override {
        auto i = files.find(p);
        if (i == files.end()) return false;
        s = i->second.size();
        return true;
    }
    size_t read(const std::string& p, uint32_t at, uint8_t* into, size_t len) override {
        auto i = files.find(p);
        if (i == files.end() || at >= i->second.size()) return 0;
        size_t n = std::min(len, i->second.size() - at);
        i->second.copy(reinterpret_cast<char*>(into), n, at);
        return n;
    }
    bool create(const std::string& p) override { return files[p] = "", true; }
    bool append(const std::string& p, const uint8_t* d, size_t len) override {
        if (failAppends > 0) {
            failAppends--;
            if (halfWrites) files[p].append(reinterpret_cast<const char*>(d), len / 2);  // a write that half happened
            return false;
        }
        files[p].append(reinterpret_cast<const char*>(d), len);
        return true;
    }
    bool truncate(const std::string& p, uint32_t s) override { return files[p].resize(s), true; }
    bool remove(const std::string& p) override { return files.erase(p) > 0; }
    bool rename(const std::string& a, const std::string& b) override {
        if (refuseRename || !files.count(a) || files.count(b)) return false;
        files[b] = files[a];
        files.erase(a);
        return true;
    }
    bool makeFolder(const std::string& p) override { return refuseFolder ? false : (folders[p] = true); }
    uint64_t freeBytes() override { return free; }
};

static const uint8_t* bytes(const std::string& s) { return reinterpret_cast<const uint8_t*>(s.data()); }
static void shaOf(const std::string& s, uint8_t out[32]) { Sha256::hash(bytes(s), s.size(), out); }

void test_a_file_arrives_and_takes_its_place() {
    MemoryCard card;
    card.files["/updates/a.ota"] = "the old one";
    std::string body = "0123456789abcdef";
    PartFile f(card, "/updates/a.ota", body.size());
    TEST_ASSERT_EQUAL_STRING("", f.begin().c_str());
    TEST_ASSERT_TRUE(card.folders.count("/updates"));
    TEST_ASSERT_TRUE(f.append(bytes(body), 10));
    TEST_ASSERT_TRUE(f.append(bytes(body) + 10, 6));
    TEST_ASSERT_EQUAL_STRING("the old one", card.files["/updates/a.ota"].c_str());  // untouched until placed
    uint8_t sha[32];
    shaOf(body, sha);
    TEST_ASSERT_EQUAL_STRING("", f.check(sha).c_str());
    TEST_ASSERT_EQUAL_STRING("", f.place().c_str());
    TEST_ASSERT_EQUAL_STRING(body.c_str(), card.files["/updates/a.ota"].c_str());
    TEST_ASSERT_FALSE(card.files.count("/updates/a.ota.part"));
}

// M3: a write that half happened, then a retry, left stray bytes (3 KB came back as zeros).
void test_a_failed_try_is_cut_back() {
    MemoryCard card;
    PartFile f(card, "/x.bin", 8);
    f.begin();
    f.append(bytes(std::string("abcd")), 4);
    card.failAppends = 2;  // two half writes, then it works
    TEST_ASSERT_TRUE(f.append(bytes(std::string("efgh")), 4));
    TEST_ASSERT_EQUAL_STRING("abcdefgh", card.files["/x.bin.part"].c_str());
    uint8_t sha[32];
    shaOf("abcdefgh", sha);
    TEST_ASSERT_EQUAL_STRING("", f.check(sha).c_str());
}

// The card took bytes, then lost them with its buffer: a retry mustn't cover the gap.
void test_bytes_the_card_lost_are_never_made_up() {
    MemoryCard card;
    PartFile f(card, "/x.bin", 8);
    f.begin();
    f.append(bytes(std::string("abcd")), 4);
    card.files["/x.bin.part"] = "ab";  // two of them gone
    card.failAppends = 1;
    card.halfWrites = false;
    TEST_ASSERT_FALSE(f.append(bytes(std::string("efgh")), 4));
    TEST_ASSERT_TRUE(f.lost());
    TEST_ASSERT_EQUAL(2, (int)card.files["/x.bin.part"].size());  // never padded back to 4
}

void test_three_failed_tries_fail() {
    MemoryCard card;
    PartFile f(card, "/x.bin", 8);
    f.begin();
    card.failAppends = PartFile::kTries;
    TEST_ASSERT_FALSE(f.append(bytes(std::string("abcd")), 4));
    TEST_ASSERT_EQUAL_STRING("", card.files["/x.bin.part"].c_str());  // nothing stray
    f.abandon();
    TEST_ASSERT_FALSE(card.files.count("/x.bin.part"));
}

void test_the_card_must_hold_what_was_sent() {
    MemoryCard card;
    PartFile f(card, "/x.bin", 4);
    f.begin();
    f.append(bytes(std::string("abcd")), 4);
    card.files["/x.bin.part"][1] = 'X';  // the card changed a byte
    uint8_t sha[32];
    shaOf("abcd", sha);
    TEST_ASSERT_EQUAL_STRING("what the card holds isn't what was sent", f.check(sha).c_str());
    TEST_ASSERT_FALSE(f.checked());
    TEST_ASSERT_EQUAL_STRING("not checked", f.place().c_str());
    f.abandon();
    TEST_ASSERT_FALSE(card.files.count("/x.bin.part"));
}

void test_short_on_the_card() {
    MemoryCard card;
    PartFile f(card, "/x.bin", 8);
    f.begin();
    f.append(bytes(std::string("abcd")), 4);  // the sender stopped
    TEST_ASSERT_EQUAL_STRING("the card holds 4 bytes of 8", f.check(nullptr).c_str());
}

void test_no_room_no_folder_no_path() {
    MemoryCard card;
    card.free = 100 * 1024;
    TEST_ASSERT_EQUAL_STRING("not enough space", PartFile(card, "/big", 50 * 1024).begin().c_str());  // 64 KB spare
    card.refuseFolder = true;
    TEST_ASSERT_EQUAL_STRING("the card refused the folder /a", PartFile(card, "/a/b.txt", 1).begin().c_str());
    TEST_ASSERT_EQUAL_STRING("not a file's path", PartFile(card, "/a/../b", 1).begin().c_str());
    TEST_ASSERT_EQUAL_STRING("not a file's path", PartFile(card, "a.txt", 1).begin().c_str());
}

// A checked copy whose rename the card refused is kept, and said where.
void test_a_refused_name_keeps_the_checked_copy() {
    MemoryCard card;
    PartFile f(card, "/x.bin", 4);
    f.begin();
    f.append(bytes(std::string("abcd")), 4);
    f.check(nullptr);
    card.refuseRename = true;
    TEST_ASSERT_EQUAL_STRING("the card refused the name: the checked copy is /x.bin.part", f.place().c_str());
    f.abandon();
    TEST_ASSERT_TRUE(card.files.count("/x.bin.part"));
}

// No size announced (0): what was written is what must be on the card.
void test_size_not_known_in_advance() {
    MemoryCard card;
    PartFile f(card, "/x.bin", 0);
    TEST_ASSERT_EQUAL_STRING("", f.begin().c_str());
    f.append(bytes(std::string("abc")), 3);
    TEST_ASSERT_EQUAL_STRING("", f.check(nullptr).c_str());
}

void test_read_back_in_slices() {
    MemoryCard card;
    std::string body(5000, 'z');
    PartFile f(card, "/x.bin", body.size());
    f.begin();
    f.append(bytes(body), body.size());
    int calls = 0;
    while (!f.checkSome(1000)) calls++;
    TEST_ASSERT_TRUE(calls >= 4);
    uint8_t sha[32];
    shaOf(body, sha);
    TEST_ASSERT_EQUAL_STRING("", f.checkResult(sha).c_str());
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_a_file_arrives_and_takes_its_place);
    RUN_TEST(test_a_failed_try_is_cut_back);
    RUN_TEST(test_three_failed_tries_fail);
    RUN_TEST(test_bytes_the_card_lost_are_never_made_up);
    RUN_TEST(test_the_card_must_hold_what_was_sent);
    RUN_TEST(test_short_on_the_card);
    RUN_TEST(test_no_room_no_folder_no_path);
    RUN_TEST(test_a_refused_name_keeps_the_checked_copy);
    RUN_TEST(test_size_not_known_in_advance);
    RUN_TEST(test_read_back_in_slices);
    return UNITY_END();
}
