#pragma once
// The console's file commands: `cp`, `mv`, `rm`, `mkdir`, `du` run as the Storage App's operations do,
// and the result prints when the operation is done. A pattern in a path (issue #67): `rm /notes/*.txt`
// is one `rm` for each name it matches, run one after the other, each when the one before is done.

#include <cstdint>
#include <deque>
#include <string>
#include <vector>

#include "platform/console.h"

namespace roro {

struct Device;

class FileQueue {
   public:
    explicit FileQueue(Device& device) : d_(device) {}
    void run(const std::string& line);  // one of the commands, or `cancel`
    void opsStep();                     // prints the result of the operation, once it is done
    void queueStep();                   // starts the next command a pattern lined up
    // The paths a pattern matches, sorted. `more` when there were over kMaxGlob (or over 2000 entries to
    // look through); empty when the pattern isn't in the last part of the path alone.
    std::vector<std::string> expandGlob(const std::string& path, bool& more);

   private:
    // 64 at most: more is refused, not started.
    static constexpr size_t kMaxGlob = 64;
    struct QueuedFileCommand {
        std::string line;
        Console::Origin from;
    };

    Device& d_;
    bool consoleFileOp_ = false;
    uint32_t consoleFileTicket_ = 0;  // its FileOps operation
    Console::Origin fileOpFrom_{};    // who asked: the Shell sees its own replies, only
    std::deque<QueuedFileCommand> queue_;
};

}  // namespace roro
