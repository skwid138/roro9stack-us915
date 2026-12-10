#include <unity.h>

#include <string>
#include <vector>

#include "file_receiver.h"
#include "roro_sha256.h"

using namespace roro;

void setUp() {}
void tearDown() {}

static std::string hexSha(const std::vector<uint8_t>& data) {
    uint8_t d[32];
    Sha256::hash(data.data(), data.size(), d);
    static const char* hex = "0123456789abcdef";
    std::string s;
    for (uint8_t b : d) {
        s += hex[b >> 4];
        s += hex[b & 15];
    }
    return s;
}

static std::vector<uint8_t> bytes(size_t n) {
    std::vector<uint8_t> v(n);
    for (size_t i = 0; i < n; i++) v[i] = static_cast<uint8_t>(i * 7 + 3);
    return v;
}

static std::string args(const std::string& path, const std::vector<uint8_t>& data) {
    return path + " " + std::to_string(data.size()) + " " + hexSha(data);
}

// The whole of `data` received and written: the receiver waits for the card's copy to be read back.
static void writtenAll(FileReceiver& r, const std::vector<uint8_t>& data, uint32_t nowMs = 0) {
    r.begin(args("/f.bin", data), nowMs);
    r.feed(data.data(), data.size(), nowMs);
    r.chunkWritten(true, nowMs);
}

// The card's copy read back as `data`.
static void readBack(FileReceiver& r, const std::vector<uint8_t>& data, uint32_t nowMs = 0) {
    uint8_t d[32];
    Sha256::hash(data.data(), data.size(), d);
    r.cardChecked(static_cast<uint32_t>(data.size()), d, nowMs);
}

void test_begin_accepts_path_size_and_checksum() {
    FileReceiver r;
    auto data = bytes(10);
    TEST_ASSERT_EQUAL_STRING("", r.begin(args("/updates/a.ota", data), 0).c_str());
    TEST_ASSERT_TRUE(r.state() == FileReceiver::State::Receiving);
    TEST_ASSERT_EQUAL_STRING("/updates/a.ota", r.path().c_str());
    TEST_ASSERT_EQUAL_STRING("/updates/a.ota.part", r.partPath().c_str());
    TEST_ASSERT_EQUAL_UINT32(10, r.size());
}

void test_begin_refuses_bad_arguments() {
    FileReceiver r;
    std::string sha(64, 'a');
    TEST_ASSERT_NOT_EQUAL(0, r.begin("updates/a.ota 10 " + sha, 0).size());   // not absolute
    TEST_ASSERT_NOT_EQUAL(0, r.begin("/a/../b.ota 10 " + sha, 0).size());     // climbs out
    TEST_ASSERT_NOT_EQUAL(0, r.begin("/a.ota 0 " + sha, 0).size());           // empty
    TEST_ASSERT_NOT_EQUAL(0, r.begin("/a.ota 99999999 " + sha, 0).size());    // too big
    TEST_ASSERT_NOT_EQUAL(0, r.begin("/a.ota 1x " + sha, 0).size());          // not a number
    TEST_ASSERT_NOT_EQUAL(0, r.begin("/a.ota 10 abc", 0).size());             // short checksum
    TEST_ASSERT_NOT_EQUAL(0, r.begin("/a.ota 10 " + std::string(64, 'g'), 0).size());
    TEST_ASSERT_NOT_EQUAL(0, r.begin("/a.ota 10", 0).size());
    TEST_ASSERT_TRUE(r.state() == FileReceiver::State::Idle);
}

void test_bytes_are_handed_out_one_chunk_at_a_time() {
    FileReceiver r;
    auto data = bytes(FileReceiver::kChunk * 2 + 100);
    r.begin(args("/f.bin", data), 0);

    // Everything arrives at once: only the first chunk is taken.
    TEST_ASSERT_EQUAL(FileReceiver::kChunk, r.feed(data.data(), data.size(), 1));
    TEST_ASSERT_TRUE(r.state() == FileReceiver::State::Writing);
    TEST_ASSERT_EQUAL(FileReceiver::kChunk, r.chunk().size());
    TEST_ASSERT_EQUAL(0, r.feed(data.data() + FileReceiver::kChunk, 10, 2));  // nothing more while writing

    r.chunkWritten(true, 3);
    TEST_ASSERT_TRUE(r.state() == FileReceiver::State::Receiving);
    TEST_ASSERT_EQUAL_UINT32(FileReceiver::kChunk, r.received());

    r.feed(data.data() + FileReceiver::kChunk, FileReceiver::kChunk, 4);
    r.chunkWritten(true, 5);
    // The last, short chunk is complete as soon as the announced size is reached.
    TEST_ASSERT_EQUAL(100, r.feed(data.data() + 2 * FileReceiver::kChunk, 100, 6));
    TEST_ASSERT_TRUE(r.state() == FileReceiver::State::Writing);
    TEST_ASSERT_EQUAL(100, r.chunk().size());
    TEST_ASSERT_EQUAL_UINT8(data[2 * FileReceiver::kChunk], r.chunk()[0]);

    r.chunkWritten(true, 7);
    TEST_ASSERT_TRUE(r.state() == FileReceiver::State::Verifying);
    readBack(r, data, 8);
    TEST_ASSERT_TRUE(r.state() == FileReceiver::State::Finishing);
    r.finished(true);
    TEST_ASSERT_TRUE(r.state() == FileReceiver::State::Done);
}

