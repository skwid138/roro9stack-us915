#include "services/player_service.h"

#include <M5Unified.h>
#include <esp_heap_caps.h>
#include <esp_random.h>

#include <algorithm>
#include <cctype>
#include <cstring>

#include "file_names.h"
#include "memory_room.h"
#include "micro_flac/flac_decoder.h"
#include "micro_mp3/mp3_decoder.h"
#include "platform/audio.h"
#include "platform/card.h"
#include "platform/clock.h"
#include "platform/console.h"
#include "platform/memory_holders.h"
#include "player_room.h"
#include "services/storage_service.h"

namespace roro {

using namespace sound;

namespace {
constexpr int kChannel = audio::kPlayerChannel;
constexpr uint32_t kSaveEveryMs = 15000;  // where it is, kept in flash while it plays
constexpr size_t kMostEntries = 1000;     // listed in a folder
constexpr const char* kKeyPath = "pl_path";
constexpr const char* kKeyMs = "pl_ms";
constexpr const char* kKeyShuffle = "pl_shuffle";
constexpr const char* kKeyRepeat = "pl_repeat";

bool lessNoCase(const std::string& a, const std::string& b) {
    return std::lexicographical_compare(a.begin(), a.end(), b.begin(), b.end(), [](char x, char y) {
        return std::tolower(static_cast<unsigned char>(x)) < std::tolower(static_cast<unsigned char>(y));
    });
}

std::string withoutExtension(const std::string& name) {
    size_t dot = name.rfind('.');
    return dot == std::string::npos || dot == 0 ? name : name.substr(0, dot);
}

size_t freeInternal() { return heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT); }
size_t largestInternal() { return heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT); }
}  // namespace

PlayerService::PlayerService(StorageService& storage, KeyValueStore& store, EventBus& bus)
    : storage_(storage), store_(store), bus_(bus) {
    int32_t v = 0;
    store_.getString(kKeyPath, resumePath_);
    if (store_.getInt(kKeyMs, v) && v > 0) resumeMs_ = uint32_t(v);
    if (store_.getInt(kKeyShuffle, v)) shuffle_ = v != 0;
    if (store_.getInt(kKeyRepeat, v)) repeat_ = v != 0;
    free_.reserve(4), ready_.reserve(4), handed_.reserve(4);
}

// ---- The main loop's side ----

bool PlayerService::readFolder(const std::string& folder, std::vector<Entry>& out) {
    out.clear();
    card::File dir = card::open(folder.c_str());
    if (!dir || !dir.isDirectory()) return false;
    for (card::File f = dir.openNextFile(); f && out.size() < kMostEntries; f = dir.openNextFile()) {
        std::string name = f.name();
        if (name.empty() || name[0] == '.') continue;
        if (f.isDirectory()) out.push_back({name, true});
        else if (formatOf(name) != Format::None) out.push_back({name, false});
    }
    std::sort(out.begin(), out.end(), [](const Entry& a, const Entry& b) {
        if (a.folder != b.folder) return a.folder;
        return lessNoCase(a.name, b.name);
    });
    return true;
}

bool PlayerService::listFolder(StorageService& storage, const std::string& folder, std::vector<Entry>& out) {
    bool ok = false;
    bool ran = storage.runAndWait([&] { ok = readFolder(folder, out); });
    return ran && ok;
}

bool PlayerService::startTask() {
    for (int i = 0; i < 100 && taskRunning_.load(); i++) vTaskDelay(pdMS_TO_TICKS(10));  // the last one ending
    if (taskRunning_.load()) return false;
    taskRunning_ = true;
    {
        std::lock_guard<std::mutex> g(jobLock_);
        if (xTaskCreatePinnedToCore(taskEntry, "player", kPlayerStack, this, 2, &task_, tskNO_AFFINITY) != pdPASS) {
            task_ = nullptr;
            taskRunning_ = false;
            return false;
        }
    }
    return true;
}

