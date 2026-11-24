#include "wav.h"

#include <cstring>

namespace roro::sound {

namespace {
void put32(uint8_t* p, uint32_t v) {
    for (int i = 0; i < 4; ++i) p[i] = static_cast<uint8_t>(v >> (8 * i));
}
void put16(uint8_t* p, uint16_t v) { p[0] = static_cast<uint8_t>(v), p[1] = static_cast<uint8_t>(v >> 8); }
uint32_t get32(const uint8_t* p) { return p[0] | p[1] << 8 | p[2] << 16 | uint32_t(p[3]) << 24; }
uint16_t get16(const uint8_t* p) { return static_cast<uint16_t>(p[0] | p[1] << 8); }
constexpr uint16_t kPcm = 1;
constexpr uint32_t kHighestRate = 48000;
}  // namespace

void writeWavHeader(uint8_t out[kWavHeaderBytes], const WavFormat& f, uint32_t dataBytes) {
    std::memcpy(out, "RIFF", 4);
    put32(out + 4, 36 + dataBytes);
    std::memcpy(out + 8, "WAVEfmt ", 8);
    put32(out + 16, 16);
    put16(out + 20, kPcm);
    put16(out + 22, f.channels);
    put32(out + 24, f.sampleRate);
    put32(out + 28, f.bytesPerSecond());
    put16(out + 32, static_cast<uint16_t>(f.bytesPerFrame()));
    put16(out + 34, f.bitsPerSample);
    std::memcpy(out + 36, "data", 4);
    put32(out + 40, dataBytes);
}

void repairRecordingHeader(uint8_t out[kWavHeaderBytes], uint64_t fileBytes) {
    uint64_t bytes = fileBytes > kWavHeaderBytes ? fileBytes - kWavHeaderBytes : 0;
    bytes -= bytes % kRecordingFormat.bytesPerFrame();
    writeWavHeader(out, kRecordingFormat, static_cast<uint32_t>(bytes > UINT32_MAX - 36 ? UINT32_MAX - 36 : bytes));
}

std::string readWavHeader(const uint8_t* head, size_t len, uint64_t fileBytes, WavInfo& out) {
    out = WavInfo{};
    if (len < 12 || std::memcmp(head, "RIFF", 4) != 0 || std::memcmp(head + 8, "WAVE", 4) != 0) return "Not a WAV file";
    bool haveFormat = false;
    for (size_t at = 12; at + 8 <= len;) {
        const uint8_t* c = head + at;
        uint32_t size = get32(c + 4);
        if (std::memcmp(c, "fmt ", 4) == 0) {
            if (size < 16 || at + 8 + 16 > len) return "Not a WAV file";
            uint16_t tag = get16(c + 8);
            out.format.channels = get16(c + 10);
            out.format.sampleRate = get32(c + 12);
            out.format.bitsPerSample = get16(c + 22);
            if (tag != kPcm) return "Compressed sound: only uncompressed (PCM) WAV files play";
            if (out.format.bitsPerSample != 8 && out.format.bitsPerSample != 16)
                return std::to_string(out.format.bitsPerSample) + "-bit sound: only 8- and 16-bit play";
            if (out.format.channels != 1 && out.format.channels != 2)
                return std::to_string(out.format.channels) + " channels: only mono and stereo play";
            if (out.format.sampleRate == 0 || out.format.sampleRate > kHighestRate)
                return std::to_string(out.format.sampleRate) + " Hz: up to 48000 Hz plays";
            haveFormat = true;
        } else if (std::memcmp(c, "data", 4) == 0) {
            if (!haveFormat) return "Not a WAV file";
            out.dataOffset = static_cast<uint32_t>(at + 8);
            uint64_t inFile = fileBytes > out.dataOffset ? fileBytes - out.dataOffset : 0;
            uint64_t bytes = size == 0 || size > inFile ? inFile : size;
            bytes -= bytes % out.format.bytesPerFrame();
            out.dataBytes = static_cast<uint32_t>(bytes > UINT32_MAX ? UINT32_MAX : bytes);
            return "";
        }
        at += 8 + size + (size & 1);  // chunks are padded to an even length
    }
    return "Not a WAV file";
}

uint32_t durationMs(const WavInfo& w) {
    uint32_t perSecond = w.format.bytesPerSecond();
    return perSecond ? static_cast<uint32_t>(uint64_t(w.dataBytes) * 1000 / perSecond) : 0;
}

}  // namespace roro::sound
