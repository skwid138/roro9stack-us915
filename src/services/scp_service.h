#pragma once

#include <functional>
#include <atomic>
#include <memory>
#include <string>

#include "memory_room.h"
#include "platform/console.h"
#include "scp_args.h"
#include "services/file_ops.h"
#include "services/storage_service.h"
#include "settings.h"

namespace roro {

// `scp`: one file between the card and a server, over SSH, on a task of its own that prints to the
// console that asked. The file goes over the server's SFTP, not the old SCP protocol, which libssh 0.12
// deprecates; OpenSSH's own scp has done the same since 9.0, so the command and this Service keep the name. It logs in with this device's key and, if the server doesn't
// know it, asks for the password: but only when the command was typed in the Shell, which draws
// the question masked (asking(), answer()). It goes only to servers the SSH App has already been
// told to trust. One at a time, and not while an SSH session is open (they don't fit in memory
// together).
class ScpService {
   public:
    static constexpr size_t kNeedFree = memory::floorFor(memory::cost::kScp);  // 99 KB: an upload peaks at 89 (memory_room.h)

    ScpService(Settings& settings, StorageService& storage, FileOps& files) : settings_(settings), storage_(storage), files_(files) {}

    // True while IRC is connected, or connecting: a copy then also leaves IRC's next TLS record room
    // (lib/net/src/tls_room.h, needBesideIrc).
    std::function<bool()> ircConnected;

    // "" when it started, or why not.
    std::string start(const term::ScpArgs& args, bool sshOpen);
    void cancel() {
        stop_ = true;
        asking_ = false;
        answered_ = true;  // whatever it was waiting for
    }
    bool busy() const { return busy_; }
    // The password is wanted (for user@host, in `who`); the Shell calls answer() with what was typed.
    bool asking() const { return asking_; }
    void answer(const std::string& password);

   private:
    struct Job;
    static void task(void* arg);

    Settings& settings_;
    StorageService& storage_;
    FileOps& files_;
    std::atomic<bool> busy_{false}, stop_{false}, asking_{false}, answered_{false};
    std::string password_;  // written by answer() before answered_ is set, read by the task after
};

}  // namespace roro
