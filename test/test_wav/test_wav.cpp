#include <unity.h>

#include <cstring>
#include <string>
#include <vector>

#include "wav.h"

using namespace roro::sound;

void setUp() {}
void tearDown() {}

namespace {
uint32_t le32(const uint8_t* p) { return p[0] | p[1] << 8 | p[2] << 16 | uint32_t(p[3]) << 24; }
uint16_t le16(const uint8_t* p) { return p[0] | p[1] << 8; }

// A file's first bytes: RIFF, then the chunks given, as a header reader sees them.
std::vector<uint8_t> riff(std::initializer_list<std::vector<uint8_t>> chunks) {
    std::vector<uint8_t> out = {'R', 'I', 'F', 'F', 0, 0, 0, 0, 'W', 'A', 'V', 'E'};
    for (const auto& c : chunks) out.insert(out.end(), c.begin(), c.end());
    return out;
}
std::vector<uint8_t> chunk(const char id[4], std::vector<uint8_t> body) {
    std::vector<uint8_t> out(id, id + 4);
    uint32_t n = body.size();
    for (int i = 0; i < 4; ++i) out.push_back(n >> (8 * i));
    out.insert(out.end(), body.begin(), body.end());
    if (n & 1) out.push_back(0);  // chunks are padded to an even length
    return out;
}
std::vector<uint8_t> fmt(uint16_t tag, uint16_t channels, uint32_t rate, uint16_t bits) {
    uint16_t align = channels * bits / 8;
    uint32_t byteRate = rate * align;
    std::vector<uint8_t> b = {uint8_t(tag), uint8_t(tag >> 8), uint8_t(channels), uint8_t(channels >> 8)};
    for (int i = 0; i < 4; ++i) b.push_back(rate >> (8 * i));
    for (int i = 0; i < 4; ++i) b.push_back(byteRate >> (8 * i));
    b.push_back(align), b.push_back(align >> 8), b.push_back(bits), b.push_back(bits >> 8);
    return chunk("fmt ", b);
}
std::vector<uint8_t> dataHeader(uint32_t size) {
    std::vector<uint8_t> out = {'d', 'a', 't', 'a'};
    for (int i = 0; i < 4; ++i) out.push_back(size >> (8 * i));
    return out;
}
}  // namespace

// A Recording's header: 16-bit mono at 16 kHz, its sizes from the data written so far.
void test_a_recordings_header() {
    uint8_t h[kWavHeaderBytes];
    writeWavHeader(h, kRecordingFormat, 32000);
    TEST_ASSERT_EQUAL_MEMORY("RIFF", h, 4);
    TEST_ASSERT_EQUAL_UINT32(36 + 32000, le32(h + 4));
    TEST_ASSERT_EQUAL_MEMORY("WAVEfmt ", h + 8, 8);
    TEST_ASSERT_EQUAL_UINT32(16, le32(h + 16));
    TEST_ASSERT_EQUAL_UINT16(1, le16(h + 20));      // PCM
    TEST_ASSERT_EQUAL_UINT16(1, le16(h + 22));      // mono
    TEST_ASSERT_EQUAL_UINT32(16000, le32(h + 24));  // Hz
    TEST_ASSERT_EQUAL_UINT32(32000, le32(h + 28));  // bytes a second
    TEST_ASSERT_EQUAL_UINT16(2, le16(h + 32));      // bytes a frame
    TEST_ASSERT_EQUAL_UINT16(16, le16(h + 34));
    TEST_ASSERT_EQUAL_MEMORY("data", h + 36, 4);
    TEST_ASSERT_EQUAL_UINT32(32000, le32(h + 40));
}

// What it writes, it reads back.
void test_its_own_header_reads_back() {
    uint8_t h[kWavHeaderBytes];
    writeWavHeader(h, kRecordingFormat, 64000);
    WavInfo w;
    TEST_ASSERT_EQUAL_STRING("", readWavHeader(h, sizeof h, kWavHeaderBytes + 64000, w).c_str());
    TEST_ASSERT_EQUAL_UINT32(16000, w.format.sampleRate);
    TEST_ASSERT_EQUAL_UINT16(1, w.format.channels);
    TEST_ASSERT_EQUAL_UINT16(16, w.format.bitsPerSample);
    TEST_ASSERT_EQUAL_UINT32(44, w.dataOffset);
    TEST_ASSERT_EQUAL_UINT32(64000, w.dataBytes);
    TEST_ASSERT_EQUAL_UINT32(2000, durationMs(w));
}

// A file from a PC: other chunks before the data (LIST, an odd-sized one padded), stereo, 44.1 kHz.
void test_other_chunks_before_the_data_are_skipped() {
    auto f = riff({fmt(1, 2, 44100, 16), chunk("LIST", {'I', 'N', 'F', 'O', 'x'}), dataHeader(176400)});
    WavInfo w;
    TEST_ASSERT_EQUAL_STRING("", readWavHeader(f.data(), f.size(), f.size() + 176400, w).c_str());
    TEST_ASSERT_EQUAL_UINT16(2, w.format.channels);
    TEST_ASSERT_EQUAL_UINT32(44100, w.format.sampleRate);
    TEST_ASSERT_EQUAL_UINT32(f.size(), w.dataOffset);
    TEST_ASSERT_EQUAL_UINT32(1000, durationMs(w));
}

