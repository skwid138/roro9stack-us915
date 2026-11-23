#include "update_service.h"
#include "platform/counted_client.h"

#include <esp_log.h>

#include <esp_ota_ops.h>

#include <memory>
#include <new>

#include <ctime>

#include "http_head.h"
#include "resume.h"
#include "platform/https_get.h"
#include "platform/tls_heap.h"
#include "platform/ota_device.h"
#include "platform/system_info.h"
#include "probation.h"
#include "update_parser.h"
#include "version.h"
#include "platform/clock.h"
#include "platform/card.h"

namespace roro {

// Where an Update File comes from: the network or a file on the SD card.
class UpdateSource {
   public:
    virtual ~UpdateSource() = default;
    // Bytes read, 0 at the end of the file, -1 on an error or a stall.
    virtual int read(uint8_t* buf, size_t len) = 0;
    virtual void reply(const std::string& line) { (void)line; }
};

namespace {

constexpr uint32_t kStallMs = 10000;
constexpr uint32_t kForceRestartMs = 90000;  // the main loop waits up to 60 s for someone typing
constexpr size_t kChunk = 4096;

class NetSource : public UpdateSource {
   public:
    explicit NetSource(net::TcpClient& c) : c_(c) {}
    int read(uint8_t* buf, size_t len) override {
        uint32_t since = nowMs();
        while (!c_.available()) {
            if (!c_.connected()) return 0;  // the sender closed its side: end of file
            if (nowMs() - since > kStallMs) return -1;
            delayMs(5);
        }
        return c_.read(buf, len);
    }
    void reply(const std::string& line) override {
        c_.print((line + "\n").c_str());
        c_.flush();
    }

   private:
    net::TcpClient& c_;
};

class FileSource : public UpdateSource {
   public:
    explicit FileSource(File& f) : f_(f) {}
    int read(uint8_t* buf, size_t len) override { return static_cast<int>(f_.read(buf, len)); }

   private:
    File& f_;
};

// A release being downloaded from Gitea: the same bytes a push or a card would give. When the
// connection breaks, it is opened again for the rest of the file (issue #54): what was written
// to the slot stays, and the parser never sees the break.
class GiteaSource : public UpdateSource {
   public:
    static constexpr uint32_t kWifiWaitMs = 60000;  // for Wi-Fi to come back, before each try
    static constexpr uint32_t kPauseMs = 2000;

    GiteaSource(HttpsGet& get, const release::Url& url, WifiService& wifi, long cutAfter, long flipAt)
        : get_(get), url_(url), wifi_(wifi), total_(get.contentLength()), etag_(get.head().etag), cut_(cutAfter), flip_(flipAt) {}

    int read(uint8_t* buf, size_t len) override {
        for (;;) {
            // Debug: each connection "breaks" after cut_ bytes.
            int n = cut_ >= 0 && pos_ - openedAt_ >= cut_ ? -1 : get_.read(buf, len);
            if (n > 0 && flip_ >= pos_ && flip_ < pos_ + n) buf[flip_ - pos_] ^= 1;  // and a byte "arrives wrong"
            if (n > 0) pos_ += n;
            if (n >= 0) return n;
            if (!resume()) return -1;
        }
    }
    int resumes() const { return policy_.resumes(); }
    const std::string& why() const { return why_; }  // why it gave up, when it did

   private:
    bool resume() {
        // Without a length there is no knowing what "the rest" is.
        while (total_ > 0 && pos_ < total_ && policy_.again(pos_)) {
            get_.close();
            delayMs(kPauseMs);
            uint32_t since = nowMs();
            while (wifi_.state() != WifiController::State::Connected && nowMs() - since < kWifiWaitMs) delayMs(250);
            if (wifi_.state() != WifiController::State::Connected) {
                why_ = "Wi-Fi did not come back";
                continue;
            }
            why_ = get_.openFrom(url_.host, url_.path, "application/octet-stream", pos_, release::ifRangeFor(etag_));
            if (!why_.empty()) continue;  // no connection yet: another try, while the policy allows
            why_ = release::resumeRefusal(get_.head(), pos_, total_, etag_);
            if (!why_.empty()) return false;  // it answered, and it is not the rest of this file
            openedAt_ = pos_;
            ESP_LOGW("update", "carrying on from byte %ld of %ld (try %d)", pos_, total_, policy_.resumes());
            return true;
        }
        if (why_.empty()) why_ = "The download broke";
        return false;
    }

