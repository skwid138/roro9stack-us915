#include <unity.h>

#include <cstring>
#include <string>
#include <vector>

#include "sound_info.h"
#include "wav.h"

using namespace roro::sound;

void setUp() {}
void tearDown() {}

using Bytes = std::vector<uint8_t>;

static ReadAt reader(const Bytes& file) {
    return [&file](uint64_t off, uint8_t* buf, size_t len) -> size_t {
        if (off >= file.size()) return 0;
        size_t n = std::min<size_t>(len, file.size() - off);
        std::memcpy(buf, file.data() + off, n);
        return n;
    };
}

static void put(Bytes& b, const std::string& s) { b.insert(b.end(), s.begin(), s.end()); }
static void be32(Bytes& b, uint32_t v) { for (int i = 3; i >= 0; i--) b.push_back(uint8_t(v >> (8 * i))); }
static void le32(Bytes& b, uint32_t v) { for (int i = 0; i < 4; i++) b.push_back(uint8_t(v >> (8 * i))); }
static void syncsafe(Bytes& b, uint32_t v) { for (int i = 3; i >= 0; i--) b.push_back(uint8_t((v >> (7 * i)) & 0x7F)); }

// An ID3v2.3 tag: the title in ISO-8859-1, the artist in UTF-16 with a byte-order mark.
static Bytes id3() {
    Bytes frames;
    put(frames, "TIT2");
    std::string title = "Caf\xE9";  // é in ISO-8859-1
    be32(frames, uint32_t(1 + title.size()));
    frames.push_back(0), frames.push_back(0);
    frames.push_back(0);
    put(frames, title);
    put(frames, "TPE1");
    Bytes artist = {1, 0xFF, 0xFE, 'A', 0, 'n', 0, 'n', 0};  // "Ann", little-endian
    be32(frames, uint32_t(artist.size()));
    frames.push_back(0), frames.push_back(0);
    frames.insert(frames.end(), artist.begin(), artist.end());
    frames.insert(frames.end(), 20, 0);  // padding
    Bytes tag;
    put(tag, "ID3");
    tag.push_back(3), tag.push_back(0), tag.push_back(0);
    syncsafe(tag, uint32_t(frames.size()));
    tag.insert(tag.end(), frames.begin(), frames.end());
    return tag;
}

// MPEG 1 Layer III, 128 kbit/s, 44.1 kHz, stereo: 417 bytes a frame.
static Bytes mp3Frames(int count, bool xing = false) {
    Bytes b;
    for (int i = 0; i < count; i++) {
        size_t start = b.size();
        b.push_back(0xFF), b.push_back(0xFB), b.push_back(0x90), b.push_back(0x00);
        b.resize(start + 417, 0);
        if (i == 0 && xing) {
            size_t x = start + 4 + 32;
            std::memcpy(&b[x], "Xing", 4);
            b[x + 7] = 1 | 4;  // frames, table
            b[x + 8] = 0, b[x + 9] = 0, b[x + 10] = 0x03, b[x + 11] = 0xE8;  // 1000 frames
            for (int t = 0; t < 100; t++) b[x + 12 + t] = uint8_t(t * 2);  // the first half of the bytes for every percent
        }
    }
    return b;
}

void test_formats_by_name() {
    TEST_ASSERT_EQUAL(int(Format::Mp3), int(formatOf("/music/Song.MP3")));
    TEST_ASSERT_EQUAL(int(Format::Flac), int(formatOf("a.flac")));
    TEST_ASSERT_EQUAL(int(Format::Wav), int(formatOf("rec.wav")));
    TEST_ASSERT_EQUAL(int(Format::None), int(formatOf("notes.txt")));
    TEST_ASSERT_EQUAL(int(Format::None), int(formatOf("README")));
}

void test_an_mp3_with_id3_tags() {
    Bytes file = id3();
    size_t tag = file.size();
    Bytes frames = mp3Frames(10);
    file.insert(file.end(), frames.begin(), frames.end());
    SoundInfo info;
    TEST_ASSERT_EQUAL_STRING("", readSoundInfo(Format::Mp3, reader(file), file.size(), info).c_str());
    TEST_ASSERT_EQUAL_STRING("Caf\xC3\xA9", info.title.c_str());  // as UTF-8
    TEST_ASSERT_EQUAL_STRING("Ann", info.artist.c_str());
    TEST_ASSERT_EQUAL(tag, info.audioStart);
    TEST_ASSERT_EQUAL(44100, info.sampleRate);
    TEST_ASSERT_EQUAL(2, info.channels);
    TEST_ASSERT_EQUAL(128000, info.bitrate);
    // 4170 bytes at 16 KB/s: 260 ms, from the bitrate
    TEST_ASSERT_UINT32_WITHIN(5, 260, info.durationMs());
}

