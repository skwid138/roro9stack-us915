#include "platform/memory_holders.h"
#include "services/ssh_service.h"

#include <libssh/libssh.h>

#include "platform/libssh_util.h"
#include "platform/clock.h"
#include "platform/sys.h"
#include "tls_room.h"

namespace roro {

namespace {
// The terminal modes asked for with the pty: none, so the server's defaults (CR before LF, and so on). libssh
// 0.12 sends the local terminal's otherwise, and here stdin is the USB console, raw: prompts then started where
// the last line ended (2026-11-24).
const unsigned char kNoModes[] = {0};  // TTY_OP_END
}  // namespace

namespace {
constexpr uint32_t kStack = 20480;  // a session used 13 KB of it at most (measured)
constexpr int kPasswordTries = 3;

struct Locked {
    explicit Locked(void* lock) : lock_(static_cast<SemaphoreHandle_t>(lock)) { xSemaphoreTake(lock_, portMAX_DELAY); }
    ~Locked() { xSemaphoreGive(lock_); }
    SemaphoreHandle_t lock_;
};

}  // namespace

struct SshService::Run {
    SshService* service;
    std::string host, user, privateKey, known;
    int port, cols, rows;
};

SshService::SshService(Settings& settings) : settings_(settings), lock_(xSemaphoreCreateMutex()) {}

std::string SshService::status() const {
    Locked l(lock_);
    return status_;
}
std::string SshService::fingerprint() const {
    Locked l(lock_);
    return fingerprint_;
}
std::string SshService::remembered() const {
    Locked l(lock_);
    return remembered_;
}

void SshService::say(const std::string& what) {
    Locked l(lock_);
    status_ = what;
    revision_++;
}

void SshService::end(const std::string& why) {
    {
        Locked l(lock_);
        status_ = why;
        password_.assign(password_.size(), '\0');
        password_.clear();
        outgoing_.clear();
    }
    state_ = State::Ended;
    revision_++;
}

std::string SshService::connect(const term::SshTarget& target, int cols, int rows) {
    if (running_) return "A session is still closing: a moment";
    if (std::string why = net::roomBesideIrc(sys::freeHeap(), kNeedFree, ircConnected && ircConnected(),
                                                  memory::advice(memory::holders(), memory::Ssh)); !why.empty()) return why;
    target_ = target;
    {
        Locked l(lock_);
        term_.reset(new term::Terminal(cols, rows, kHistory));
        term_->reply = [this](const std::string& s) { outgoing_ += s; };  // called with the lock held, from feed()
        status_ = "Connecting to " + target.host;
        fingerprint_.clear();
        remembered_.clear();
        outgoing_.clear();
        resized_ = false;
    }
    stop_ = answered_ = trusted_ = opened_ = false;
    auto* run = new Run{this, target.host, target.user, settings_.getString(Setting::SshKey),
                        term::SshKnownHosts(settings_.getString(Setting::SshKnown)).fingerprintOf(target.hostPort()), target.port, cols, rows};
    state_ = State::Connecting;
    running_ = true;
    if (xTaskCreate(task, "ssh", kStack, run, 1, nullptr) != pdPASS) {
        running_ = false;
        delete run;
        end("Not enough memory for the session");
        return "Not enough memory for the session";
    }
    return "";
}

void SshService::clear() {
    if (state_ != State::Ended || running_) return;
    Locked l(lock_);
    term_.reset();
    status_.clear();
    state_ = State::Idle;
}

void SshService::disconnect() {
    stop_ = true;
    answered_ = true;  // whatever it was waiting for
}

void SshService::answerTrust(bool yes) {
    if (state_ != State::AskTrust) return;
    if (yes) {  // remembered from here on; on the main loop, where settings are written
        term::SshKnownHosts known(settings_.getString(Setting::SshKnown));
        known.remember(target_.hostPort(), fingerprint());
        settings_.setString(Setting::SshKnown, known.stored());
    }
    trusted_ = yes;
    answered_ = true;
}

void SshService::answerPassword(const std::string& password) {
    if (state_ != State::AskPassword) return;
    {
        Locked l(lock_);
        password_ = password;
    }
    answered_ = true;
}

void SshService::withTerminal(const std::function<void(term::Terminal&)>& use) {
    Locked l(lock_);
    if (term_) use(*term_);
}

void SshService::send(const std::string& bytes) {
    if (state_ != State::Open) return;
    Locked l(lock_);
    if (outgoing_.size() < 4096) outgoing_ += bytes;
}

void SshService::resize(int cols, int rows) {
    Locked l(lock_);
    if (term_) term_->resize(cols, rows);
    wantCols_ = cols;
    wantRows_ = rows;
    resized_ = true;
    revision_++;
}

void SshService::task(void* arg) {
    std::unique_ptr<Run> run(static_cast<Run*>(arg));
    SshService* self = run->service;
    self->session(*run);
    run.reset();
    self->running_ = false;
    vTaskDelete(nullptr);
}

void SshService::session(Run& run) {
    sshutil::startLibrary();
    ssh_session s = ssh_new();
    if (!s) return end("Not enough memory for the session");
    int verbosity = SSH_LOG_NOLOG;
    long timeout = 10;
    ssh_options_set(s, SSH_OPTIONS_HOST, run.host.c_str());
    ssh_options_set(s, SSH_OPTIONS_PORT, &run.port);
    ssh_options_set(s, SSH_OPTIONS_USER, run.user.c_str());
    ssh_options_set(s, SSH_OPTIONS_TIMEOUT, &timeout);
    ssh_options_set(s, SSH_OPTIONS_LOG_VERBOSITY, &verbosity);
    bool noConfigFiles = false;  // libssh 0.12 reads ~/.ssh/config and /etc/ssh/ssh_config otherwise: there are none
    ssh_options_set(s, SSH_OPTIONS_PROCESS_CONFIG, &noConfigFiles);
    auto fail = [&](const std::string& what) {
        std::string why = what;
        const char* detail = ssh_get_error(s);
        if (detail && *detail && what.back() == ':') {
            // lwIP reports a refused connection as one reset by the peer.
            std::string d = detail;
            if (d.find("reset by peer") != std::string::npos || d.find("refused") != std::string::npos) why = "Nothing listens there: the connection was refused";
            else if (d.find("imeout") != std::string::npos || d.find("timed out") != std::string::npos) why = "No answer from " + run.host;
            else why += " " + d;
        }
        ssh_disconnect(s);
        ssh_free(s);
        end(why);
    };
    auto waitForAnswer = [&]() {
        while (!answered_ && !stop_) vTaskDelay(pdMS_TO_TICKS(50));
        answered_ = false;
        return !stop_;
    };

    if (ssh_connect(s) != SSH_OK) return fail("No connection:");
    if (stop_) return fail("Stopped");

    // Is it the server it was last time? The first time, and when it has changed, the user decides.
    std::string seen = sshutil::fingerprintOf(s);
    if (seen.empty()) return fail("The server showed no key");
    if (seen != run.known) {
        {
            Locked l(lock_);
            fingerprint_ = seen;
            remembered_ = run.known;
        }
        say("Is this the right server?");
        state_ = State::AskTrust;
        revision_++;
        if (!waitForAnswer() || !trusted_) return fail(stop_ ? "Stopped" : "Not trusted: not connected");
        state_ = State::Connecting;
    }
    say("Logging in as " + run.user);

    // This device's key first, if it has one and the server takes keys; then a password.
    int rc = ssh_userauth_none(s, nullptr);
    int methods = ssh_userauth_list(s, nullptr);
    if (rc != SSH_AUTH_SUCCESS && !run.privateKey.empty() && (methods & SSH_AUTH_METHOD_PUBLICKEY)) {
        ssh_key key = nullptr;
        if (ssh_pki_import_privkey_base64(run.privateKey.c_str(), nullptr, nullptr, nullptr, &key) == SSH_OK) {
            rc = ssh_userauth_publickey(s, nullptr, key);
            ssh_key_free(key);
        }
    }
    run.privateKey.assign(run.privateKey.size(), '\0');
    for (int tries = 0; rc != SSH_AUTH_SUCCESS && tries < kPasswordTries; tries++) {
        if (!(methods & (SSH_AUTH_METHOD_PASSWORD | SSH_AUTH_METHOD_INTERACTIVE))) return fail("The server takes neither this key nor a password");
        say(tries ? "Wrong password" : "");
        state_ = State::AskPassword;
        revision_++;
        if (!waitForAnswer()) return fail("Stopped");
        state_ = State::Connecting;
        say("Logging in as " + run.user);
        std::string password;
        {
            Locked l(lock_);
            password.swap(password_);
        }
        if (methods & SSH_AUTH_METHOD_PASSWORD) rc = ssh_userauth_password(s, nullptr, password.c_str());
        else {  // asked as questions: every one that hides its answer gets the password
            rc = ssh_userauth_kbdint(s, nullptr, nullptr);
            for (int round = 0; rc == SSH_AUTH_INFO && round < 4; round++) {
                int n = ssh_userauth_kbdint_getnprompts(s);
                for (int i = 0; i < n; i++) ssh_userauth_kbdint_setanswer(s, static_cast<unsigned>(i), password.c_str());
                rc = ssh_userauth_kbdint(s, nullptr, nullptr);
            }
        }
        password.assign(password.size(), '\0');
        if (rc == SSH_AUTH_ERROR) return fail("Login failed:");
    }
    if (rc != SSH_AUTH_SUCCESS) return fail("Wrong password, three times");

    ssh_channel ch = ssh_channel_new(s);
    int cols, rows;
    {
        Locked l(lock_);
        cols = resized_ ? wantCols_ : run.cols;
        rows = resized_ ? wantRows_ : run.rows;
        resized_ = false;
    }
    if (!ch || ssh_channel_open_session(ch) != SSH_OK || ssh_channel_request_pty_size_modes(ch, "xterm", cols, rows, kNoModes, sizeof kNoModes) != SSH_OK ||
        ssh_channel_request_shell(ch) != SSH_OK) {
        if (ch) ssh_channel_free(ch);
        return fail("No shell:");
    }
    say("");
    opened_ = true;
    state_ = State::Open;
    revision_++;

    std::string why = "The session ended";
    uint8_t buf[512];
    while (!stop_) {
        int waiting = ssh_channel_poll_timeout(ch, 20, 0);  // also where it sleeps when nothing happens
        if (waiting == SSH_ERROR || waiting == SSH_EOF) break;
        bool busy = false;
        for (int std_err = 0; std_err < 2; std_err++) {
            int n = ssh_channel_read_nonblocking(ch, buf, sizeof buf, std_err);
            if (n > 0) {
                Locked l(lock_);
                term_->feed(buf, static_cast<size_t>(n));
                revision_++;
                busy = true;
            }
        }
        std::string out;
        int newCols = 0, newRows = 0;
        {
            Locked l(lock_);
            out.swap(outgoing_);
            if (resized_) {
                newCols = wantCols_;
                newRows = wantRows_;
                resized_ = false;
            }
        }
        if (newCols) ssh_channel_change_pty_size(ch, newCols, newRows);
        if (!out.empty() && ssh_channel_write(ch, out.data(), static_cast<uint32_t>(out.size())) < 0) {
            why = "The connection was lost";
            break;
        }
        if (ssh_channel_is_eof(ch) || !ssh_channel_is_open(ch)) break;
        if (!ssh_is_connected(s)) {
            why = "The connection was lost";
            break;
        }
        if (!busy && out.empty()) vTaskDelay(pdMS_TO_TICKS(5));
    }
    if (stop_) why = "Disconnected";
    ssh_channel_close(ch);
    ssh_channel_free(ch);
    ssh_disconnect(s);
    ssh_free(s);
    end(why);
}

// On a task of its own for its stack; the main loop waits the moment it takes.
std::string SshService::makeKey() {
    struct Made {
        std::string priv, pub, why;
        std::atomic<bool> done{false};
    };
    auto made = std::make_shared<Made>();
    auto* arg = new std::shared_ptr<Made>(made);
    auto work = [](void* p) {
        std::shared_ptr<Made> m = *static_cast<std::shared_ptr<Made>*>(p);
        delete static_cast<std::shared_ptr<Made>*>(p);
        sshutil::startLibrary();
        ssh_key key = nullptr, pub = nullptr;
        char *b64 = nullptr, *pub64 = nullptr;
        if (ssh_pki_generate_key(SSH_KEYTYPE_ED25519, nullptr, &key) != SSH_OK) m->why = "The key couldn't be made";
        else if (ssh_pki_export_privkey_base64(key, nullptr, nullptr, nullptr, &b64) != SSH_OK || ssh_pki_export_privkey_to_pubkey(key, &pub) != SSH_OK ||
                 ssh_pki_export_pubkey_base64(pub, &pub64) != SSH_OK)
            m->why = "The key couldn't be written out";
        else {
            m->priv = b64;
            m->pub = std::string("ssh-ed25519 ") + pub64 + " roro9stack";
        }
        if (b64) ssh_string_free_char(b64);
        if (pub64) ssh_string_free_char(pub64);
        if (pub) ssh_key_free(pub);
        if (key) ssh_key_free(key);
        m->done = true;
        vTaskDelete(nullptr);
    };
    if (xTaskCreate(work, "sshkey", 16384, arg, 1, nullptr) != pdPASS) {
        delete arg;
        return "Not enough memory to make a key";
    }
    for (int waited = 0; !made->done && waited < 10000; waited += 20) delayMs(20);
    if (!made->done) return "Making the key took too long";
    if (!made->why.empty()) return made->why;
    if (!settings_.setString(Setting::SshKey, made->priv) || !settings_.setString(Setting::SshPublic, made->pub)) return "The key couldn't be stored";
    return "";
}

}  // namespace roro
