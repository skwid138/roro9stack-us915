#include "uploads.h"

#include <algorithm>
#include <array>
#include <vector>

#include "device.h"
#include "part_file.h"
#include "platform/clock.h"
#include "platform/sd_card_port.h"
#include "platform/usb_serial.h"
#include "services/storage_service.h"

namespace roro {

namespace {
enum UploadResult { kUploadFailed = 0, kUploadOk = 1, kUploadLost = 2 };
// Read back a slice per job, so that a large file neither holds the other card jobs (Logs, Tracks) back
// nor looks stalled to FileReceiver.
constexpr uint32_t kReadBackSlice = 32 * 1024;
}  // namespace

struct Uploads::Card {
    SdCardPort port;
    files::PartFile part;
    std::string why;        // begin()'s refusal
    bool readBackDone = false;
    Card(const std::string& path, uint32_t size) : part(port, path, size) {}
};

void Uploads::cardJob(std::function<int()> job) {
    jobRunning_ = true;
    d_.storageService->runJob([this, job]() { result_ = job(); });
}

// Its file is closed on the storage task, where it was opened; a .part not checked whole goes.
void Uploads::endCard() {
    if (!card_) return;
    d_.storageService->runJob([card = std::move(card_)]() mutable {
        card->part.abandon();
        card.reset();
    });
    card_.reset();
}

void Uploads::start(const std::string& args) {
    if (receiver_.active() || jobRunning_) return (void)usb::out().println("sd put: error busy");
    std::string error = receiver_.begin(args.c_str(), nowMs());
    if (error.empty() && !d_.storageService->state().present) error = "no SD card";
    if (!error.empty()) {
        receiver_.reset();
        return (void)usb::out().printf("sd put: error %s\n", error.c_str());
    }
    card_ = std::make_shared<Card>(receiver_.path(), receiver_.size());
    auto card = card_;
    cardJob([card]() {
        card->why = card->part.begin();
        return card->why.empty() ? kUploadOk : kUploadFailed;
    });
}

void Uploads::readBytes() {
    uint8_t buf[256];
    size_t want;
    while (!jobRunning_ && (want = std::min(receiver_.wanted(), sizeof buf)) > 0 && usb::available() > 0) {
        size_t n = usb::read(buf, std::min<size_t>(want, usb::available()));
        receiver_.feed(buf, n, nowMs());
    }
}

void Uploads::step() {
    using S = FileReceiver::State;
    uint32_t now = nowMs();
    int result = result_.exchange(-1);
    if (result >= 0) {
        jobRunning_ = false;
        bool ok = result == kUploadOk;
        switch (receiver_.state()) {
            case S::Receiving:  // the job from start(): the sender may start
                if (ok) usb::out().printf("sd put: ready %u\n", (unsigned)FileReceiver::kChunk);
                else {
                    std::string why = card_ ? card_->why : "";
                    receiver_.reset();
                    endCard();
                    return (void)usb::out().printf("sd put: error %s\n", why.empty() ? "card not writable" : why.c_str());
                }
                break;
            case S::Writing:
                if (result == kUploadLost) receiver_.cardLost();
                else receiver_.chunkWritten(ok, now);
                if (receiver_.state() == S::Receiving) usb::out().printf("sd put: ok %u\n", (unsigned)receiver_.received());
                break;
            case S::Verifying:
                if (!ok || !card_) receiver_.cardChecked(0, nullptr, now);
                else if (!card_->readBackDone) receiver_.readingBack(now);
                else receiver_.cardChecked(card_->part.readBack(), card_->part.digest(), now);
                break;
            case S::Finishing: receiver_.finished(ok); break;
            default: break;  // a job that finished after the transfer failed
        }
    }
    if (!receiver_.active()) return;
    receiver_.tick(now);
    if (receiver_.state() == S::Failed) {
        // Reported even if a job never came back (no card: the storage task drops it).
        usb::out().printf("sd put: error %s\n", receiver_.error().c_str());
        endCard();  // a checked copy whose rename failed is kept: the file it replaces may be gone already
        receiver_.reset();
        jobRunning_ = false;
        return;
    }
    if (jobRunning_ || !card_) return;
    auto card = card_;
    if (receiver_.state() == S::Writing) {
        auto chunk = std::make_shared<std::vector<uint8_t>>(receiver_.chunk());
        cardJob([card, chunk]() {
            if (card->part.append(chunk->data(), chunk->size())) return kUploadOk;
            return card->part.lost() ? kUploadLost : kUploadFailed;
        });
    } else if (receiver_.state() == S::Verifying) {
        auto sha = std::make_shared<std::array<uint8_t, 32>>();
        std::copy(receiver_.expectedSha(), receiver_.expectedSha() + 32, sha->begin());
        cardJob([card, sha]() {
            if (card->part.checkSome(kReadBackSlice)) {
                card->part.checkResult(sha->data());
                card->readBackDone = true;
            }
            return kUploadOk;
        });
    } else if (receiver_.state() == S::Finishing) {
        cardJob([card]() {
            std::string why = card->part.place();
            if (!why.empty()) card->why = why;
            return why.empty() ? kUploadOk : kUploadFailed;
        });
    } else if (receiver_.state() == S::Done) {
        usb::out().printf("sd put: done %s %u B\n", receiver_.path().c_str(), (unsigned)receiver_.size());
        receiver_.reset();
        endCard();
    }
}

}  // namespace roro
