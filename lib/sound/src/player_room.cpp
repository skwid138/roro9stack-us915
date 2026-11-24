#include "player_room.h"

#include <algorithm>

namespace roro::sound {

namespace {
size_t flacSamples(const SoundInfo& i) { return size_t(i.maxBlockSize) * i.channels * 4; }  // the decoder's, 32-bit
size_t flacOutput(const SoundInfo& i) { return size_t(i.maxBlockSize) * i.channels * ((i.bits + 7) / 8); }
}  // namespace

size_t playerBytes(const SoundInfo& info) {
    size_t common = 2 * kInputHalf + kBlocks * kBlockSamples * 2 + kPlayerStack;
    switch (info.format) {
        case Format::Mp3: return common + kMp3State + kMp3Output;
        case Format::Flac: return common + flacSamples(info) + flacOutput(info) + 1024;  // its object and metadata
        default: return common + kMp3Output;  // WAV: its samples made mono there, as MP3's frames are
    }
}

size_t largestPiece(const SoundInfo& info) {
    size_t most = std::max(kInputHalf, kBlockSamples * 2);
    if (info.format == Format::Mp3) most = std::max(most, kMp3State);
    if (info.format == Format::Flac) most = std::max({most, flacSamples(info), flacOutput(info)});
    return most;
}

std::string playerShortfall(size_t freeBytes, size_t largestBlock, const SoundInfo& info, size_t margin) {
    size_t need = playerBytes(info) + margin, piece = largestPiece(info);
    if (freeBytes < need) return std::to_string(freeBytes / 1024) + " KB free, " + std::to_string((need + 1023) / 1024) + " needed";
    if (largestBlock < piece)
        return "the largest free block is " + std::to_string(largestBlock / 1024) + " KB, " + std::to_string((piece + 1023) / 1024) + " needed";
    return "";
}

}  // namespace roro::sound
