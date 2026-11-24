#include "platform/memory_holders.h"
#include "services/scp_service.h"
#include "part_file.h"
#include "platform/sd_card_port.h"

#include <algorithm>

#include <libssh/libssh.h>

#include "platform/libssh_util.h"
#include "platform/clock.h"
#include "platform/sys.h"
#include "tls_room.h"
#include "platform/card.h"

namespace roro {

namespace {
constexpr uint32_t kStack = 20480;  // as the SSH Service's
constexpr size_t kPiece = 4096;

std::string baseName(const std::string& path) {
    size_t slash = path.rfind('/');
    return slash == std::string::npos ? path : path.substr(slash + 1);
}
}  // namespace

struct ScpService::Job {
    ScpService* owner;
    Console::Origin from;
    term::ScpArgs args;
    std::string privateKey, known;

    bool stopped() const { return owner->stop_; }
    bool onCard(const std::function<void()>& work) { return owner->storage_.runAndWait(work); }
    void run();
    bool login(ssh_session s);
    void upload(ssh_session s);
    void download(ssh_session s);
};

std::string ScpService::start(const term::ScpArgs& args, bool sshOpen) {
    if (busy_) return "A copy is running: `cancel` stops it";
    if (sshOpen) return "An SSH session is open: close it first, there isn't memory for both";
    if (std::string why = net::roomBesideIrc(sys::freeHeap(), kNeedFree, ircConnected && ircConnected(),
                                                  memory::advice(memory::holders(), memory::Scp)); !why.empty()) return why;
    std::string key = settings_.getString(Setting::SshKey);
    if (!args.upload) {
        if (std::string why = files_.whyReadOnly(args.local, false); !why.empty()) return why;
        bool exists = false;
        if (!storage_.runAndWait([&]() { exists = card::exists(args.local.c_str()); })) return "The card isn't answering";
        if (exists && !args.replace) return args.local + " exists already: scp -f replaces it";
    }
    auto* job = new Job{this, console.origin(), args, key, term::SshKnownHosts(settings_.getString(Setting::SshKnown)).fingerprintOf(args.target.hostPort())};
    stop_ = asking_ = answered_ = false;
    busy_ = true;
    if (xTaskCreate(task, "scp", kStack, job, 1, nullptr) != pdPASS) {
        busy_ = false;
        job->privateKey.assign(job->privateKey.size(), '\0');
        delete job;
        return "Not enough memory for it";
    }
    return "";
}

void ScpService::task(void* arg) {
    Job* job = static_cast<Job*>(arg);
    {
        Console::As as(job->from);
        job->run();
    }
    job->privateKey.assign(job->privateKey.size(), '\0');
    ScpService* owner = job->owner;
    delete job;
    owner->busy_ = false;
    vTaskDelete(nullptr);
}

void ScpService::answer(const std::string& password) {
    if (!asking_) return;
    password_ = password;
    asking_ = false;
    answered_ = true;
}

// This device's key first, then the password, three tries: asked in the Shell that typed the command.
bool ScpService::Job::login(ssh_session s) {
    int rc = ssh_userauth_none(s, nullptr);
    if (rc == SSH_AUTH_SUCCESS) return true;
    int methods = ssh_userauth_list(s, nullptr);
    if (!privateKey.empty() && (methods & SSH_AUTH_METHOD_PUBLICKEY)) {
        ssh_key key = nullptr;
        if (ssh_pki_import_privkey_base64(privateKey.c_str(), nullptr, nullptr, nullptr, &key) == SSH_OK) {
            rc = ssh_userauth_publickey(s, nullptr, key);
            ssh_key_free(key);
        }
    }
    privateKey.assign(privateKey.size(), '\0');
    if (rc == SSH_AUTH_SUCCESS) return true;
    if (!(methods & (SSH_AUTH_METHOD_PASSWORD | SSH_AUTH_METHOD_INTERACTIVE))) {
        console.println("scp: error the server takes neither this device's key nor a password");
        return false;
    }
    if (from != Console::Origin::Shell) {
        console.println("scp: error the server doesn't know this device's key, and a password is only asked in the Shell");
        return false;
    }
    for (int tries = 0; tries < 3 && !stopped(); tries++) {
        console.printf("scp: %s's password for %s (Back cancels):\n", args.target.user.c_str(), args.target.host.c_str());
        owner->answered_ = false;
        owner->asking_ = true;
        while (!owner->answered_ && !stopped()) vTaskDelay(pdMS_TO_TICKS(50));
        owner->asking_ = false;
        if (stopped()) break;
        std::string password;
        password.swap(owner->password_);
        if (methods & SSH_AUTH_METHOD_PASSWORD) rc = ssh_userauth_password(s, nullptr, password.c_str());
        else {  // asked as questions: every one gets the password
            rc = ssh_userauth_kbdint(s, nullptr, nullptr);
            for (int round = 0; rc == SSH_AUTH_INFO && round < 4; round++) {
                int n = ssh_userauth_kbdint_getnprompts(s);
                for (int i = 0; i < n; i++) ssh_userauth_kbdint_setanswer(s, static_cast<unsigned>(i), password.c_str());
                rc = ssh_userauth_kbdint(s, nullptr, nullptr);
            }
        }
        password.assign(password.size(), '\0');
        if (rc == SSH_AUTH_SUCCESS) return true;
        if (rc == SSH_AUTH_ERROR) break;
        console.println("scp: wrong password");
    }
    console.println(stopped() ? "scp: stopped" : "scp: error not logged in");
    return false;
}

void ScpService::Job::run() {
    sshutil::startLibrary();
    ssh_session s = ssh_new();
    if (!s) return (void)console.println("scp: error not enough memory");
    int verbosity = SSH_LOG_NOLOG, port = args.target.port;
    long timeout = 10;
    ssh_options_set(s, SSH_OPTIONS_HOST, args.target.host.c_str());
    ssh_options_set(s, SSH_OPTIONS_PORT, &port);
    ssh_options_set(s, SSH_OPTIONS_USER, args.target.user.c_str());
    ssh_options_set(s, SSH_OPTIONS_TIMEOUT, &timeout);
    ssh_options_set(s, SSH_OPTIONS_LOG_VERBOSITY, &verbosity);
    bool noConfigFiles = false;  // libssh 0.12 reads ~/.ssh/config and /etc/ssh/ssh_config otherwise: there are none
    ssh_options_set(s, SSH_OPTIONS_PROCESS_CONFIG, &noConfigFiles);
    if (ssh_connect(s) != SSH_OK) {
        console.printf("scp: error no connection to %s: %s\n", args.target.hostPort().c_str(), ssh_get_error(s));
    } else if (known.empty()) {
        console.printf("scp: error %s is not a server this device trusts yet: connect with the SSH App once\n", args.target.hostPort().c_str());
    } else if (sshutil::fingerprintOf(s) != known) {
        console.printf("scp: error %s showed a different key than the one remembered: not connected\n", args.target.hostPort().c_str());
    } else if (login(s)) {
        if (args.upload) upload(s);
        else download(s);
    }
    ssh_disconnect(s);
    ssh_free(s);
}

void ScpService::Job::upload(ssh_session s) {
    // The remote path is where the file goes; the name pushed is only used if that is a folder.
    ssh_scp scp = ssh_scp_new(s, SSH_SCP_WRITE, args.remote.c_str());
    if (!scp || ssh_scp_init(scp) != SSH_OK) {
        console.printf("scp: error %s\n", ssh_get_error(s));
        if (scp) ssh_scp_free(scp);
        return;
    }
    File f;
    size_t size = 0;
    bool opened = onCard([&]() {
        f = card::open(args.local.c_str());
        if (f && !f.isDirectory()) size = f.size();
        else if (f) f.close();
    });
    if (!opened || !f) {
        console.printf("scp: error cannot read %s\n", args.local.c_str());
        ssh_scp_close(scp);
        ssh_scp_free(scp);
        return;
    }
    console.printf("scp: %s (%u bytes) to %s:%s\n", args.local.c_str(), (unsigned)size, args.target.text().c_str(), args.remote.c_str());
    bool ok = ssh_scp_push_file(scp, baseName(args.local).c_str(), size, 0644) == SSH_OK;
    uint8_t buf[kPiece];
    uint32_t started = nowMs();
    size_t sent = 0;
    while (ok && sent < size && !stopped()) {
        int n = 0;
        bool answered = onCard([&]() { n = f.read(buf, std::min(sizeof buf, size - sent)); });
        if (!answered) {
            console.println("scp: error the card isn't answering");
            ok = false;
            break;
        }
        if (n <= 0) {
            console.printf("scp: error the card stopped reading at %u of %u\n", (unsigned)sent, (unsigned)size);
            ok = false;
            break;
        }
        if (ssh_scp_write(scp, buf, static_cast<size_t>(n)) != SSH_OK) {
            console.printf("scp: error %s\n", ssh_get_error(s));
            ok = false;
            break;
        }
        sent += static_cast<size_t>(n);
    }
    if (!onCard([&]() { f.close(); })) {  // closed on the card's task, never on this one
        File held = f;
        f = File();
        owner->storage_.runJob([held]() mutable {
            if (held) held.close();
        });
    }
    if (ok && stopped()) console.printf("scp: stopped at %u of %u bytes\n", (unsigned)sent, (unsigned)size);
    else if (ok) console.printf("scp: sent %u bytes in %lu ms\n", (unsigned)sent, (unsigned long)(nowMs() - started));
    else if (!ok && sent == 0) console.printf("scp: error the server refused it: %s\n", ssh_get_error(s));
    ssh_scp_close(scp);
    ssh_scp_free(scp);
}

void ScpService::Job::download(ssh_session s) {
    ssh_scp scp = ssh_scp_new(s, SSH_SCP_READ, args.remote.c_str());
    if (!scp || ssh_scp_init(scp) != SSH_OK) {
        console.printf("scp: error %s\n", ssh_get_error(s));
        if (scp) ssh_scp_free(scp);
        return;
    }
    // Into a part file, read back, renamed once it is all there (lib/files' PartFile, as for every file put on
    // the card): a failure never leaves half a file under the real name. Its file is opened and closed on the
    // storage task, in the jobs below.
    struct Incoming {
        SdCardPort port;
        files::PartFile part;
        Incoming(const std::string& path, uint32_t size) : part(port, path, size) {}
    };
    std::shared_ptr<Incoming> in;
    bool ok = false, unanswered = false;
    size_t got = 0, size = 0;
    uint32_t started = nowMs();
    if (ssh_scp_pull_request(scp) != SSH_SCP_REQUEST_NEWFILE) {
        const char* why = ssh_get_error(s);
        console.printf("scp: error %s\n", why && *why ? why : "that isn't a plain file: scp copies one file");
    } else {
        size = static_cast<size_t>(ssh_scp_request_get_size64(scp));
        ssh_scp_accept_request(scp);
        console.printf("scp: %s:%s (%u bytes) to %s\n", args.target.text().c_str(), args.remote.c_str(), (unsigned)size, args.local.c_str());
        in = std::make_shared<Incoming>(args.local, static_cast<uint32_t>(size));
        std::string refused = "the card isn't answering";
        onCard([&]() { refused = in->part.begin(); });  // room for it, its folders, an empty .part
        if (!refused.empty()) console.printf("scp: error %s\n", refused.c_str());
        ok = refused.empty();
        uint8_t buf[kPiece];
        while (ok && got < size && !stopped()) {
            int n = ssh_scp_read(scp, buf, std::min(sizeof buf, size - got));
            if (n <= 0) {
                console.printf("scp: error the connection ended at %u of %u bytes\n", (unsigned)got, (unsigned)size);
                ok = false;
                break;
            }
            bool written = false;
            bool answered = onCard([&]() { written = in->part.append(buf, static_cast<size_t>(n)); });
            if (!answered) unanswered = true;
            if (!written) {
                console.println(answered ? "scp: error the card refused the write: is it full?" : "scp: error the card isn't answering");
                ok = false;
                break;
            }
            got += static_cast<size_t>(n);
        }
        if (ok && got < size) ok = false, console.printf("scp: stopped at %u of %u bytes\n", (unsigned)got, (unsigned)size);
    }
    bool ran = true, placed = false;
    std::string why;
    if (in) {
        // A card that didn't answer a write gets no second 2 s wait: the clean-up below is queued instead. Read
        // back a slice a wait: a whole large file at once would outlast it.
        ran = !unanswered;
        for (bool done = !ok; ran && !done;) ran = onCard([&]() { done = in->part.checkSome(32 * 1024); });
        if (ran) ran = onCard([&]() {
            if (ok) why = in->part.checkResult(nullptr);
            if (ok && why.empty()) why = in->part.place(), placed = why.empty();
            in->part.abandon();  // the .part goes, unless it was checked whole (its rename failed)
        });
        if (!ran) owner->storage_.runJob([in]() { in->part.abandon(); });  // when the card answers again
    }
    if (!ran) {
        if (!unanswered) console.println("scp: error the card isn't answering");  // said once
    } else if (ok && !placed) {
        console.printf("scp: error %s\n", why.c_str());
    } else if (ok) {
        console.printf("scp: received %u bytes in %lu ms\n", (unsigned)got, (unsigned long)(nowMs() - started));
    }
    ssh_scp_close(scp);
    ssh_scp_free(scp);
}

}  // namespace roro
