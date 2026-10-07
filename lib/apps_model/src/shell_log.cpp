#include "shell_log.h"

#include <algorithm>

namespace roro {

bool ShellLog::wanted(const std::string& line, uint32_t nowMs) const {
    if (line.rfind("status: heap ", 0) == 0) return false;
    if (background_) return true;
    return ranOne_ && nowMs - lastCommandMs_ < kMineMs;  // unsigned: right across the clock's wrap
}

void ShellLog::push(const std::string& line) {
    lines_.push_back(line);
    bytes_ += line.size() + 1;
    while (bytes_ > kMaxBytes && lines_.size() > 1) {
        bytes_ -= lines_.front().size() + 1;
        lines_.pop_front();
    }
    revision_++;
}

void ShellLog::add(const std::string& line) { push(line); }

void ShellLog::feed(const char* data, size_t len, uint32_t nowMs) {
    for (size_t i = 0; i < len; i++) {
        char c = data[i];
        if (c == '\r') continue;
        if (c != '\n') {
            if (partial_.size() < 512) partial_ += c;  // a line that never ends doesn't take the heap
            continue;
        }
        if (wanted(partial_, nowMs)) push(partial_);
        partial_.clear();
    }
}

void ShellLog::clear() {
    lines_.clear();
    partial_.clear();
    bytes_ = 0;
    revision_++;
}

std::vector<std::string> commandWords(const char* helpText) {
    std::vector<std::string> words;
    std::string text = helpText ? helpText : "";
    size_t lineStart = 0;
    while (lineStart < text.size()) {
        size_t lineEnd = text.find('\n', lineStart);
        if (lineEnd == std::string::npos) lineEnd = text.size();
        std::string line = text.substr(lineStart, lineEnd - lineStart);
        // The commands stop where the description starts: three spaces.
        size_t gap = line.find("   ");
        std::string commands = line.substr(0, gap);
        size_t at = 0;
        while (at <= commands.size()) {
            size_t bar = commands.find(" | ", at);
            std::string one = commands.substr(at, bar == std::string::npos ? std::string::npos : bar - at);
            size_t start = one.find_first_not_of(' ');
            if (start != std::string::npos) {
                size_t end = one.find(' ', start);
                std::string word = one.substr(start, end == std::string::npos ? std::string::npos : end - start);
                bool plain = !word.empty() && std::all_of(word.begin(), word.end(), [](char ch) { return ch >= 'a' && ch <= 'z'; });
                if (plain && std::find(words.begin(), words.end(), word) == words.end()) words.push_back(word);
            }
            if (bar == std::string::npos) break;
            at = bar + 3;
        }
        lineStart = lineEnd + 1;
    }
    return words;
}

std::string completeCommand(const std::string& typed, const std::vector<std::string>& words, std::vector<std::string>& matches) {
    matches.clear();
    if (typed.empty() || typed.find(' ') != std::string::npos) return typed;
    for (auto& w : words)
        if (w.rfind(typed, 0) == 0) matches.push_back(w);
    if (matches.empty()) return typed;
    if (matches.size() == 1) {
        std::string only = matches[0] + " ";
        matches.clear();
        return only;
    }
    std::string common = matches[0];
    for (auto& m : matches) {
        size_t n = 0;
        while (n < common.size() && n < m.size() && common[n] == m[n]) n++;
        common.resize(n);
    }
    return common;
}

}  // namespace roro