void test_chunk_split_across_reads() {
    FileReceiver r;
    auto data = bytes(30);
    r.begin(args("/f.bin", data), 0);
    TEST_ASSERT_EQUAL(10, r.feed(data.data(), 10, 1));
    TEST_ASSERT_TRUE(r.state() == FileReceiver::State::Receiving);
    TEST_ASSERT_EQUAL(20, r.feed(data.data() + 10, 20, 2));
    TEST_ASSERT_TRUE(r.state() == FileReceiver::State::Writing);
    TEST_ASSERT_EQUAL(30, r.chunk().size());
}

void test_wrong_checksum_fails_before_the_last_write() {
    FileReceiver r;
    auto data = bytes(50);
    r.begin(args("/f.bin", data), 0);
    data[20] ^= 1;  // corrupted on the way
    r.feed(data.data(), data.size(), 1);
    TEST_ASSERT_TRUE(r.state() == FileReceiver::State::Failed);
    TEST_ASSERT_EQUAL_STRING("checksum mismatch", r.error().c_str());
}

void test_failed_write_fails_the_transfer() {
    FileReceiver r;
    auto data = bytes(50);
    r.begin(args("/f.bin", data), 0);
    r.feed(data.data(), data.size(), 1);
    r.chunkWritten(false, 2);
    TEST_ASSERT_TRUE(r.state() == FileReceiver::State::Failed);
    TEST_ASSERT_EQUAL_STRING("write failed", r.error().c_str());
}

// The old file may be gone by then: the checked copy stays as the .part, and the error says so.
void test_failed_rename_keeps_the_part_file() {
    FileReceiver r;
    auto data = bytes(5);
    writtenAll(r, data);
    readBack(r, data);
    r.finished(false);
    TEST_ASSERT_TRUE(r.state() == FileReceiver::State::Failed);
    TEST_ASSERT_TRUE(r.partIsWhole());
    TEST_ASSERT_EQUAL_STRING("the card refused the new name: the file is kept as /f.bin.part", r.error().c_str());
}

// Only a copy checked on the card is kept: anything that fails before leaves a .part to remove.
void test_part_file_is_removed_unless_checked() {
    auto data = bytes(10);
    FileReceiver r;
    r.begin(args("/f.bin", data), 0);
    r.feed(data.data(), 4, 0);
    r.tick(FileReceiver::kTimeoutMs);
    TEST_ASSERT_TRUE(r.state() == FileReceiver::State::Failed);
    TEST_ASSERT_FALSE(r.partIsWhole());

    FileReceiver bad;
    writtenAll(bad, data);
    auto other = data;
    other[0] ^= 1;
    readBack(bad, other);
    TEST_ASSERT_TRUE(bad.state() == FileReceiver::State::Failed);
    TEST_ASSERT_FALSE(bad.partIsWhole());

    FileReceiver ok;
    writtenAll(ok, data);
    readBack(ok, data);
    ok.finished(true);
    TEST_ASSERT_TRUE(ok.state() == FileReceiver::State::Done);
    ok.reset();
    TEST_ASSERT_FALSE(ok.partIsWhole());
}