std::string PlayerService::play(const std::string& folder, std::vector<std::string> names, int start, uint32_t fromMs) {
    if (names.empty()) return "No Sound Files there";
    if (!storage_.state().present) return "No SD card";
    {
        std::lock_guard<std::mutex> g(lock_);
        folder_ = folder;
        queue_.set(std::move(names), start, shuffle_, repeat_, esp_random());
    }
    endedNaturally_ = false;
    if (!taskRunning_.load() && !startTask()) {
        return memory::refusal(std::to_string(freeInternal() / 1024) + " KB free", memory::holders(), memory::Player);
    }
    send(Cmd::Load, int32_t(fromMs));
    return "";
}

std::string PlayerService::playFile(const std::string& path, uint32_t fromMs) {
    std::string folder = files::parentOf(path), name = files::baseName(path);
    std::vector<Entry> entries;
    if (!listFolder(storage_, folder, entries)) return storage_.state().present ? "Its folder can't be read" : "No SD card";
    std::vector<std::string> names;
    int start = -1;
    for (const Entry& e : entries) {
        if (e.folder) continue;
        if (e.name == name) start = int(names.size());
        names.push_back(e.name);
    }
    if (start < 0) return name + " is no longer on the card";
    return play(folder, std::move(names), start, fromMs);
}

std::string PlayerService::resume() {
    if (resumePath_.empty()) return "Nothing to resume";
    return playFile(resumePath_, resumeMs_);
}

void PlayerService::send(Cmd cmd, int32_t value) {
    {
        std::lock_guard<std::mutex> g(lock_);
        commands_.push_back({cmd, value});
    }
    std::lock_guard<std::mutex> g(jobLock_);
    if (task_) xTaskNotifyGive(task_);
}

bool PlayerService::take(Command& c) {
    std::lock_guard<std::mutex> g(lock_);
    if (commands_.empty()) return false;
    c = commands_.front();
    commands_.pop_front();
    return true;
}

void PlayerService::togglePause() {
    if (!active()) {
        std::string why = resume();
        if (!why.empty()) notify(why);
        return;
    }
    send(mode_.load() == Mode::Paused ? Cmd::Resume : Cmd::Pause);
}

void PlayerService::stopPlaying() {
    if (active()) send(Cmd::Stop);
}
void PlayerService::next() {
    if (active()) send(Cmd::Next);
}
void PlayerService::previous() {
    if (active()) send(Cmd::Previous);
}
void PlayerService::seekBy(int32_t ms) {
    if (active()) send(Cmd::Seek, ms);
}

void PlayerService::setShuffle(bool on) {
    shuffle_ = on;
    store_.putInt(kKeyShuffle, on);
    std::lock_guard<std::mutex> g(lock_);
    queue_.setShuffle(on, esp_random());
}

void PlayerService::setRepeat(bool on) {
    repeat_ = on;
    store_.putInt(kKeyRepeat, on);
    std::lock_guard<std::mutex> g(lock_);
    queue_.setRepeat(on);
}

PlayerService::Status PlayerService::status() const {
    Status s;
    std::lock_guard<std::mutex> g(lock_);
    s.mode = mode_.load();
    s.path = path_;
    s.title = info_.title.empty() ? withoutExtension(files::baseName(path_)) : info_.title;
    s.artist = info_.artist;
    s.format = info_.format;
    s.positionMs = positionMs_.load();
    s.durationMs = info_.durationMs();
    s.place = queue_.place();
    s.count = queue_.count();
    s.shuffle = shuffle_;
    s.repeat = repeat_;
    s.sampleRate = info_.sampleRate;
    s.bitrate = info_.bitrate;
    s.channels = info_.channels;
    s.bits = info_.bits;
    s.memory = memory_.load();
    s.stackLeft = stackLeft_.load();
    s.underruns = underruns_.load();
    return s;
}

// A Toast holds 48 bytes: the console has the whole of it.
void PlayerService::notify(const std::string& text) {
    console.printf("player: %s\n", text.c_str());
    bus_.publish(Event::withText(EventType::Notification, text.c_str(), static_cast<int32_t>(NotificationLevel::Warning)));
}

