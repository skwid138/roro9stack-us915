#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <string>
#include <vector>

namespace roro {

// What the Shell App shows (issue #67): the lines it was given, with the oldest dropped past a size.
// Which lines it is given is the console's business: by default, only what is printed for the
// Shell's own commands (Console::Origin).
class ShellLog {
   public:
    static constexpr size_t kMaxBytes = 4096;

    // Bytes as the console printed them: lines may arrive in pieces. The line with the free heap
    // every ten seconds is never kept: it would push everything else off a ten-line screen.
    void feed(const char* data, size_t len);
    // A line the Shell adds itself.
    void add(const std::string& line);

    const std::deque<std::string>& lines() const { return lines_; }
    void clear();
    uint32_t revision() const { return revision_; }  // changes when the lines do

   private:
    void push(const std::string& line);

    std::deque<std::string> lines_;
    std::string partial_;
    size_t bytes_ = 0;
    uint32_t revision_ = 0;
};

// The commands `help` lists: the first word of each (`ls [folder] | du <path>` gives ls and du),
// each once, in the order they appear.
std::vector<std::string> commandWords(const char* helpText);

// Tab: `typed` with its first word completed as far as the commands agree. Unchanged when the cursor
// is past the first word, or when nothing starts with it. `matches` gets what it could become, when
// there is more than one.
std::string completeCommand(const std::string& typed, const std::vector<std::string>& words, std::vector<std::string>& matches);

}  // namespace roro
