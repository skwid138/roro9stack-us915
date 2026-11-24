#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

// WAV files: the header the Recorder writes, and the one the player reads from any uncompressed (PCM) file.
namespace roro::sound {

struct WavFormat {
    uint32_t sampleRate;
    uint16_t channels;
    uint16_t bitsPerSample;
    uint32_t bytesPerFrame() const { return uint32_t(channels) * bitsPerSample / 8; }
    uint32_t bytesPerSecond() const { return sampleRate * bytesPerFrame(); }
};

// A Recording's: 16-bit mono at 16 kHz, 32,000 bytes a second (the microphone's own rate).
constexpr WavFormat kRecordingFormat = {16000, 1, 16};

// The header the Recorder writes: 44 bytes, then the samples. Written again as the Recording grows.
constexpr size_t kWavHeaderBytes = 44;
void writeWavHeader(uint8_t out[kWavHeaderBytes], const WavFormat& format, uint32_t dataBytes);
// A Recording cut off (a crash, the card pulled) holds more than its header last said: the header that
// says all of it, from the file's size, in whole frames. For the Recorder's own files only.
void repairRecordingHeader(uint8_t out[kWavHeaderBytes], uint64_t fileBytes);

struct WavInfo {
    WavFormat format{};
    uint32_t dataOffset = 0;  // where the samples start
    uint32_t dataBytes = 0;   // how many there are, in whole frames, never past the end of the file
};

// Reads a header from the file's first bytes (`head`, `headLen` of them: chunks before the samples, such
// as LIST, are skipped while they're in it). "" if it plays, or why not, in words for the screen. The size
// of the samples is what the header says, but never past the end of the file, and the rest of the file
// when it says none. Chunks after the samples (some PC files have them) are left out.
std::string readWavHeader(const uint8_t* head, size_t headLen, uint64_t fileBytes, WavInfo& out);

// How long it plays, in milliseconds.
uint32_t durationMs(const WavInfo& w);

}  // namespace roro::sound