// Where it is, kept in flash: on the main loop (the store is not the task's).
void PlayerService::remember(bool playingNow) {
    std::string path;
    {
        std::lock_guard<std::mutex> g(lock_);
        path = path_;
    }
    if (!playingNow && endedNaturally_) {  // the end of the folder: nothing to resume
        resumePath_.clear();
        resumeMs_ = 0;
        store_.remove(kKeyPath);
        store_.remove(kKeyMs);
        return;
    }
    if (path.empty()) return;
    uint32_t ms = positionMs_.load();
    if (path == resumePath_ && ms == resumeMs_) return;
    if (path != resumePath_) store_.putString(kKeyPath, path);
    resumePath_ = path;
    resumeMs_ = ms;
    store_.putInt(kKeyMs, int32_t(ms));
}

void PlayerService::tick(uint32_t nowMs) {
    Mode mode = mode_.load();
    if (mode != lastMode_) {
        remember(mode != Mode::Stopped);
        lastSavedMs_ = nowMs;
        if (mode == Mode::Stopped) {
            std::lock_guard<std::mutex> g(lock_);
            path_.clear();
            info_ = SoundInfo{};
            queue_.clear();
        }
        lastMode_ = mode;
    } else if (mode == Mode::Playing && nowMs - lastSavedMs_ >= kSaveEveryMs) {
        remember(true);
        lastSavedMs_ = nowMs;
    }
    if (mode == Mode::Paused) {
        if (!pausedAtMs_) pausedAtMs_ = nowMs;
        else if (nowMs - pausedAtMs_ >= kPausedStopMs) {
            pausedAtMs_ = 0;
            stopPlaying();
        }
    } else {
        pausedAtMs_ = 0;
    }
}

// ---- The Player's task ----

void PlayerService::taskEntry(void* self) {
    static_cast<PlayerService*>(self)->run();
    vTaskDelete(nullptr);
}

void PlayerService::run() {
    bool needLoad = false, cut = true;
    uint32_t loadMs = 0;
    paused_ = false;
    for (;;) {
        stackLeft_ = uxTaskGetStackHighWaterMark(nullptr);
        Command c;
        bool stop = false;
        while (take(c)) {
            switch (c.cmd) {
                case Cmd::Load:
                    needLoad = true, cut = true, loadMs = uint32_t(c.value), paused_ = false;
                    break;
                case Cmd::Pause:
                    if (!paused_ && file_) {
                        pauseSpeaker();
                        paused_ = true;
                        mode_ = Mode::Paused;
                    }
                    break;
                case Cmd::Resume:
                    if (paused_) {
                        paused_ = false;
                        mode_ = Mode::Playing;
                    }
                    break;
                case Cmd::Stop: stop = true; break;
                case Cmd::Next: {
                    bool more;
                    {
                        std::lock_guard<std::mutex> g(lock_);
                        more = queue_.next();
                    }
                    if (more) needLoad = true, cut = true, loadMs = 0;
                    else stop = true, endedNaturally_ = true;
                    break;
                }
                case Cmd::Previous: {
                    bool back = false;
                    if (positionMs_.load() < kRestartAfterMs) {
                        std::lock_guard<std::mutex> g(lock_);
                        back = queue_.previous();
                    }
                    if (back) needLoad = true, cut = true, loadMs = 0;
                    else if (file_ && !seekTo(0) && !stopping_) stop = true;
                    break;
                }
                case Cmd::Seek: {
                    if (!file_) break;
                    int64_t to = int64_t(positionMs_.load()) + c.value;
                    uint32_t total = info_.durationMs();
                    if (total && to >= int64_t(total)) {  // past the end: the next one
                        send(Cmd::Next);
                        break;
                    }
                    if (!seekTo(uint32_t(std::max<int64_t>(0, to))) && !stopping_) stop = true;
                    break;
                }
            }
        }
        if (stop) break;
        if (needLoad) {
            needLoad = false;
            fatal_ = false;
            stopping_ = false;
            std::string why = load(loadMs, cut);
            if (stopping_) continue;  // what was asked while it loaded comes first
            if (!why.empty()) {
                if (fatal_) {
                    notify("The Player stopped: " + why);
                    break;
                }
                std::string name;
                bool more;
                {
                    std::lock_guard<std::mutex> g(lock_);
                    name = queue_.current();
                    more = queue_.dropCurrent();
                }
                notify(withoutExtension(name) + " doesn't play: " + why);
                if (!more) break;
                needLoad = true, cut = false, loadMs = 0;
                continue;
            }
            mode_ = paused_ ? Mode::Paused : Mode::Playing;
        }
        if (!file_ || paused_) {
            ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(200));
            continue;
        }
        releaseFinished();
        handReady();
        if (info_.sampleRate) positionMs_ = uint32_t(positionSamples() * 1000 / info_.sampleRate);
        if (!free_.empty() && !eof_) {
            int i = free_.front();
            free_.erase(free_.begin());
            fillBlock(i);
            if (ring_[i].samples) ready_.push_back(i);
            else free_.push_back(i);
            if (!loadError_.empty()) {
                notify(withoutExtension(files::baseName(path_)) + ": " + loadError_);
                loadError_.clear();
                if (fatal_) break;
            }
            continue;
        }
        if (eof_ && ready_.empty()) {
            bool more;
            {
                std::lock_guard<std::mutex> g(lock_);
                more = queue_.next();
            }
            if (more) {  // the next one, while the end of this one plays
                needLoad = true, cut = false, loadMs = 0;
                continue;
            }
            // The last one: it plays to its end, unless something is asked meanwhile.
            bool asked = false;
            while (M5.Speaker.isPlaying(kChannel)) {
                ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(20));
                std::lock_guard<std::mutex> g(lock_);
                if ((asked = !commands_.empty())) break;
            }
            if (asked) continue;
            endedNaturally_ = true;
            break;
        }
        if (handed_.empty() && ready_.empty() && !eof_) underruns_++;
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(10));
    }
    M5.Speaker.stop(kChannel);
    unload();
    release();
    {
        std::lock_guard<std::mutex> g(lock_);
        commands_.clear();
    }
    positionMs_ = positionMs_.load();
    mode_ = Mode::Stopped;
    std::lock_guard<std::mutex> g(jobLock_);
    readGen_++;  // a read still on its way finds nobody to tell
    task_ = nullptr;
    taskRunning_ = false;
}