void test_an_mp3s_xing_header_gives_length_and_seeking() {
    Bytes file = mp3Frames(20, true);
    SoundInfo info;
    TEST_ASSERT_EQUAL_STRING("", readSoundInfo(Format::Mp3, reader(file), file.size(), info).c_str());
    TEST_ASSERT_TRUE(info.toc);
    TEST_ASSERT_EQUAL(1000 * 1152, info.totalSamples);
    TEST_ASSERT_UINT32_WITHIN(2, 26122, info.durationMs());  // 1000 frames of 1152 at 44.1 kHz
    // Half way through: the table says byte 100/256 of the sound
    uint64_t at = seekByte(info, info.durationMs() / 2);
    TEST_ASSERT_UINT64_WITHIN(20, file.size() * 100 / 256, at);
}

void test_an_id3v1_tag_at_the_end_is_not_sound() {
    Bytes file = mp3Frames(4);
    size_t end = file.size();
    Bytes v1(128, 0);
    std::memcpy(v1.data(), "TAG", 3);
    std::memcpy(&v1[3], "Old title", 9);
    std::memcpy(&v1[33], "Old artist", 10);
    file.insert(file.end(), v1.begin(), v1.end());
    SoundInfo info;
    TEST_ASSERT_EQUAL_STRING("", readSoundInfo(Format::Mp3, reader(file), file.size(), info).c_str());
    TEST_ASSERT_EQUAL(end, info.audioEnd);
    TEST_ASSERT_EQUAL_STRING("Old title", info.title.c_str());
    TEST_ASSERT_EQUAL_STRING("Old artist", info.artist.c_str());
}

void test_what_is_not_an_mp3() {
    Bytes file(5000, 0x55);
    SoundInfo info;
    TEST_ASSERT_EQUAL_STRING("Not an MP3 this plays (only MPEG Layer III)", readSoundInfo(Format::Mp3, reader(file), file.size(), info).c_str());
}

static Bytes flacFile(uint32_t rate, int channels, int bits, bool withPicture) {
    Bytes b;
    put(b, "fLaC");
    b.push_back(0), b.push_back(0), b.push_back(0), b.push_back(34);  // STREAMINFO
    Bytes si(34, 0);
    si[0] = 0x10, si[1] = 0x00, si[2] = 0x10, si[3] = 0x00;  // blocks of 4096
    si[10] = uint8_t(rate >> 12), si[11] = uint8_t(rate >> 4);
    si[12] = uint8_t((rate & 0x0F) << 4 | (channels - 1) << 1 | ((bits - 1) >> 4));
    si[13] = uint8_t(((bits - 1) & 0x0F) << 4);
    uint32_t total = rate * 10;  // ten seconds
    si[14] = uint8_t(total >> 24), si[15] = uint8_t(total >> 16), si[16] = uint8_t(total >> 8), si[17] = uint8_t(total);
    b.insert(b.end(), si.begin(), si.end());
    if (withPicture) {  // a picture first, as some files have: skipped by its length
        b.push_back(6), b.push_back(0), b.push_back(0x40), b.push_back(0);  // 16 KB
        b.insert(b.end(), 0x4000, 0xAB);
    }
    Bytes vc;
    le32(vc, 3), put(vc, "abc");
    le32(vc, 2);
    std::string t = "title=Night Song", a = "ARTIST=Ann";
    le32(vc, uint32_t(t.size())), put(vc, t);
    le32(vc, uint32_t(a.size())), put(vc, a);
    b.push_back(0x84), b.push_back(0), b.push_back(0), b.push_back(uint8_t(vc.size()));  // last block
    b.insert(b.end(), vc.begin(), vc.end());
    b.insert(b.end(), 1000, 0);  // frames
    return b;
}

void test_a_flac_file() {
    Bytes file = flacFile(44100, 2, 16, true);
    SoundInfo info;
    TEST_ASSERT_EQUAL_STRING("", readSoundInfo(Format::Flac, reader(file), file.size(), info).c_str());
    TEST_ASSERT_EQUAL_STRING("Night Song", info.title.c_str());
    TEST_ASSERT_EQUAL_STRING("Ann", info.artist.c_str());
    TEST_ASSERT_EQUAL(44100, info.sampleRate);
    TEST_ASSERT_EQUAL(2, info.channels);
    TEST_ASSERT_EQUAL(16, info.bits);
    TEST_ASSERT_EQUAL(4096, info.blockSize);
    TEST_ASSERT_EQUAL(10000, info.durationMs());
    TEST_ASSERT_EQUAL(file.size() - 1000, info.audioStart);
}

