#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <string>
#include <vector>

namespace roro {

// What the Shell App shows (issue #67): the lines the console printed, with the oldest dropped past
// a size. Everything the firmware prints passes through; the Shell keeps what's worth a place on a
// ten-line screen (Q206).
class ShellLog {
   public:
    static constexpr size_t kMaxBytes = 4096;
    static constexpr uint32_t kMineMs = 10000;  // how long after a command its output is taken to be

    // Bytes as the console printed them: lines may arrive in pieces.
    void feed(const char* data, size_t len, uint32_t nowMs);
    // A line the Shell adds itself: the command typed, an answer of its own.
    void add(const std::string& line);
    // A command was run now: what follows for a while is "its".
    void commandRun(uint32_t nowMs) {
        lastCommandMs_ = nowMs;
        ranOne_ = true;
    }

    // All, or mine only: with background lines hidden, only what's printed in the ten seconds after
    // a command is kept. A reply can't be told from other output any better: `ls` and `tasks` answer
    // later, from other tasks. The line with the free heap every ten seconds is never kept.
    void showBackground(bool show) { background_ = show; }
    bool showsBackground() const { return background_; }

    const std::deque<std::string>& lines() const { return lines_; }
    void clear();
    uint32_t revision() const { return revision_; }  // changes when the lines do

   private:
    bool wanted(const std::string& line, uint32_t nowMs) const;
    void push(const std::string& line);

    std::deque<std::string> lines_;
    std::string partial_;
    size_t bytes_ = 0;
    bool background_ = true, ranOne_ = false;
    uint32_t lastCommandMs_ = 0, revision_ = 0;
};

// The commands `help` lists: the first word of each (`ls [folder] | du <path>` gives ls and du),
// each once, in the order they appear.
std::vector<std::string> commandWords(const char* helpText);

// Tab: `typed` with its first word completed as far as the commands agree. Unchanged when the cursor
// is past the first word, or when nothing starts with it. `matches` gets what it could become, when
// there is more than one.
std::string completeCommand(const std::string& typed, const std::vector<std::string>& words, std::vector<std::string>& matches);

}  // namespace roro