bool PlayerService::allocate() {
    for (auto& half : input_) {
        if (!half) half = std::shared_ptr<uint8_t[]>(new (std::nothrow) uint8_t[kInputHalf]);
        if (!half) return false;
    }
    if (!blocks_[0]) {
        free_.clear(), ready_.clear(), handed_.clear();
        for (int i = 0; i < kBlocks; i++) {
            blocks_[i].reset(new (std::nothrow) int16_t[kBlockSamples]);
            if (!blocks_[i]) return false;
            ring_[i].data = blocks_[i].get();
            free_.push_back(i);
        }
    }
    return true;
}

void PlayerService::release() {
    mp3_.reset();
    flac_.reset();
    output_.reset();
    outputBytes_ = 0;
    for (auto& b : blocks_) b.reset();
    for (auto& half : input_) half.reset();
    if (flacReserve_) heap_caps_free(flacReserve_);
    flacReserve_ = nullptr;
    free_.clear(), ready_.clear(), handed_.clear();
    stage_ = nullptr;
    stageLen_ = stagePos_ = 0;
    memory_ = 0;
}

// The file closes on the storage task, like every card access.
void PlayerService::unload() {
    waitRead();
    if (file_) storage_.runJob([f = std::move(file_)]() mutable { f.reset(); });
    file_.reset();
    hold_.release();
}

