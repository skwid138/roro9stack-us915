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

// What each feature cost on the device, measured on 2026-11-23 (`mem mark`, the feature, `mem peak`, in one Debug
// Console session; v0.30.0-122, Bluetooth off and on): the most it took below what was free when it began. Free
// was then 105 KB without Bluetooth, 54 KB with it (largest block 60 KB and 31.7 KB). A feature's floor is its
// cost and kMargin (ADR 0006, ADR 0012); one checked inside its own task, once the task has its stack, is the
// cost less that stack (inTask). Measure again with the same commands when one of them changes. Gemini keeps its
// own 20 KB while receiving in the margin's place (fetch_rules.h: a full record can arrive on top); an install
// and a download carried on keep the figures they had before (https_get.h), from the older costs below.
constexpr size_t kMargin = 10 * 1024;  // what else moves meanwhile: up to 7 KB seen idle (mesh, Wi-Fi, the phone)
namespace cost {
constexpr size_t kTls = 37 * 1024;          // `tls`, with its 12 KB task: a handshake and a full record
constexpr size_t kUpdateCheck = 35 * 1024;  // an update check, with its 7 KB task
constexpr size_t kGemini = 25 * 1024;       // a small page with its 6 KB task, 19 in it (a 165 KB one, read in 11 KB: 43; a large page in 4 KB records, from a server that agrees to them, about 33: ADR 0006)
constexpr size_t kIrcConnect = 44 * 1024;   // connecting, with its 6 KB task; online it holds 28, and its lines up to 12
constexpr size_t kSsh = 61 * 1024;         // opening a session (59, then 61 with 4 KB packets); open, it holds 49
constexpr size_t kScp = 89 * 1024;         // the copy over SFTP: a 200 KB upload with 4 KB pieces (a download: 88); SCP took 78
constexpr size_t kMeshStart = 28 * 1024;   // the node made and the card read back; running, it holds 18
constexpr size_t kBluetooth = 50 * 1024;   // held while it runs, the stack's; a phone connecting adds about 4
constexpr size_t kFileApp = 6 * 1024;      // Storage or Notes opening (3), and their list as it grows
constexpr size_t kRepeaterAdmin = 20 * 1024;  // Repeater Admin (M7 step 2): a login, three groups read and a trace, Bluetooth off (2026-12-10, v0.36.0-19); nothing held once left
// Older, not measured again with the commands above.
constexpr size_t kInstall = 72 * 1024;     // an install, with its 7 KB task: 65 in it (2026-11-20, from 94.4 free: 22.5 left), the connection, the install's buffers (about 8) and full 16 KB records
constexpr size_t kTlsStatic = 52 * 1024;   // a TLS connection before ADR 0006's dynamic buffers (ADR 0009): what carrying a download on is still counted from
}  // namespace cost
constexpr size_t floorFor(size_t featureCost) { return featureCost + kMargin; }
// The same, checked by a task that already has its `stack` (FreeRTOS's control block, ~350 B, in the margin).
constexpr size_t inTask(size_t featureCost, size_t stack) { return featureCost - stack + kMargin; }

// What can hold much memory, in the order advice names them: what freeing gives most first.
enum Holder : uint16_t {
    Bluetooth = 1 << 0,  // about 50 KB running; off only by a restart (ADR 0012)
    Ssh = 1 << 1,        // a session peaks at about 63 KB
    Scp = 1 << 2,
    Irc = 1 << 3,        // a TLS connection, its records up to 17 KB each
    Gemini = 1 << 4,     // a page in memory, or a fetch under way
    Scanner = 1 << 5,    // the LoRa Scanner's packet list
    Mesh = 1 << 6,       // the node, its tables and its history (~12 KB)
    Player = 1 << 8,     // a Sound File playing or paused, 38 to 90 KB by format: stopped, not closed
};

// What to do about `holders`, `except` the one asking (it can't close itself): "switch Bluetooth off (Settings >
// Network; it takes a restart)", "close SSH or IRC", "close IRC, or stop the Player", or "" when nothing open holds
// much.
std::string advice(uint16_t holders, uint16_t except = 0);

// "Not enough memory (`counts`): " and the advice; without advice, "Not enough memory (`counts`): try again in a
// moment". `counts`, as tlsShortfall() gives it: "38 KB free, 60 needed"; "" for none.
std::string refusal(const std::string& counts, uint16_t holders, uint16_t except = 0);

}  // namespace roro::memory