void test_silence_times_out() {
    FileReceiver r;
    auto data = bytes(FileReceiver::kChunk * 2);
    r.begin(args("/f.bin", data), 1000);
    r.tick(1000 + FileReceiver::kTimeoutMs - 1);
    TEST_ASSERT_TRUE(r.state() == FileReceiver::State::Receiving);
    r.feed(data.data(), 10, 5000);  // bytes reset the clock
    r.tick(5000 + FileReceiver::kTimeoutMs - 1);
    TEST_ASSERT_TRUE(r.state() == FileReceiver::State::Receiving);
    r.tick(5000 + FileReceiver::kTimeoutMs);
    TEST_ASSERT_TRUE(r.state() == FileReceiver::State::Failed);
    TEST_ASSERT_EQUAL_STRING("timed out", r.error().c_str());
}

void test_a_write_that_never_completes_times_out() {
    // With no card mounted, the storage task drops the job and never answers.
    FileReceiver r;
    auto data = bytes(10);
    r.begin(args("/f.bin", data), 0);
    r.feed(data.data(), data.size(), 100);
    r.tick(100 + FileReceiver::kTimeoutMs);
    TEST_ASSERT_TRUE(r.state() == FileReceiver::State::Failed);
}

void test_wanted_counts_down_within_a_chunk() {
    FileReceiver r;
    auto data = bytes(FileReceiver::kChunk + 10);
    TEST_ASSERT_EQUAL(0, r.wanted());
    r.begin(args("/f.bin", data), 0);
    TEST_ASSERT_EQUAL(FileReceiver::kChunk, r.wanted());
    r.feed(data.data(), 24, 1);
    TEST_ASSERT_EQUAL(FileReceiver::kChunk - 24, r.wanted());
    r.feed(data.data() + 24, FileReceiver::kChunk - 24, 2);
    TEST_ASSERT_EQUAL(0, r.wanted());  // writing
    r.chunkWritten(true, 3);
    TEST_ASSERT_EQUAL(10, r.wanted());  // the short last chunk
}

void test_a_rename_that_never_completes_times_out() {
    FileReceiver r;
    auto data = bytes(10);
    writtenAll(r, data, 2);
    readBack(r, data, 100);
    r.tick(100 + FileReceiver::kTimeoutMs - 1);
    TEST_ASSERT_TRUE(r.state() == FileReceiver::State::Finishing);
    r.tick(100 + FileReceiver::kTimeoutMs);
    TEST_ASSERT_TRUE(r.state() == FileReceiver::State::Failed);
    // The rename may still happen: the file is at one of the two names, and neither is removed.
    TEST_ASSERT_TRUE(r.partIsWhole());
    TEST_ASSERT_EQUAL_STRING("the rename never completed: the file is at /f.bin or /f.bin.part", r.error().c_str());
}

// A large file takes long to read back: each slice read resets the clock, a stall doesn't.
void test_read_back_times_out_only_when_it_stalls() {
    FileReceiver r;
    auto data = bytes(10);
    writtenAll(r, data, 0);
    TEST_ASSERT_TRUE(r.state() == FileReceiver::State::Verifying);
    for (uint32_t t = 1000; t <= 20000; t += 1000) {
        r.tick(t);
        r.readingBack(t);
    }
    r.tick(20000 + FileReceiver::kTimeoutMs - 1);
    TEST_ASSERT_TRUE(r.state() == FileReceiver::State::Verifying);
    r.tick(20000 + FileReceiver::kTimeoutMs);
    TEST_ASSERT_TRUE(r.state() == FileReceiver::State::Failed);
    TEST_ASSERT_EQUAL_STRING("the card's copy could not be read back", r.error().c_str());
    TEST_ASSERT_FALSE(r.partIsWhole());

    FileReceiver idle;
    idle.readingBack(0);  // only while Verifying
    TEST_ASSERT_TRUE(idle.state() == FileReceiver::State::Idle);
}

// Bytes the card took earlier and lost when its write buffer was flushed (M3: 3 KB came back as
// zeros): the sender can't resend them, so the transfer fails rather than fill the gap.
void test_card_that_lost_earlier_bytes_fails_the_transfer() {
    FileReceiver r;
    auto data = bytes(FileReceiver::kChunk + 10);
    r.begin(args("/f.bin", data), 0);
    r.feed(data.data(), data.size(), 1);
    r.chunkWritten(true, 2);
    r.feed(data.data() + FileReceiver::kChunk, 10, 3);
    r.cardLost();
    TEST_ASSERT_TRUE(r.state() == FileReceiver::State::Failed);
    TEST_ASSERT_EQUAL_STRING("the card lost bytes written before", r.error().c_str());
    TEST_ASSERT_FALSE(r.partIsWhole());

    FileReceiver idle;
    idle.cardLost();  // only while a chunk is being written
    TEST_ASSERT_TRUE(idle.state() == FileReceiver::State::Idle);
}

