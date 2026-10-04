#pragma once

#include <string>

namespace roro {

// Gemini (docs/milestones/G1.md). Each fetch runs on a short-lived task of its own: a TLS
// handshake can block for seconds, which the main loop's watchdog wouldn't allow, and an idle
// client should cost no stack.
class GeminiService {
   public:
    // `gemini get <url>`: fetches and prints the header, size, certificate fingerprint, the first
    // lines and the heap around the fetch to the console. False if a fetch is already running.
    bool fetchToConsole(const std::string& url);

   private:
    static void consoleTask(void* arg);
    volatile bool busy_ = false;
};

}  // namespace roro