void test_what_flac_refuses() {
    SoundInfo info;
    Bytes hi = flacFile(96000, 2, 24, false);
    TEST_ASSERT_EQUAL_STRING("Over 48 kHz: it doesn't play", readSoundInfo(Format::Flac, reader(hi), hi.size(), info).c_str());
    Bytes many = flacFile(48000, 6, 16, false);
    TEST_ASSERT_EQUAL_STRING("Only mono or stereo plays", readSoundInfo(Format::Flac, reader(many), many.size(), info).c_str());
    Bytes junk(100, 0);
    TEST_ASSERT_EQUAL_STRING("Not a FLAC file", readSoundInfo(Format::Flac, reader(junk), junk.size(), info).c_str());
}

static uint8_t crc8(const Bytes& b) {
    uint8_t c = 0;
    for (uint8_t x : b) {
        c ^= x;
        for (int i = 0; i < 8; i++) c = uint8_t(c & 0x80 ? (c << 1) ^ 7 : c << 1);
    }
    return c;
}

// A frame's header says which frame it is: with blocks of 4096, frame 70 starts at sample 286720.
void test_a_flac_frame_says_where_it_is() {
    SoundInfo info;
    info.blockSize = 4096;
    Bytes h = {0xFF, 0xF8, 0xC9, 0x18, 70};  // blocks of 4096, 44.1 kHz, stereo, 16 bits, frame 70
    h.push_back(crc8(h));
    uint64_t sample = 0;
    TEST_ASSERT_TRUE(flacFrameAt(h.data(), h.size(), info, sample));
    TEST_ASSERT_EQUAL(70 * 4096, sample);
    Bytes big = {0xFF, 0xF8, 0xC9, 0x18, 0xC4, 0x80};  // frame 256, in two bytes
    big.push_back(crc8(big));
    TEST_ASSERT_TRUE(flacFrameAt(big.data(), big.size(), info, sample));
    TEST_ASSERT_EQUAL(256 * 4096, sample);
    h.back() ^= 1;  // the CRC wrong: sound that looks like a header
    TEST_ASSERT_FALSE(flacFrameAt(h.data(), h.size(), info, sample));
}

void test_a_wav_file_and_its_info_tags() {
    Bytes b;
    put(b, "RIFF"), le32(b, 0), put(b, "WAVE");
    put(b, "fmt "), le32(b, 16);
    b.push_back(1), b.push_back(0), b.push_back(2), b.push_back(0);  // PCM, stereo
    le32(b, 22050), le32(b, 22050 * 4);
    b.push_back(4), b.push_back(0), b.push_back(16), b.push_back(0);
    Bytes list;
    put(list, "INFO");
    put(list, "INAM"), le32(list, 6), put(list, "Hello"), list.push_back(0);
    put(list, "IART"), le32(list, 3), put(list, "Bob"), list.push_back(0);  // padded to even
    put(b, "LIST"), le32(b, uint32_t(list.size()));
    b.insert(b.end(), list.begin(), list.end());
    put(b, "data"), le32(b, 22050 * 4 * 2);
    size_t start = b.size();
    b.resize(start + 22050 * 4 * 2, 0);
    SoundInfo info;
    TEST_ASSERT_EQUAL_STRING("", readSoundInfo(Format::Wav, reader(b), b.size(), info).c_str());
    TEST_ASSERT_EQUAL_STRING("Hello", info.title.c_str());
    TEST_ASSERT_EQUAL_STRING("Bob", info.artist.c_str());
    TEST_ASSERT_EQUAL(2000, info.durationMs());
    TEST_ASSERT_EQUAL(start, info.audioStart);
    TEST_ASSERT_EQUAL(start + 22050 * 4, seekByte(info, 1000));  // exact, a whole frame
}

void test_lengths_as_the_player_shows_them() {
    TEST_ASSERT_EQUAL_STRING("0:00", lengthText(400).c_str());
    TEST_ASSERT_EQUAL_STRING("0:07", lengthText(7999).c_str());
    TEST_ASSERT_EQUAL_STRING("3:42", lengthText(222000).c_str());
    TEST_ASSERT_EQUAL_STRING("1:02:03", lengthText(3723000).c_str());
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_formats_by_name);
    RUN_TEST(test_an_mp3_with_id3_tags);
    RUN_TEST(test_an_mp3s_xing_header_gives_length_and_seeking);
    RUN_TEST(test_an_id3v1_tag_at_the_end_is_not_sound);
    RUN_TEST(test_what_is_not_an_mp3);
    RUN_TEST(test_a_flac_file);
    RUN_TEST(test_what_flac_refuses);
    RUN_TEST(test_a_flac_frame_says_where_it_is);
    RUN_TEST(test_a_wav_file_and_its_info_tags);
    RUN_TEST(test_lengths_as_the_player_shows_them);
    return UNITY_END();
}
