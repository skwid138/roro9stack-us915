#pragma once

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <atomic>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "event_bus.h"
#include "in_use.h"
#include "key_value_store.h"
#include "play_queue.h"
#include "service.h"
#include "sound_info.h"

namespace micro_mp3 {
class Mp3Decoder;
}
namespace micro_flac {
class FLACDecoder;
}

namespace roro {

class StorageService;
namespace card {
class File;
}

// The Player Service (CONTEXT.md): plays Sound Files, a folder from the chosen one on, after the user leaves
// the Player too, and with the screen off. Notifications sound over it: the speaker mixes its channels.
//
// Its task decodes into four blocks of mono sound, each handed to the speaker once it has room (two queued at
// most), while the card is read 8 KB at a time on the storage task, one half of the input while the other is
// decoded. Each file is admitted by what its format holds (player_room.h); one that doesn't play is skipped
// with a notification. The task, its buffers and the decoders exist only while something plays or is paused.
// Where it stopped is kept in flash: Resume plays the last file from there, after a restart too.
class PlayerService : public Service {
   public:
    PlayerService(StorageService& storage, KeyValueStore& store, EventBus& bus);

    const char* name() const override { return "player"; }
    void stop() override { stopPlaying(); }
    void tick(uint32_t nowMs) override;
    uint32_t tickIntervalMs() const override { return 250; }

    enum class Mode : uint8_t { Stopped, Playing, Paused };
    struct Status {
        Mode mode = Mode::Stopped;
        std::string path, title, artist;  // title: the tag, or the file's name without its extension
        sound::Format format = sound::Format::None;
        uint32_t positionMs = 0, durationMs = 0;
        int place = 0, count = 0;  // "3/12"
        bool shuffle = false, repeat = false;
        uint32_t sampleRate = 0, bitrate = 0;
        uint8_t channels = 0, bits = 0;
        size_t memory = 0;    // what it holds now
        size_t stackLeft = 0;  // of its task, the least seen
        uint32_t underruns = 0;  // times the speaker had nothing left to play
    };
    Status status() const;
    bool active() const { return mode_.load() != Mode::Stopped; }
    bool playing() const { return mode_.load() == Mode::Playing; }

    // Plays `names` (Sound Files in `folder`, in name order) from `start`, at `fromMs`: "" or why not.
    std::string play(const std::string& folder, std::vector<std::string> names, int start, uint32_t fromMs = 0);
    // Plays a Sound File and the rest of its folder after it ("" or why not). Lists the folder: from the main loop.
    std::string playFile(const std::string& path, uint32_t fromMs = 0);
    // The last file played, where it stopped (kept across restarts): plays it on from there. "" or why not.
    std::string resume();
    bool canResume() const { return !resumePath_.empty(); }
    const std::string& resumePath() const { return resumePath_; }
    uint32_t resumeMs() const { return resumeMs_; }

    void togglePause();
    void stopPlaying();
    void next();
    void previous();  // the one before, or this one again once it has played kRestartAfterMs
    void seekBy(int32_t ms);
    void setShuffle(bool on);
    void setRepeat(bool on);
    bool shuffle() const { return shuffle_; }
    bool repeat() const { return repeat_; }

    // A folder's Sound Files and folders, in name order (folders first): false when it can't be read. Waits for
    // the storage task: from the main loop, or from a task.
    struct Entry {
        std::string name;
        bool folder = false;
    };
    static bool listFolder(StorageService& storage, const std::string& folder, std::vector<Entry>& out);
    // The same, on the storage task itself (in a job).
    static bool readFolder(const std::string& folder, std::vector<Entry>& out);

    static constexpr const char* kMusicFolder = "/music";
    static constexpr uint32_t kPausedStopMs = 10 * 60 * 1000;  // paused this long, it stops (and can be resumed)

   private:
    enum class Cmd : uint8_t { Load, Pause, Resume, Stop, Next, Previous, Seek };
    struct Command {
        Cmd cmd;
        int32_t value = 0;
    };
    struct Block {
        int16_t* data = nullptr;
        uint32_t samples = 0, rate = 0;
        uint64_t start = 0;  // its first sample in the file
        uint32_t gen = 0;    // which file (or which seek) it belongs to
    };