std::string PlayerService::load(uint32_t fromMs, bool cut) {
    std::string path;
    {
        std::lock_guard<std::mutex> g(lock_);
        path = files::joinPath(folder_, queue_.current());
    }
    if (cut) {
        dropBlocks();
    } else {  // the end of the last one plays on
        for (int i : ready_) free_.push_back(i);
        ready_.clear();
        stageLen_ = stagePos_ = 0;
        gen_++;
    }
    unload();
    Format format = formatOf(path);
    // Another format's decoder, or a FLAC's (the largest), goes before the next header is read: that reading
    // wants 8 KB too, and a 24-bit FLAC leaves little.
    if (format != info_.format || format == Format::Flac) {
        mp3_.reset(), flac_.reset(), output_.reset();
        outputBytes_ = 0;
    }
    SoundInfo info;
    std::string why;
    std::shared_ptr<card::File> file;
    bool ran = storage_.runAndWait([&] {
        auto f = std::make_shared<card::File>(card::open(path.c_str()));
        if (!*f || f->isDirectory()) {
            why = "it can't be opened";
            return;
        }
        uint64_t size = f->size();
        auto readAt = [&f](uint64_t off, uint8_t* buf, size_t len) -> size_t { return f->seek(size_t(off)) ? f->read(buf, len) : 0; };
        why = readSoundInfo(format, readAt, size, info);
        if (why.empty()) file = f;
    });
    if (!ran) {
        fatal_ = true;
        return storage_.state().present ? "the card stopped answering" : "no SD card";
    }
    if (!why.empty()) return why;
    // Admission: what this file holds, against what is free and what the Player holds already. Another format's
    // decoder goes first (a FLAC after an MP3 wants its 32 KB in one piece); the same one is kept, made new.
    bool keep = format == info_.format && output_;  // an MP3 after an MP3, a WAV after a WAV
    if (!keep) {
        mp3_.reset(), flac_.reset(), output_.reset();
        outputBytes_ = 0;
    }
    size_t held = kPlayerStack + (input_[0] ? 2 * kInputHalf : 0) + (blocks_[0] ? kBlocks * kBlockSamples * 2 : 0) +
                  (keep ? playerBytes(info) - playerBytes(SoundInfo{}) + kMp3Output : 0);
    size_t largest = keep ? std::max(largestInternal(), largestPiece(info)) : largestInternal();
    std::string counts = playerShortfall(freeInternal() + held, largest, info, memory::kMargin);
    if (!counts.empty()) {
        storage_.runJob([f = std::move(file)]() mutable { f.reset(); });
        return memory::refusal(counts, memory::holders(), memory::Player);
    }
    // FLAC's sample buffer in one piece, before anything else is allocated: given to its decoder at its first frame.
    if (format == Format::Flac && !flac_) {
        size_t samples = size_t(info.maxBlockSize) * info.channels * 4;
        flacReserve_ = heap_caps_malloc(samples, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
        if (!flacReserve_) {
            storage_.runJob([f = std::move(file)]() mutable { f.reset(); });
            return memory::refusal("the largest free block is " + std::to_string(largestInternal() / 1024) + " KB, " +
                                       std::to_string((samples + 1023) / 1024) + " needed",
                                   memory::holders(), memory::Player);
        }
    }
    // The decoder for its format, the other one freed.
    size_t outBytes = kMp3Output;
    if (format == Format::Mp3) {
        flac_.reset();
        if (!mp3_) mp3_.reset(new (std::nothrow) micro_mp3::Mp3Decoder());
    } else if (format == Format::Flac) {
        mp3_.reset();
        if (!flac_) flac_.reset(new (std::nothrow) micro_flac::FLACDecoder());
        outBytes = size_t(info.maxBlockSize) * info.channels * ((info.bits + 7) / 8);
    } else {
        mp3_.reset(), flac_.reset();
    }
    if (outBytes != outputBytes_) {
        output_.reset();
        output_.reset(new (std::nothrow) uint8_t[outBytes]);
        outputBytes_ = output_ ? outBytes : 0;
    }
    if (!allocate() || !output_ || (format == Format::Mp3 && !mp3_) || (format == Format::Flac && !flac_)) {
        storage_.runJob([f = std::move(file)]() mutable { f.reset(); });
        return memory::refusal("", memory::holders(), memory::Player);
    }
    memory_ = playerBytes(info);
    {
        std::lock_guard<std::mutex> g(lock_);
        info_ = info;
        path_ = path;
    }
    file_ = std::move(file);
    hold_ = files::inUse().hold(path);
    positionMs_ = fromMs;
    if (!seekTo(fromMs)) {
        if (stopping_) return "";  // a stop or another file asked for meanwhile: no failure
        fatal_ = true;
        return loadError_.empty() ? "the card stopped answering" : loadError_;
    }
    return "";
}

bool PlayerService::seekTo(uint32_t ms) {
    if (!waitRead()) return false;
    dropBlocks();
    uint64_t byte = seekByte(info_, ms);
    eof_ = false;
    flacSync_ = false;
    switch (info_.format) {
        case Format::Wav:
            if (info_.bytesPerFrame) byte = info_.audioStart + (byte - info_.audioStart) / info_.bytesPerFrame * info_.bytesPerFrame;
            decoded_ = info_.bytesPerFrame ? (byte - info_.audioStart) / info_.bytesPerFrame : 0;
            break;
        case Format::Mp3:
            mp3_->reset();
            decoded_ = uint64_t(ms) * info_.sampleRate / 1000;
            break;
        case Format::Flac: {
            // The decoder made new, then told the stream's header again: what follows is frames, from anywhere.
            flac_->reset();
            uint8_t head[42] = {'f', 'L', 'a', 'C', 0x80, 0, 0, 34};
            std::memcpy(head + 8, info_.streamInfo, 34);
            size_t used = 0, samples = 0, at = 0;
            for (int i = 0; i < 4 && at < sizeof head; i++) {
                auto r = flac_->decode(head + at, sizeof head - at, output_.get(), outputBytes_, used, samples);
                at += used;
                if (r == micro_flac::FLAC_DECODER_HEADER_READY) break;
                if (r < 0) {
                    loadError_ = "the FLAC header is refused";
                    return false;
                }
            }
            flacSync_ = true;  // the first frame from there says where it is
            decoded_ = uint64_t(ms) * info_.sampleRate / 1000;
            break;
        }
        default: break;
    }
    readOffset_ = byte;
    inLen_[0] = inLen_[1] = 0;
    inPos_ = 0;
    cur_ = 0;
    requestRead(0);
    if (!waitRead()) return false;
    requestRead(1);
    positionMs_ = ms;
    return true;
}

void PlayerService::requestRead(int half) {
    readingHalf_ = half;
    size_t len = readOffset_ < info_.audioEnd ? size_t(std::min<uint64_t>(kInputHalf, info_.audioEnd - readOffset_)) : 0;
    if (!len) {
        inLen_[half] = 0;
        reading_ = false;
        return;
    }
    reading_ = true;
    readDone_ = false;
    uint32_t gen = readGen_.load();
    std::shared_ptr<card::File> file = file_;
    std::shared_ptr<uint8_t[]> buffer = input_[half];
    uint8_t* into = buffer.get();
    uint64_t offset = readOffset_;
    readOffset_ += len;
    storage_.runJob([this, file, buffer, into, offset, len, gen]() {
        size_t n = 0;
        if (file && *file && file->seek(size_t(offset))) n = file->read(into, len);
        std::lock_guard<std::mutex> g(jobLock_);
        if (gen != readGen_.load()) return;
        readLen_ = n;
        readDone_ = true;
        if (task_) xTaskNotifyGive(task_);
    });
}

// A read may wait long: the card is the storage task's, and some of its work takes seconds in one piece (the
// Debug Console's `put` writes a whole file). Meanwhile the sound runs dry and comes back; only a card that is
// gone, or a stop asked for, ends the wait.
bool PlayerService::waitRead() {
    if (!reading_) return true;
    while (!readDone_.load()) {
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(50));
        if (readDone_.load()) break;
        bool stopAsked = false;
        {
            std::lock_guard<std::mutex> g(lock_);
            for (const Command& c : commands_) stopAsked |= c.cmd == Cmd::Stop || c.cmd == Cmd::Load;
        }
        bool gone = !storage_.state().present;
        if (stopAsked || gone) {
            reading_ = false;
            readGen_++;  // it may still come: into the buffer it holds, unheard
            stopping_ = stopAsked;
            if (gone) {
                loadError_ = "the SD card is gone";
                fatal_ = true;
            }
            return false;
        }
    }
    reading_ = false;
    inLen_[readingHalf_] = readLen_.load();
    return true;
}