void test_reset_returns_to_idle() {
    FileReceiver r;
    auto data = bytes(10);
    r.begin(args("/f.bin", data), 0);
    r.reset();
    TEST_ASSERT_TRUE(r.state() == FileReceiver::State::Idle);
    TEST_ASSERT_FALSE(r.active());
}

// The received bytes can be right and the card's copy wrong: read back, it must hash the same.
void test_card_check() {
    auto data = bytes(10);
    FileReceiver r;
    writtenAll(r, data);
    TEST_ASSERT_TRUE(r.state() == FileReceiver::State::Verifying);
    readBack(r, data);
    TEST_ASSERT_TRUE(r.state() == FileReceiver::State::Finishing);
    r.finished(true);
    TEST_ASSERT_TRUE(r.state() == FileReceiver::State::Done);

    FileReceiver bad;
    writtenAll(bad, data);
    auto zeroed = data;
    zeroed[4] = 0;
    readBack(bad, zeroed);
    TEST_ASSERT_TRUE(bad.state() == FileReceiver::State::Failed);
    TEST_ASSERT_EQUAL_STRING("the copy on the card differs", bad.error().c_str());
}

// What the card holds is not the size received: said as such, before any checksum.
void test_card_check_refuses_a_copy_of_another_size() {
    auto data = bytes(10);
    FileReceiver r;
    writtenAll(r, data);
    auto shorter = data;
    shorter.pop_back();
    readBack(r, shorter);
    TEST_ASSERT_TRUE(r.state() == FileReceiver::State::Failed);
    TEST_ASSERT_EQUAL_STRING("the copy on the card is 9 B, not 10", r.error().c_str());

    FileReceiver unreadable;
    writtenAll(unreadable, data);
    unreadable.cardChecked(10, nullptr, 0);  // the file wouldn't open, or a read failed
    TEST_ASSERT_TRUE(unreadable.state() == FileReceiver::State::Failed);
    TEST_ASSERT_EQUAL_STRING("the card's copy could not be read back", unreadable.error().c_str());
    TEST_ASSERT_FALSE(unreadable.partIsWhole());
}

// No driver can skip the read-back: without it the rename is never asked for, and Done never comes.
void test_done_is_unreachable_without_the_card_check() {
    auto data = bytes(10);
    FileReceiver r;
    writtenAll(r, data);
    r.finished(true);
    TEST_ASSERT_TRUE(r.state() == FileReceiver::State::Verifying);
    r.finished(false);
    TEST_ASSERT_TRUE(r.state() == FileReceiver::State::Verifying);

    // A check before the whole file is on the card counts for nothing.
    FileReceiver early;
    auto two = bytes(FileReceiver::kChunk + 10);
    early.begin(args("/f.bin", two), 0);
    early.feed(two.data(), two.size(), 0);
    readBack(early, two);
    TEST_ASSERT_TRUE(early.state() == FileReceiver::State::Writing);
    early.chunkWritten(true, 0);
    readBack(early, two);
    TEST_ASSERT_TRUE(early.state() == FileReceiver::State::Receiving);
    early.finished(true);
    TEST_ASSERT_TRUE(early.state() == FileReceiver::State::Receiving);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_begin_accepts_path_size_and_checksum);
    RUN_TEST(test_begin_refuses_bad_arguments);
    RUN_TEST(test_bytes_are_handed_out_one_chunk_at_a_time);
    RUN_TEST(test_chunk_split_across_reads);
    RUN_TEST(test_wrong_checksum_fails_before_the_last_write);
    RUN_TEST(test_failed_write_fails_the_transfer);
    RUN_TEST(test_failed_rename_keeps_the_part_file);
    RUN_TEST(test_part_file_is_removed_unless_checked);
    RUN_TEST(test_silence_times_out);
    RUN_TEST(test_a_write_that_never_completes_times_out);
    RUN_TEST(test_wanted_counts_down_within_a_chunk);
    RUN_TEST(test_a_rename_that_never_completes_times_out);
    RUN_TEST(test_read_back_times_out_only_when_it_stalls);
    RUN_TEST(test_card_that_lost_earlier_bytes_fails_the_transfer);
    RUN_TEST(test_reset_returns_to_idle);
    RUN_TEST(test_card_check);
    RUN_TEST(test_card_check_refuses_a_copy_of_another_size);
    RUN_TEST(test_done_is_unreachable_without_the_card_check);
    return UNITY_END();
}