    static void taskEntry(void* self);
    void run();
    bool allocate();
    void release();
    void send(Cmd cmd, int32_t value = 0);
    bool take(Command& c);
    bool startTask();

    // Each: on the Player's task.
    // The queue's current file, from `fromMs`: "" or why it doesn't play. `cut`: what plays now stops (not at the
    // natural end of the one before, whose last blocks play on).
    std::string load(uint32_t fromMs, bool cut);
    void unload();
    bool seekTo(uint32_t ms);
    void requestRead(int half);
    bool waitRead();
    bool nextInput();     // the other half, once read: false at the end
    bool decodeMore();    // into the staging buffer: false at the end of the file, or on an error
    void fillBlock(int index);
    void releaseFinished();
    void handReady();
    void pauseSpeaker();
    void dropBlocks();    // a seek or another file: what is queued is not played
    uint64_t positionSamples() const;
    void notify(const std::string& text);
    void remember(bool playing);

    StorageService& storage_;
    KeyValueStore& store_;
    EventBus& bus_;

    // Shared with the main loop, under lock_.
    mutable std::mutex lock_;
    std::deque<Command> commands_;
    sound::PlayQueue queue_;
    std::string folder_;
    sound::SoundInfo info_;
    std::string path_;
    uint32_t startMs_ = 0;
    std::atomic<Mode> mode_{Mode::Stopped};
    std::atomic<bool> taskRunning_{false};
    std::atomic<uint32_t> positionMs_{0};
    std::atomic<size_t> memory_{0};
    std::atomic<size_t> stackLeft_{0};
    std::atomic<uint32_t> underruns_{0};
    bool shuffle_ = false, repeat_ = false;
    TaskHandle_t task_ = nullptr;

    // Kept in flash: where Resume starts.
    std::string resumePath_;
    uint32_t resumeMs_ = 0;
    uint32_t lastSavedMs_ = 0, pausedAtMs_ = 0;
    Mode lastMode_ = Mode::Stopped;
    std::atomic<bool> endedNaturally_{false};  // the end of the folder: nothing to resume

    // The task's own.
    std::shared_ptr<card::File> file_;
    files::InUse::Hold hold_;
    // Small pieces, not one: they fit the heap's smaller holes and leave its largest for FLAC's 32 KB.
    std::shared_ptr<uint8_t[]> input_[2];  // two halves of kInputHalf, each kept alive by a read still on its way
    std::unique_ptr<int16_t[]> blocks_[4];
    void* flacReserve_ = nullptr;  // FLAC's sample buffer, held in one piece until its decoder asks for it
    Block ring_[4];
    std::vector<int> free_, ready_, handed_;  // indexes into ring_, oldest first
    int16_t* stage_ = nullptr;  // decoded sound, mono, waiting for a block
    size_t stageLen_ = 0, stagePos_ = 0;
    std::unique_ptr<uint8_t[]> output_;  // the decoder's output (and WAV's samples made mono)
    size_t outputBytes_ = 0;
    std::unique_ptr<micro_mp3::Mp3Decoder> mp3_;
    std::unique_ptr<micro_flac::FLACDecoder> flac_;
    size_t inLen_[2] = {0, 0}, inPos_ = 0;
    int cur_ = 0;
    uint64_t readOffset_ = 0;   // the next byte to read
    bool reading_ = false;
    int readingHalf_ = 0;
    std::atomic<bool> readDone_{true};
    std::atomic<size_t> readLen_{0};
    std::atomic<uint32_t> readGen_{0};
    std::mutex jobLock_;  // a read's end against the task's own
    bool eof_ = false, flacSync_ = false, paused_ = false;
    bool fatal_ = false;     // the card, not the file: nothing more plays
    bool stopping_ = false;  // a wait ended because a stop or another file was asked for
    uint64_t decoded_ = 0;      // the next sample's place in the file, per channel
    uint32_t gen_ = 1;
    std::string loadError_;
};

}  // namespace roro