    HttpsGet& get_;
    release::Url url_;
    WifiService& wifi_;
    long total_;
    std::string etag_, why_;
    release::ResumePolicy policy_;
    long cut_, flip_, pos_ = 0, openedAt_ = 0;
};

constexpr time_t kClockSetAfter = 1700000000;  // anything earlier is the clock's default

}  // namespace

UpdateService::UpdateService(KeyValueStore& store, WifiService& wifi, SavedNetworks& saved, StorageService& storage,
                             EventBus& bus, const Settings& settings)
    : store_(store), wifi_(wifi), saved_(saved), storage_(storage), bus_(bus), settings_(settings) {
}

void UpdateService::notify(const std::string& text, NotificationLevel level) {
    bus_.publish(Event::withText(EventType::Notification, text.c_str(), static_cast<int32_t>(level)));
}

// A line in the record of updates on the card (issue #52): the firmware can change without
// anyone looking, so what was installed and when is written down.
void UpdateService::record(const std::string& what) {
    time_t now = time(nullptr);
    char when[24] = "undated";
    if (now >= kClockSetAfter) {
        struct tm t;
        gmtime_r(&now, &t);
        strftime(when, sizeof when, "%Y-%m-%d %H:%M UTC", &t);
    }
    storage_.appendLine(kRecordPath, std::string(when) + " " + what);
}

bool UpdateService::takeOffer(std::string& tag) {
    if (!offer_) return false;
    offer_ = false;
    tag = offered_;
    return true;
}

std::string UpdateService::incomingVersion() const { return incoming_; }

void UpdateService::start() {
    // Probation: new firmware boots "pending verify" until it marks itself valid.
    esp_ota_img_states_t state;
    probation_ = esp_ota_get_state_partition(esp_ota_get_running_partition(), &state) == ESP_OK &&
                 state == ESP_OTA_IMG_PENDING_VERIFY;

    // A pending update that isn't the running version means the bootloader rolled it back.
    std::string pending, from;
    store_.getString("ota_pending", pending);
    store_.getString("ota_from", from);
    if (!pending.empty() && pending != versionString()) {
        notify("Update to " + pending + " failed, back on " + versionString(), NotificationLevel::Warning);
        record(pending + " failed and was undone: back on " + versionString());
        store_.putString("ota_auto", "");
        store_.putString("ota_failed", pending);  // not announced again until there's a newer one (Q168)
        store_.putString("ota_pending", "");
    }

    server_.reset(new net::TcpServer(kPort));
}

bool UpdateService::spawn() {
    bool expected = false;
    if (!working_.compare_exchange_strong(expected, true)) return true;  // there already
    if (xTaskCreate(taskEntry, "update", kTaskStack, this, 1, nullptr) != pdPASS) {
        working_ = false;
        return false;
    }
    return true;
}

void UpdateService::bootGuard(KeyValueStore& store) {
    esp_ota_img_states_t state;
    bool probation = esp_ota_get_state_partition(esp_ota_get_running_partition(), &state) == ESP_OK &&
                     state == ESP_OTA_IMG_PENDING_VERIFY;
    system_info::recordSlotVersion(store, esp_ota_get_running_partition(), versionString());
    int32_t attempts = 0;
    store.getInt("ota_attempts", attempts);
    if (Probation::rollBackAtBoot(probation, attempts)) {
        store.putInt("ota_attempts", 0);
        esp_ota_mark_app_invalid_rollback_and_reboot();  // does not return when there's a previous image
    }
    store.putInt("ota_attempts", probation ? attempts + 1 : 0);
}

void UpdateService::tick(uint32_t nowMs) {
    scheduleDailyCheck(nowMs);
    listen();
    if (request_ != Request::None && !spawn()) {
        Request r = request_;
        request_ = Request::None;
        gitea_.fail("Not enough memory: close a Gemini page");
        if (r == Request::Install) notify("Update refused: not enough memory", NotificationLevel::Warning);
    }
    if (!probation_) return;
    bool wifiConfigured = settings_.getBool(Setting::WifiEnabled) && saved_.count() > 0;
    bool wifiUp = wifi_.state() == WifiController::State::Connected;
    switch (Probation::judge(nowMs, firstFrame_, wifiConfigured, wifiUp)) {
        case Probation::Verdict::Wait: break;
        case Probation::Verdict::Confirm:
            esp_ota_mark_app_valid_cancel_rollback();
            probation_ = false;
            store_.putString("ota_pending", "");
            store_.putInt("ota_attempts", 0);
            notify(std::string("Updated to ") + versionString(), NotificationLevel::Info);
            {
                std::string from, automatic;
                store_.getString("ota_from", from);
                store_.getString("ota_auto", automatic);
                record(std::string(versionString()) + " installed" + (automatic == versionString() ? " by itself" : "") +
                       (from.empty() ? "" : ", from " + from));
                store_.putString("ota_auto", "");
            }
            break;
        case Probation::Verdict::RollBack:
            // ota_pending still names this version: the previous firmware will report the failure.
            store_.putInt("ota_attempts", 0);
            delayMs(200);
            esp_ota_mark_app_invalid_rollback_and_reboot();
            break;
    }
}

void UpdateService::install(UpdateSource& source, const char* via) {
    EcdsaVerifier verifier;
    EspOtaSink sink;
    UpdateParser parser(verifier, sink, sink.capacity(), versionString());
    // Not `new`: it throws when the heap is short, and an exception here ends in abort() (seen in M6 step 1,
    // an Update File pushed while IRC was taking the memory). Refused instead.
    std::unique_ptr<uint8_t[]> buf(new (std::nothrow) uint8_t[kChunk]);
    if (!buf) {
        notify("Update refused: not enough memory", NotificationLevel::Warning);
        return;
    }
    incoming_.clear();
    percent_ = 0;
    phase_ = Phase::Receiving;

    bool ok = false;
    for (;;) {
        int n = source.read(buf.get(), kChunk);
        if (n < 0) break;  // stalled or broken: aborted below
        if (n == 0) {
            ok = parser.end();
            break;
        }
        parser.feed(buf.get(), n);
        if (incoming_.empty() && parser.state() == UpdateParser::State::Image) incoming_ = parser.version();
        percent_ = parser.percent();
        if (parser.state() == UpdateParser::State::Failed) break;
        if (parser.complete()) {  // all announced bytes are here: answer while the connection is open
            ok = parser.end();
            break;
        }
    }
    if (!ok && parser.error().empty()) parser.end();  // e.g. a stall: abort the slot

    if (ok) {
        store_.putString("ota_pending", parser.version());
        system_info::recordSlotVersion(store_, esp_ota_get_boot_partition(), parser.version().c_str());
        store_.putString("ota_from", versionString());
        source.reply("OK " + parser.version() + (parser.isDowngrade() ? " (older than the installed one)" : ""));
        notify("Update " + parser.version() + " installed (" + via + "), restarting", NotificationLevel::Info);
        phase_ = Phase::Installed;
    } else {
        std::string why = parser.error().empty() ? "transfer interrupted" : parser.error();
        source.reply("ERR " + why);
        notify("Update refused: " + why, NotificationLevel::Warning);
        phase_ = Phase::Idle;
    }
}

void UpdateService::installFromSd(const std::string& path) {
    if (phase_ != Phase::Idle) return;
    storage_.runJob([this, path]() {
        File f = card::open(path.c_str());
        if (!f) {
            notify("Can't open " + path, NotificationLevel::Warning);
            return;
        }
        FileSource src(f);
        install(src, "SD card");
        f.close();
    });
}

std::string UpdateService::failedVersion() const {
    std::string failed;
    store_.getString("ota_failed", failed);
    return failed;
}

std::string UpdateService::requestInstall(const std::string& tag, bool automatic) {
    if (phase_ != Phase::Idle || giteaBusy()) return "Busy with something else";
    if (wifi_.state() != WifiController::State::Connected) return "No Wi-Fi";
    release::Release r;
    if (!gitea_.find(tag, r)) return "Look for releases first";
    if (!release::trustedAssetUrl(r.otaUrl)) return "That download isn't on the project's server";
    store_.putString("ota_auto", automatic ? tag : "");
    installTag_ = tag;
    request_ = Request::Install;
    return "";
}

// Once a day while Wi-Fi is up and the Clock is set (Q165). Skipped, and tried again later, when
// something else is going on or memory is short; never during Probation or an install.
void UpdateService::scheduleDailyCheck(uint32_t nowMs) {
    if (!dailyCheck_ || !settings_.getBool(Setting::CheckUpdates)) return;
    if (static_cast<int32_t>(nowMs - nextCheckMs_) < 0 || probation_ || phase_ != Phase::Idle || giteaBusy()) return;
    if (wifi_.state() != WifiController::State::Connected) return;
    time_t now = time(nullptr);
    if (now < kClockSetAfter) return;
    int32_t today = static_cast<int32_t>(now / 86400), last = 0;
    store_.getInt("rel_day", last);
    std::string found;
    store_.getString("rel_found", found);
    if (!release::dailyCheckDue(today, last, found, runningVersion(), failedVersion(), checkedThisBoot_)) {
        nextCheckMs_ = nowMs + 3600000;  // look again in an hour, in case the day has turned
        return;
    }
    // Never at IRC's expense (Q172): while IRC is connected, this waits. And not without the room the request
    // will find once its task is made (its stack, and about 0.5 KB of task control block), or it would fail
    // every half hour.
    if (ircOpen() || !tlsShortfallNow(HttpsGet::kNeedFreeForAnswer + kTaskStack + 512).empty()) {
        nextCheckMs_ = nowMs + 600000;
        return;
    }
    nextCheckMs_ = nowMs + 1800000;  // if this one fails
    request_ = Request::BackgroundCheck;
}

// What a person asked for (a check, a list, an install) makes IRC step aside for its time, whenever IRC is
// connected (R1, Q172): both may fit in the heap now (ADR 0006's dynamic buffers), but each record IRC
// receives can take back up to 16 KB of it at any moment, under an install.
bool UpdateService::makeRoom(size_t needFree) {
    auto room = [needFree]() { return tlsShortfallNow(needFree).empty(); };
    if (!ircOpen() && room()) return true;
    if (!holdMemory) return !ircOpen() && room();
    held_ = true;
    holdMemory(true);
    for (int i = 0; i < 40 && (ircOpen() || !room()); i++) delayMs(100);  // its TLS session goes
    return !ircOpen() && room();
}

void UpdateService::serve() {
    Request r = request_;
    if (r == Request::None) return;
    request_ = Request::None;
    serving_ = true;
    held_ = false;
    if (r != Request::BackgroundCheck && r != Request::None) {
        size_t need = r == Request::Install ? HttpsGet::kNeedFree : HttpsGet::kNeedFreeForAnswer;
        if (!makeRoom(need)) {
            // IRC has stepped aside by now, but its Buffers stay: what is left to free is a Gemini page, or IRC.
            std::string shortfall = tlsShortfallNow(need);
            gitea_.fail("Not enough memory" + (shortfall.empty() ? "" : " (" + shortfall + ")") + ": close a Gemini page or stop IRC");
            if (r == Request::Install) notify("Update refused: not enough memory", NotificationLevel::Warning);
            r = Request::None;
        }
    }
    switch (r) {
        case Request::Check:
        case Request::BackgroundCheck: {
            if (!gitea_.fetchLatest()) break;
            time_t now = time(nullptr);
            if (now >= kClockSetAfter) store_.putInt("rel_day", static_cast<int32_t>(now / 86400));
            release::Release latest;
            // What it found, kept for after a restart: the notice or the offer below is said again then
            // (release::dailyCheckDue). Nothing newer: nothing kept.
            if (r == Request::BackgroundCheck) {
                checkedThisBoot_ = true;
                bool newer = gitea_.latest(latest) && release::isNewer(latest, runningVersion());
                store_.putString("rel_found", newer ? latest.tag : "");
            }
            // Installing by itself (issue #52): offered at each daily check while it is the newest,
            // so a "not now" lasts a day. The main loop asks on the screen when the moment is quiet.
            if (r == Request::BackgroundCheck && gitea_.latest(latest) && settings_.getBool(Setting::InstallUpdates) &&
                release::shouldInstall(latest, runningVersion(), failedVersion())) {
                announced_ = latest.tag;
                offered_ = latest.tag;
                offer_ = true;
            } else if (r == Request::BackgroundCheck && gitea_.latest(latest) &&
                release::shouldAnnounce(latest, runningVersion(), failedVersion(), announced_)) {
                announced_ = latest.tag;
                notify(latest.tag + " is out: Settings > System > Firmware", NotificationLevel::Info);  // 48 bytes at most
            }
            break;
        }
        case Request::List: gitea_.fetchList(); break;
        case Request::Install: {
            release::Release release;
            if (gitea_.find(installTag_, release)) installFromGitea(release);
            break;
        }
        case Request::Probe: {
            HttpsGet get(net::User::Updates);
            std::string why = get.open(probeHost_, probePath_, "*/*", HttpsGet::kNeedFreeForAnswer);
            probeResult_ = why.empty() ? "accepted, the server answered 200" : why;
            break;
        }
        case Request::None: break;
    }
    // A check or a list someone asked for that failed says so; the daily one stays quiet.
    if ((r == Request::Check || r == Request::List) && gitea_.status() == GiteaReleases::Status::Failed)
        notify(gitea_.error(), NotificationLevel::Warning);
    // IRC comes back, unless the device is about to restart into an update.
    if (held_ && phase_ != Phase::Installed && holdMemory) holdMemory(false);
    held_ = false;
    serving_ = false;
}

void UpdateService::installFromGitea(const release::Release& r) {
    release::Url url = release::parseUrl(r.otaUrl);
    incoming_ = r.tag;
    percent_ = 0;
    phase_ = Phase::Receiving;
    HttpsGet get(net::User::Updates);
    std::string why = get.open(url.host, url.path, "application/octet-stream");
    if (why.empty() && r.otaSize && get.contentLength() >= 0 && static_cast<uint32_t>(get.contentLength()) != r.otaSize)
        why = "The file isn't the size the server listed";
    if (!why.empty()) {
        phase_ = Phase::Idle;
        notify("Update refused: " + why, NotificationLevel::Warning);
        return;
    }
    GiteaSource source(get, url, wifi_, damageCut_, damageFlip_);
    damageCut_ = damageFlip_ = -1;
    install(source, "Gitea");
    resumes_ = source.resumes();
    // What the parser says after a break is only that the file was short: say why it broke.
    if (phase_ != Phase::Installed && !source.why().empty()) notify("Download gave up: " + source.why(), NotificationLevel::Warning);
}

void UpdateService::taskEntry(void* self) { static_cast<UpdateService*>(self)->work(); }

void UpdateService::listen() {
    if (!server_) return;
    bool connected = wifi_.state() == WifiController::State::Connected;
    if (connected && !listening_) {
        server_->begin();
        listening_ = true;
    } else if (!connected && listening_) {
        server_->end();
        listening_ = false;
    }
    if (!listening_ || working_ || phase_ != Phase::Idle) return;  // one at a time: the next waits in the backlog
    net::TcpClient client = server_->accept();
    if (!client) return;
    pushed_.reset(new Counted<net::TcpClient>(std::move(client), net::User::Updates));
    if (!spawn()) {
        pushed_->stop();
        pushed_.reset();
        notify("Update refused: not enough memory", NotificationLevel::Warning);
    }
}

void UpdateService::work() {
    uint32_t installedAt = 0;
    for (;;) {
        // The main loop restarts into an installed update when it's safe. If it never does (stuck,
        // or waiting on someone typing for too long), restart from here: the update must not wait.
        if (phase_ == Phase::Installed) {
            if (!installedAt) installedAt = nowMs();
            if (nowMs() - installedAt > kForceRestartMs) {
                ESP_LOGW("update", "the main loop never restarted into the update: restarting");
                esp_restart();
            }
            vTaskDelay(pdMS_TO_TICKS(200));
            continue;
        }
        if (phase_ == Phase::Idle && request_ != Request::None) {
            serve();
            continue;
        }
        if (pushed_ && phase_ == Phase::Idle) {
            std::unique_ptr<net::TcpClient> client(std::move(pushed_));
            client->setNoDelay(true);
            NetSource src(*client);
            install(src, "Wi-Fi");
            delayMs(50);
            client->stop();
            continue;
        }
        break;  // nothing left: the stack goes back to the heap
    }
    working_ = false;
    vTaskDelete(nullptr);
}

}  // namespace roro