// A Recording cut off before its header was last written (a crash, the card pulled) holds more than its
// header says: its header is rewritten from the file's size at the next start. A header that says no
// samples at all (cut off before its first rewrite) plays to the end of the file.
void test_a_cut_off_recording_is_repaired_from_its_size() {
    uint8_t h[kWavHeaderBytes];
    writeWavHeader(h, kRecordingFormat, 16000);  // last written 0.5 s in; 3 s are in the file
    WavInfo w;
    TEST_ASSERT_EQUAL_STRING("", readWavHeader(h, sizeof h, kWavHeaderBytes + 96001, w).c_str());
    TEST_ASSERT_EQUAL_UINT32(16000, w.dataBytes);  // as any player would read it
    repairRecordingHeader(h, kWavHeaderBytes + 96001);
    TEST_ASSERT_EQUAL_STRING("", readWavHeader(h, sizeof h, kWavHeaderBytes + 96001, w).c_str());
    TEST_ASSERT_EQUAL_UINT32(96000, w.dataBytes);  // whole frames: the odd byte left out
    writeWavHeader(h, kRecordingFormat, 0);
    TEST_ASSERT_EQUAL_STRING("", readWavHeader(h, sizeof h, kWavHeaderBytes + 3200, w).c_str());
    TEST_ASSERT_EQUAL_UINT32(3200, w.dataBytes);
}

// A header that says more than the file holds (a copy cut short): no more than is there, whole frames.
void test_a_data_size_past_the_end_is_cut_to_the_file() {
    auto f = riff({fmt(1, 2, 8000, 16), dataHeader(1000000)});
    WavInfo w;
    TEST_ASSERT_EQUAL_STRING("", readWavHeader(f.data(), f.size(), f.size() + 1003, w).c_str());
    TEST_ASSERT_EQUAL_UINT32(1000, w.dataBytes);  // 1003 cut to whole 4-byte frames
}

void test_what_it_refuses_says_why() {
    WavInfo w;
    auto adpcm = riff({fmt(0x11, 1, 16000, 4), dataHeader(10)});
    TEST_ASSERT_EQUAL_STRING("Compressed sound: only uncompressed (PCM) WAV files play",
                             readWavHeader(adpcm.data(), adpcm.size(), adpcm.size() + 10, w).c_str());
    auto deep = riff({fmt(1, 1, 16000, 24), dataHeader(30)});
    TEST_ASSERT_EQUAL_STRING("24-bit sound: only 8- and 16-bit play", readWavHeader(deep.data(), deep.size(), deep.size() + 30, w).c_str());
    auto many = riff({fmt(1, 6, 16000, 16), dataHeader(12)});
    TEST_ASSERT_EQUAL_STRING("6 channels: only mono and stereo play", readWavHeader(many.data(), many.size(), many.size() + 12, w).c_str());
    auto fast = riff({fmt(1, 1, 96000, 16), dataHeader(2)});
    TEST_ASSERT_EQUAL_STRING("96000 Hz: up to 48000 Hz plays", readWavHeader(fast.data(), fast.size(), fast.size() + 2, w).c_str());
    const uint8_t text[] = "Hello, this is not a sound at all, just text in a file";
    TEST_ASSERT_EQUAL_STRING("Not a WAV file", readWavHeader(text, sizeof text, sizeof text, w).c_str());
    auto noData = riff({fmt(1, 1, 16000, 16)});
    TEST_ASSERT_EQUAL_STRING("Not a WAV file", readWavHeader(noData.data(), noData.size(), noData.size(), w).c_str());
}

// 8-bit mono, the smallest a PC writes.
void test_eight_bit_mono_plays() {
    auto f = riff({fmt(1, 1, 11025, 8), dataHeader(11025)});
    WavInfo w;
    TEST_ASSERT_EQUAL_STRING("", readWavHeader(f.data(), f.size(), f.size() + 11025, w).c_str());
    TEST_ASSERT_EQUAL_UINT16(8, w.format.bitsPerSample);
    TEST_ASSERT_EQUAL_UINT32(1000, durationMs(w));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_a_recordings_header);
    RUN_TEST(test_its_own_header_reads_back);
    RUN_TEST(test_other_chunks_before_the_data_are_skipped);
    RUN_TEST(test_a_cut_off_recording_is_repaired_from_its_size);
    RUN_TEST(test_a_data_size_past_the_end_is_cut_to_the_file);
    RUN_TEST(test_what_it_refuses_says_why);
    RUN_TEST(test_eight_bit_mono_plays);
    return UNITY_END();
}
