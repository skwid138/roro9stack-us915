#pragma once
// sd put: a file sent over serial by scripts/sd_put.py. The main loop reads the bytes; every card
// access runs as a Storage Service job, which reports back through result_. The card's side is
// lib/files' PartFile, as for every file put on the card; it lives on the storage task, from the first
// job to the last.

#include <atomic>
#include <functional>
#include <memory>
#include <string>

#include "file_receiver.h"

namespace roro {

struct Device;

class Uploads {
   public:
    explicit Uploads(Device& device) : d_(device) {}
    void start(const std::string& args);  // `sd put`: then the raw bytes, which readBytes() takes
    void readBytes();                     // from USB serial, while one is active
    void step();                          // each pass of the main loop
    bool active() const { return receiver_.active(); }

   private:
    struct Card;  // only touched in storage jobs
    void cardJob(std::function<int()> job);
    void endCard();

    Device& d_;
    FileReceiver receiver_;
    std::atomic<int> result_{-1};  // set by a job: an UploadResult; -1 nothing new
    bool jobRunning_ = false;
    std::shared_ptr<Card> card_;
};

}  // namespace roro
