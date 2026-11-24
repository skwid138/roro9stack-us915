#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

#include "sound_info.h"

// What the Player Service holds while it plays a Sound File, by format: memory admission for each file.
namespace roro::sound {

constexpr size_t kInputHalf = 8192;     // the file is read 8 KB at a time, into one half while the other is decoded
constexpr size_t kBlockSamples = 2048;  // a block of sound for the speaker: mono, 16-bit, 46 ms at 44.1 kHz
constexpr int kBlocks = 4;              // two with the speaker, one ready, one being filled
constexpr size_t kPlayerStack = 6144;   // the Player's task (MP3's decoder takes about 5 KB of it)
constexpr size_t kMp3State = 23 * 1024;  // micro-mp3: its state and its own input buffer
constexpr size_t kMp3Output = 4608;      // a frame, 1152 samples, in stereo

// What playing this file holds, in all: the buffers, the task, and the decoder's own.
size_t playerBytes(const SoundInfo& info);
// The largest of those in one piece (FLAC's sample buffer, or the input).
size_t largestPiece(const SoundInfo& info);
// "" when it fits, or the counts for a refusal: "38 KB free, 60 needed", "the largest free block is 20 KB, 32 needed".
// `margin`: what else may move meanwhile (memory::kMargin).
std::string playerShortfall(size_t freeBytes, size_t largestBlock, const SoundInfo& info, size_t margin);

}  // namespace roro::sound
