#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>

// What the Player knows of a Sound File before decoding it: its format, its tags, how long it plays, where
// its sound starts, and where to read from to play from a given moment.
namespace roro::sound {

enum class Format : uint8_t { None, Wav, Mp3, Flac };

// By the name's extension, in any case: .wav, .mp3, .flac. None for anything else.
Format formatOf(const std::string& name);
const char* formatName(Format f);  // "WAV", "MP3", "FLAC"

// Reads up to `len` bytes at `offset` into `buf`: how many it read, fewer at the end of the file.
using ReadAt = std::function<size_t(uint64_t offset, uint8_t* buf, size_t len)>;

// The highest sample rate that plays: the speaker's own (CONTEXT.md, Player).
constexpr uint32_t kHighestRate = 48000;

struct SoundInfo {
    Format format = Format::None;
    std::string title, artist;  // from the tags, UTF-8; empty when the file has none
    uint32_t sampleRate = 0;
    uint8_t channels = 0;
    uint8_t bits = 0;            // per sample, as stored (MP3: 16, what the decoder gives)
    uint64_t totalSamples = 0;   // per channel; 0 when unknown (then the length is the bitrate's estimate)
    uint64_t audioStart = 0;     // the byte the sound starts at: the first frame, or the first sample
    uint64_t audioEnd = 0;       // the byte after its end (a trailing ID3v1 tag or WAV chunk left out)
    uint32_t bytesPerFrame = 0;  // WAV: a frame of samples, every channel
    uint32_t bitrate = 0;        // MP3: bits a second, the first frame's, or the average from a Xing header
    uint32_t samplesPerFrame = 0;  // MP3: 1152 (MPEG 1) or 576
    bool toc = false;            // MP3: the Xing header's table of contents, for seeking a VBR file
    uint8_t tocBytes[100] = {};
    uint8_t streamInfo[34] = {};  // FLAC: given back to the decoder after a seek
    uint32_t blockSize = 0;       // FLAC: every frame's samples, 0 when they vary
    uint32_t maxBlockSize = 0;    // FLAC: what the decoder's buffers are made for

    uint32_t durationMs() const;
};

// Reads what it can from the file (`fileBytes` long). "" when it plays, or why not, in words for the screen.
std::string readSoundInfo(Format format, const ReadAt& read, uint64_t fileBytes, SoundInfo& out);

// Where to read from to play from `ms` on: exact for WAV (a whole frame), from the Xing table or the bitrate for
// MP3 (the decoder finds the next frame), in proportion for FLAC (the next frame found says where it is exactly).
uint64_t seekByte(const SoundInfo& info, uint32_t ms);

// FLAC: is there a frame header at `p` (`n` bytes, 16 suffice)? Its CRC-8 is checked: a match is a frame, not
// sound that happens to look like one. Its first sample, counted per channel, in `sample`.
bool flacFrameAt(const uint8_t* p, size_t n, const SoundInfo& info, uint64_t& sample);

// A length as the Player shows it: "0:07", "3:42", "1:02:03".
std::string lengthText(uint32_t ms);

}  // namespace roro::sound