bool PlayerService::nextInput() {
    int other = 1 - cur_;
    if (!waitRead()) return false;
    if (inLen_[other] == 0) return false;  // the end of the file
    int used = cur_;
    cur_ = other;
    inPos_ = 0;
    inLen_[used] = 0;
    requestRead(used);
    return true;
}

bool PlayerService::decodeMore() {
    stagePos_ = stageLen_ = 0;
    stage_ = reinterpret_cast<int16_t*>(output_.get());
    for (int guard = 0; guard < 256; guard++) {
        size_t avail = inLen_[cur_] - inPos_;
        if (avail == 0) {
            if (!nextInput()) return false;
            continue;
        }
        const uint8_t* p = input_[cur_].get() + inPos_;
        switch (info_.format) {
            case Format::Wav: {
                uint32_t bpf = info_.bytesPerFrame;
                size_t frames = std::min<size_t>(avail / bpf, outputBytes_ / 2);
                if (!frames) {  // less than a frame left: the file's last bytes
                    inPos_ = inLen_[cur_];
                    continue;
                }
                int ch = info_.channels;
                for (size_t i = 0; i < frames; i++) {
                    const uint8_t* f = p + i * bpf;
                    int32_t sum = 0;
                    for (int c = 0; c < ch; c++)
                        sum += info_.bits == 8 ? int16_t((f[c] - 128) << 8) : int16_t(f[2 * c] | f[2 * c + 1] << 8);
                    stage_[i] = int16_t(sum / ch);
                }
                inPos_ += frames * bpf;
                stageLen_ = frames;
                decoded_ += frames;
                return true;
            }
            case Format::Mp3: {
                size_t used = 0, samples = 0;
                auto r = mp3_->decode(p, avail, output_.get(), outputBytes_, used, samples);
                inPos_ += used;
                if (r == micro_mp3::MP3_DECODE_ERROR) {
                    if (!used) inPos_++;
                    continue;
                }
                if (r == micro_mp3::MP3_ALLOCATION_FAILED) {
                    loadError_ = "not enough memory for the MP3 decoder";
                    return false;
                }
                if (r < 0 && r != micro_mp3::MP3_STREAM_INFO_CHANGED) {
                    loadError_ = "the MP3 decoder failed (" + std::to_string(int(r)) + ")";
                    return false;
                }
                if (!samples) continue;
                if (mp3_->get_channels() == 2)
                    for (size_t i = 0; i < samples; i++) stage_[i] = int16_t((stage_[2 * i] + stage_[2 * i + 1]) >> 1);
                stageLen_ = samples;
                decoded_ += samples;
                return true;
            }
            case Format::Flac: {
                if (flacSync_) {  // a frame is looked for: after a seek, or a damaged one
                    size_t i = 0;
                    uint64_t sample = 0;
                    bool found = false;
                    for (; i + 16 <= avail; i++)
                        if (p[i] == 0xFF && flacFrameAt(p + i, avail - i, info_, sample)) {
                            found = true;
                            break;
                        }
                    if (!found) {
                        inPos_ = inLen_[cur_];
                        continue;
                    }
                    inPos_ += i;
                    decoded_ = sample;
                    flacSync_ = false;
                    continue;
                }
                if (flacReserve_) {  // its first frame: the piece kept for it is its own now
                    heap_caps_free(flacReserve_);
                    flacReserve_ = nullptr;
                }
                size_t used = 0, samples = 0;
                auto r = flac_->decode(p, avail, output_.get(), outputBytes_, used, samples);
                inPos_ += used;
                if (r == micro_flac::FLAC_DECODER_HEADER_READY || r == micro_flac::FLAC_DECODER_NEED_MORE_DATA) continue;
                if (r == micro_flac::FLAC_DECODER_END_OF_STREAM) return false;
                if (r == micro_flac::FLAC_DECODER_ERROR_MEMORY_ALLOCATION) {
                    loadError_ = "not enough memory for the FLAC decoder (" + std::to_string(freeInternal() / 1024) + " KB free, the largest block " +
                                 std::to_string(largestInternal() / 1024) + " KB, " + std::to_string(info_.maxBlockSize * info_.channels * 4 / 1024) + " needed)";
                    return false;
                }
                if (r < 0) {  // a damaged frame: the next one is looked for
                    if (!used) inPos_++;
                    flacSync_ = true;
                    continue;
                }
                int ch = info_.channels, bps = (info_.bits + 7) / 8;
                size_t frames = samples / ch;
                const uint8_t* b = output_.get();
                auto sampleAt = [&](size_t f, int c) -> int16_t {
                    const uint8_t* q = b + (f * ch + c) * bps;
                    switch (bps) {
                        case 1: return int16_t(int8_t(q[0]) * 256);
                        case 2: return int16_t(q[0] | q[1] << 8);
                        case 3: return int16_t(q[1] | q[2] << 8);
                        default: return int16_t(q[2] | q[3] << 8);
                    }
                };
                auto mono = [&](size_t f) {
                    int32_t sum = 0;
                    for (int c = 0; c < ch; c++) sum += sampleAt(f, c);
                    return int16_t(sum / ch);
                };
                if (ch * bps >= 2)  // in place: each sample is written where one already read was
                    for (size_t f = 0; f < frames; f++) stage_[f] = mono(f);
                else  // 8-bit mono grows to 16: from the end
                    for (size_t f = frames; f-- > 0;) stage_[f] = mono(f);
                stageLen_ = frames;
                decoded_ += frames;
                return true;
            }
            default: return false;
        }
    }
    return true;
}

