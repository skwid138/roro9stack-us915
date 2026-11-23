#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

// What holds the memory a refusal wants (re-check of 2026-11-19, item 12). Each memory-hungry feature checked
// the heap with its own floor and its own guess at what to close; since M6 the guesses were wrong. Bluetooth is
// the largest single holder, about 50 KB (ADR 0012), and no refusal named it: with Bluetooth on, IRC said
// "close SSH, the Scanner or the mesh" and an update check "close a Gemini page", none of them open. The floors
// stay where each feature has them; the advice is made here, from what is open now.
namespace roro::memory {

// What can hold much memory, in the order advice names them: what freeing gives most first.
enum Holder : uint16_t {
    Bluetooth = 1 << 0,  // about 50 KB running; off only by a restart (ADR 0012)
    Ssh = 1 << 1,        // a session peaks at about 63 KB
    Scp = 1 << 2,
    Irc = 1 << 3,        // a TLS connection, its records up to 17 KB each
    Gemini = 1 << 4,     // a page in memory, or a fetch under way
    Scanner = 1 << 5,    // the LoRa Scanner's packet list
    Mesh = 1 << 6,       // the node, its tables and its history (~12 KB)
};

// What to do about `holders`, `except` the one asking (it can't close itself): "switch Bluetooth off (Settings >
// Network; it takes a restart)", "close SSH or IRC", or "" when nothing open holds much.
std::string advice(uint16_t holders, uint16_t except = 0);

// "Not enough memory (`counts`): " and the advice; without advice, "Not enough memory (`counts`): try again in a
// moment". `counts`, as tlsShortfall() gives it: "38 KB free, 60 needed"; "" for none.
std::string refusal(const std::string& counts, uint16_t holders, uint16_t except = 0);

}  // namespace roro::memory