void PlayerService::fillBlock(int index) {
    Block& b = ring_[index];
    b.samples = 0;
    b.gen = gen_;
    b.rate = info_.format == Format::Mp3 && mp3_->get_sample_rate() ? mp3_->get_sample_rate() : info_.sampleRate;
    b.start = decoded_ - (stageLen_ - stagePos_);
    while (b.samples < kBlockSamples) {
        if (stagePos_ < stageLen_) {
            size_t n = std::min<size_t>(kBlockSamples - b.samples, stageLen_ - stagePos_);
            std::memcpy(b.data + b.samples, stage_ + stagePos_, n * 2);
            stagePos_ += n;
            b.samples += n;
            continue;
        }
        if (!decodeMore()) {
            eof_ = true;
            break;
        }
        if (b.samples == 0) b.start = decoded_ - stageLen_;
    }
}

void PlayerService::releaseFinished() {
    size_t inSpeaker = M5.Speaker.isPlaying(kChannel);
    while (handed_.size() > inSpeaker) {
        free_.push_back(handed_.front());
        handed_.erase(handed_.begin());
    }
}

void PlayerService::handReady() {
    while (!ready_.empty() && M5.Speaker.isPlaying(kChannel) < 2) {
        Block& b = ring_[ready_.front()];
        if (!M5.Speaker.playRaw(b.data, b.samples, b.rate, false, 1, kChannel, false)) break;
        handed_.push_back(ready_.front());
        ready_.erase(ready_.begin());
    }
}

// Paused, what the speaker still had is played again on resuming, from the start of its block.
void PlayerService::pauseSpeaker() {
    M5.Speaker.stop(kChannel);
    ready_.insert(ready_.begin(), handed_.begin(), handed_.end());
    handed_.clear();
}

void PlayerService::dropBlocks() {
    M5.Speaker.stop(kChannel);
    for (int i : handed_) free_.push_back(i);
    for (int i : ready_) free_.push_back(i);
    handed_.clear();
    ready_.clear();
    stageLen_ = stagePos_ = 0;
    gen_++;
}

uint64_t PlayerService::positionSamples() const {
    for (int i : handed_)
        if (ring_[i].gen == gen_) return ring_[i].start;
    for (int i : ready_)
        if (ring_[i].gen == gen_) return ring_[i].start;
    return decoded_ - (stageLen_ - stagePos_);
}

}  // namespace roro
