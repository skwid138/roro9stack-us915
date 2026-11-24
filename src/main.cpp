// roro9stack firmware entry point: wires Services, Apps and the UI loop together.
#include "platform/cardputer.h"
#include "volume.h"


#include <algorithm>
#include <deque>
#include <atomic>
#include <memory>
#include <esp_system.h>

#include "app_manager.h"
#include "png_rgb332.h"
#include "apps/demo_app.h"
#include "apps/note_editor.h"
#include "apps/shell_app.h"
#include "apps/ssh_app.h"
#include "services/net_tools.h"
#include "services/scp_service.h"
#include "services/ssh_service.h"
#include "services/vpn_service.h"
#include "services/web_share.h"
#include "apps/games_app.h"
#include "apps/led_app.h"
#include "apps/gemini_app.h"
#include "apps/gnss_app.h"
#include "auto_update.h"
#include "apps/irc_app.h"
#include "apps/launcher_app.h"
#include "apps/lora_scanner_app.h"
#include "apps/notes_app.h"
#include "apps/settings_app.h"
#include "apps/notifications_app.h"
#include "apps/todo_app.h"
#include "apps/reminders_app.h"
#include "services/reminder_service.h"
#include "apps/player_app.h"
#include "apps/storage_app.h"
#include "apps/system_app.h"
#include "apps/wifi_tools_app.h"
#include "apps/setup_app.h"
#include "command_table.h"
#include "in_use.h"
#include "part_file.h"
#include "console_lines.h"
#include "event_bus.h"
#include "file_receiver.h"
#include "ipv4.h"
#include "wg_config.h"
#include "traffic.h"
#include "key_mapper.h"
#include "platform/audio.h"
#include "platform/console.h"
#include "platform/text.h"
#include "platform/startup.h"
#include "platform/usb_serial.h"
#include "platform/crash_report.h"
#include "platform/nvs_store.h"
#include "platform/system_info.h"
#include "sd_card_id.h"
#include "service_manager.h"
#include "platform/identity.h"
#include "file_names.h"
#include "services/battery_service.h"
#include "services/irc_service.h"
#include "services/clock_service.h"
#include "services/debug_console.h"
#include "services/file_ops.h"
#include "update_check.h"
#include "services/gemini_service.h"
#include "services/gnss_service.h"
#include "services/power_service.h"
#include "services/lora_capture_service.h"
#include "services/noise_test.h"
#include "platform/memory_holders.h"
#include "services/radio_service.h"
#include "services/mesh_service.h"
#include "services/companion_service.h"
#include "apps/mesh_app.h"
#include "platform/sodium_random.h"
#include "services/player_service.h"
#include "services/storage_service.h"
#include "services/update_service.h"
#include "services/wifi_service.h"
#include "safe_mode.h"
#include "settings.h"
#include "storage_paths.h"
#include "ui/icons.h"
#include "ui/notifier.h"
#include "question.h"
#include "ui/screen.h"
#include "scp_args.h"
#include "version.h"
#include "platform/clock.h"
#include "platform/sys.h"
#include "platform/card.h"
#include "platform/sd_card_port.h"

using namespace roro;

static EventBus bus;
static NvsStore nvs;
static Settings settings(nvs, bus);
static ServiceManager services;
static KeyMapper keyMapper;
static Screen screen;

// Constructed in setup(), after the hardware and Settings are ready.
static BatteryService* battery;
static StorageService* storageService;
static FileOps* fileOps;
static WebShare* webShare;
// Installing a release by itself (issue #52): see autoUpdateStep().
static release::AutoUpdate autoUpdate;
static Question<> autoQuestion;  // install the release offered?
static uint32_t lastKeyMs = 0;
static bool autoRedraw = false;
static uint32_t volumeShownUntil = 0;  // the Volume bar is over the screen until then; 0: it isn't
constexpr uint32_t kVolumeShownMs = 1500;
static std::vector<std::string> filesInUse(const std::string& path, bool folder);
static std::vector<std::string> ircLogsInUse(const std::string& path, bool folder);
static PowerService* power;
static ClockService* clockService;
static GnssService* gnssService;
static RadioService* radioService;
static LoraCaptureService* loraCapture;
static MeshService* meshService;
static CompanionService* companionService;  // the MeshCore app over Bluetooth (M6)
static Question<> pinQuestion;  // the PIN, while a phone pairs (Q322)
static uint32_t pinHidden = 0;  // the PIN whose dialog was put away
static uint32_t pinShown = 0;   // the one the dialog shows
static NoiseTest* noiseTest;
static PlayerService* player;  // not in Safe Mode
static GeminiService* geminiService;
static GeminiApp* geminiApp;
static SavedNetworks* savedNetworks;
static WifiService* wifi;
static IrcService* irc;
static UpdateService* update;
static DebugConsole* debugConsole;
static VpnService* vpnService;  // not in Safe Mode
static NetTools netTools;       // ping, nslookup and the rest (issue #90)
static SshService* sshService;  // not in Safe Mode (issue #2)
static SshApp* sshApp;
static ShellApp* shellApp;
static ScpService* scpService;  // not in Safe Mode
static Notifier* notifier;
static ReminderService* reminderService;
static NotificationLog notificationLog;  // this session's Notifications, for the Notifications App
static StatusLed* statusLed;
static LauncherApp launcher;
static AppManager* apps;
static bool safeMode = false;  // see SafeMode: only what it takes to be fixed over the air

static RawKeys readKeys() {
    auto state = cardputer::keyboard().keysState();
    RawKeys raw;
    raw.chars.assign(state.word.begin(), state.word.end());
    raw.fn = state.fn;
    raw.opt = state.opt;
    raw.ctrl = state.ctrl;
    raw.alt = state.alt;
    raw.shift = state.shift;
    raw.enter = state.enter;
    raw.del = state.del;
    raw.tab = state.tab;
    return raw;
}

static StatusInfo currentStatus() {
    StatusInfo s;
    s.title = kProductName;
    if (apps->foregroundTitle()) s.title = apps->foregroundTitle();
    if (battery->estimator().hasReading()) s.batteryPercent = battery->estimator().percent();
    s.clock = clockService->displayTime();
    auto storageState = storageService->state();
    s.sdPresent = storageState.present;
    s.sdLevel = storageState.level;
    s.compose = keyMapper.pendingCompose();
    s.unread = irc->totalUnread();
    if (gnssService && gnssService->on()) {
        const auto& g = gnssService->state();
        bool fresh = gnssService->receiving(nowMs());
        s.gnss = !fresh || g.fix == gnss::FixType::None ? StatusInfo::Gnss::Searching
                 : g.fix == gnss::FixType::TwoD        ? StatusInfo::Gnss::TwoD
                                                       : StatusInfo::Gnss::ThreeD;
        s.gnssSatellites = g.satellitesUsed;
        s.tracking = gnssService->tracking();
    }
    if (radioService && radioService->sweeping()) s.radio = StatusInfo::Radio::Sweep;
    else if (radioService && radioService->listening()) {
        uint32_t last = radioService->lastPacketMs();
        s.radio = status::packetFlash(last, nowMs()) ? StatusInfo::Radio::Packet : StatusInfo::Radio::Listening;
    }
    s.capturing = loraCapture && loraCapture->capturing();
    s.meshUnread = meshService && meshService->totalUnread() > 0;
    s.muted = settings.getInt(Setting::Volume) == 0;
    if (player && player->active()) s.player = player->playing() ? StatusInfo::Player::Playing : StatusInfo::Player::Paused;
    s.notifications = notificationLog.unseen();
    if (vpnService && vpnService->wanted())
        s.vpn = vpnService->state() == VpnService::State::Up ? StatusInfo::Vpn::Up : StatusInfo::Vpn::Trying;
    s.ssh = sshService && sshService->active();
    if (companionService && companionService->on()) s.ble = companionService->connected() ? StatusInfo::Ble::Connected : StatusInfo::Ble::On;
    s.debug = !debugConsole->on() ? StatusInfo::Debug::Off : debugConsole->clientConnected() ? StatusInfo::Debug::Client : StatusInfo::Debug::On;
    using WifiState = WifiController::State;
    switch (wifi->state()) {
        case WifiState::Connected: {
            s.wifi = StatusInfo::Wifi::Connected;
            int rssi = wifi->rssi();
            s.wifiBars = status::wifiBars(rssi);
            break;
        }
        case WifiState::Monitoring: s.wifi = StatusInfo::Wifi::Monitoring; break;
        case WifiState::Off: s.wifi = StatusInfo::Wifi::None; break;
        default: s.wifi = StatusInfo::Wifi::Searching; break;
    }
    return s;
}

static void setupSafeMode(int crashes);

// IRC holds a TLS connection, or is getting one: what else wants much memory leaves its next record room.
static bool ircConnected() {
    if (!irc) return false;
    auto s = irc->status();
    return s == IrcService::Status::Connecting || s == IrcService::Status::Registering || s == IrcService::Status::Online;
}
// What holds much memory now (memory::Holder), for what a refusal advises (memory::advice).
static uint16_t memoryHolders() {
    uint16_t h = 0;
    if (companionService && companionService->on()) h |= memory::Bluetooth;
    if (sshService && sshService->state() != SshService::State::Idle && sshService->state() != SshService::State::Ended)
        h |= memory::Ssh;
    if (scpService && scpService->busy()) h |= memory::Scp;
    if (ircConnected()) h |= memory::Irc;
    if ((geminiService && geminiService->busy()) || (geminiApp && geminiApp->pageBytes() >= 4096)) h |= memory::Gemini;
    if (radioService && radioService->listening() && radioService->ringSize() == lora::kScannerRing) h |= memory::Scanner;
    if (meshService && meshService->running()) h |= memory::Mesh;
    if (player && player->active()) h |= memory::Player;
    return h;
}
static void shellRun(const std::string& line);
static ShellApp::Target shellProbe(const std::string& path);
static std::vector<std::string> shellList(const std::string& folder, const std::string& prefix, bool& more);
static int shellCount(const std::string& pattern, bool& more);

void setup() {
    nvs.begin();
    UpdateService::bootGuard(nvs);  // first: before anything that could crash on new firmware
    int crashes = crash_report::noteBoot(nvs);
    safeMode = SafeMode::active(crashes);

    auto cfg = M5.config();
    cardputer::begin(cfg);
    M5.Display.setRotation(0);  // landscape, keyboard below: 0 since M5GFX 0.3.0 (it was 1)
    // Receive: sd put sends 1 chunk at a time. Send: the console skips the port when it's full, room for a
    // burst like `tasks`.
    usb::begin(2 * FileReceiver::kChunk, 1024);

    settings.load();
    audio::begin(settings.getInt(Setting::Volume));  // before any sound
    // Before anything uses libsodium: it has no random source of its own here. One that failed to start
    // would sign all the same, so it is a crash: the crash report says why, and three in a row bring
    // Safe Mode, which doesn't use it.
    if (!initSodium() && !safeMode) esp_system_abort("libsodium failed to start");
    theme::apply(ui::palette(settings.getInt(Setting::Theme), settings.getBool(Setting::ThemeLight)));
    if (safeMode) return setupSafeMode(crashes);

    battery = new BatteryService(bus);
    storageService = new StorageService(bus);
    power = new PowerService(settings);
    clockService = new ClockService(settings, bus);
    geminiService = new GeminiService(nvs, *storageService, *clockService, bus);
    gnssService = new GnssService(settings, *clockService, *storageService, bus);
    radioService = new RadioService();
    radioService->clockKnown = []() { return clockService->model().isSet(); };  // Q308: nothing transmits without the time
    savedNetworks = new SavedNetworks(nvs);
    savedNetworks->load();
    wifi = new WifiService(settings, *savedNetworks, *clockService);
    update = new UpdateService(nvs, *wifi, *savedNetworks, *storageService, bus, settings);
    fileOps = new FileOps(*storageService, filesInUse);
    update->enableDailyCheck();
    update->holdMemory = [](bool hold) { irc->holdForUpdate(hold); };  // see UpdateService::holdMemory
    update->ircConnected = ircConnected;  // see UpdateService::ircConnected
    memory::holdersNow = memoryHolders;  // what refusals name (memory_room.h)
    irc = new IrcService(nvs, "roro_" + identity::defaultShortName(), *wifi, *storageService, *clockService, bus);
    files::inUse().addRule(ircLogsInUse);
    statusLed = new StatusLed(*power);
    notifier = new Notifier(bus, settings, *statusLed);
    bus.subscribe(EventType::Notification, [](const Event& e) {
        notificationLog.add(e.text, static_cast<NotificationLevel>(e.a), static_cast<NotificationSource>(e.b), nowMs());
    });
    bus.subscribe(EventType::SettingChanged, [](const Event& e) {
        if (e.a == static_cast<int32_t>(Setting::Volume)) audio::setVolume(settings.getInt(Setting::Volume));
    });
    notifier->onShow = [](uint32_t now, uint32_t until) { power->onNotification(now, until); };
    services.add(*power);
    services.add(*clockService);
    services.add(*battery);
    services.add(*gnssService);
    services.add(*radioService);
    loraCapture = new LoraCaptureService(*radioService, *storageService, *clockService, bus);
    noiseTest = new NoiseTest(*radioService);
    services.add(*loraCapture);
    meshService = new MeshService(*radioService, *storageService, *clockService, settings, bus, *gnssService);
    services.add(*meshService);
    // Before Wi-Fi and the rest take memory: Bluetooth asks for one 30 KB block when it starts (ADR 0012).
    companionService = new CompanionService(*meshService, *clockService, *battery, *storageService, *gnssService, settings);
    services.add(*companionService);
    services.add(*storageService);
    player = new PlayerService(*storageService, nvs, bus);
    services.add(*player);
    services.add(*wifi);
    services.add(*irc);
    services.add(*update);
    debugConsole = new DebugConsole(*wifi, *storageService, settings);
    services.add(*debugConsole);
    vpnService = new VpnService(settings, *wifi, *clockService, bus);
    services.add(*vpnService);

    apps = new AppManager(launcher);
    launcher.setManager(*apps);
    launcher.setSettings(settings);
    sshService = new SshService(settings);
    sshService->ircConnected = ircConnected;  // SSH and SCP leave IRC's next record room (tls_room.h)
    sshApp = new SshApp(*sshService, settings, *storageService);
    scpService = new ScpService(settings, *storageService, *fileOps);
    scpService->ircConnected = ircConnected;
    shellApp = new ShellApp(shellRun, shellProbe, shellList, shellCount, debug::kCommandHelp, *apps);
    shellApp->asking = [] { return scpService->asking(); };
    shellApp->answer = [](const std::string& password) { scpService->answer(password); };
    shellApp->abort = [] { scpService->cancel(); };
    // Leaving the foreground App makes it save: a note being typed, when the device is powered off.
    power->beforePowerOff = []() { apps->home(); };
    netTools.ntpServer = []() { return settings.getString(Setting::Ntp1); };
    // A long note being rewritten (issue #47): the editor waits for the card, so it draws from there.
    NoteEditor::onProgress = [](const std::string& name, int percent) { screen.renderUpdate("Saving", name, percent); };
    // The Launcher's folders, and in each the App used most first (docs/milestones/U2.md, Q345, Q355, Q362, Q363).
    apps->registerFolder({"radio", "Radio", icons::folder_radio});
    apps->registerFolder({"network", "Network", icons::folder_network});
    apps->registerFolder({"local", "Local", icons::folder_local});
    apps->registerFolder({"system", "System", icons::folder_system});
    apps->registerApp({"mesh", "Mesh", false, new MeshApp(*meshService, settings, *clockService, *gnssService), icons::mesh, "radio"});
    apps->registerApp({"lora", "LoRa Scanner", false, new LoraScannerApp(*radioService, *loraCapture, settings, *clockService), icons::lora, "radio"});
    apps->registerApp({"gnss", "GNSS", false, new GnssApp(*gnssService, settings, *storageService), icons::gnss, "radio"});
    apps->registerApp({"irc", "IRC", false, new IrcApp(*irc, *clockService, bus), icons::irc, "network"});
    apps->registerApp({"ssh", "SSH", false, sshApp, icons::ssh, "network"});
    geminiApp = new GeminiApp(*geminiService);
    apps->registerApp({"gemini", "Gemini", false, geminiApp, icons::gemini, "network"});
    apps->registerApp({"wifi-tools", "Wi-Fi Tools", false, new WifiToolsApp(*wifi, *storageService, *clockService), icons::wifi_tools, "network"});
    auto* notesApp = new NotesApp(*fileOps, *storageService, *clockService, *power);
    notesApp->openGemini = [](const std::string& url) {
        geminiApp->openUrl(url);
        apps->open("gemini");
    };
    apps->registerApp({"notes", "Notes", false, notesApp, icons::notes, "local"});
    apps->registerApp({"todo", "ToDo", false, new TodoApp(*storageService, *clockService, *power), icons::todo, "local"});
    reminderService = new ReminderService(*storageService, *clockService, bus);
    services.add(*reminderService);
    apps->registerApp({"reminders", "Reminders", false, new RemindersApp(*reminderService, *storageService), icons::reminders, "local"});
    auto* storageApp = new StorageApp(*fileOps, *storageService, *clockService, *update, *power, bus, *(webShare = new WebShare(*storageService, *fileOps, *wifi)));
    apps->registerApp({"storage", "Storage", false, storageApp, icons::storage, "local"});
    auto* playerApp = new PlayerApp(*player, *storageService);
    apps->registerApp({"player", "Player", false, playerApp, icons::player, "local"});
    storageApp->setOpenGemini(notesApp->openGemini);
    storageApp->openSound = [playerApp](const std::string& path) {
        std::string why = playerApp->openFile(path);
        if (why.empty()) apps->open("player");
        return why;
    };
    apps->registerApp({"games", "Games", false, new GamesApp(keyMapper, settings, nvs), icons::games, "local"});
    apps->registerApp({"led", "LED", false, new LedApp(*statusLed, nvs, bus), icons::led, "local"});
    apps->registerApp({"settings", "Settings", false,
                       new SettingsApp({settings, bus, *apps, *battery, *storageService, *clockService, *wifi, *savedNetworks, *update, *vpnService, *companionService}), icons::settings, "system"});
    apps->registerApp({"system", "System", false,
                       new SystemApp(*wifi, *battery, *storageService, *radioService, *gnssService, nvs), icons::system, "system"});
    apps->registerApp({"shell", "Shell", false, shellApp, icons::shell, "system"});
    auto* notificationsApp = new NotificationsApp(notificationLog, *clockService);
    notificationsApp->openApp = [](const char* id) { apps->open(id); };
    apps->registerApp({"notifications", "Notifications", false, notificationsApp, icons::notifications, "system"});
    apps->registerApp({"demo", "Widget demo", true, new DemoApp(bus)});
    apps->registerApp({"setup", "Setup", true, new SetupApp(settings, *apps)});

    bus.subscribe(EventType::Notification, [](const Event& e) { console.printf("notification: %s\n", e.text); });

    if (!screen.begin()) console.println("frame buffer allocation failed");
    debugConsole->setFrame(screen.canvas());  // for `screenshot`
    services.startAll(nowMs());
    apps->begin();
    if (!settings.getBool(Setting::SetupDone)) apps->openModal("setup");
    // No screen names its keys any more (issue #69): Setup teaches the help key to a new device, and
    // one that was set up before this firmware is told once, here.
    if (!settings.getBool(Setting::HelpTold)) {
        if (settings.getBool(Setting::SetupDone))
            bus.publish(Event::notification("Fn+h: the keys of any screen", NotificationLevel::Info, NotificationSource::None));
        settings.setBool(Setting::HelpTold, true);
    }
    console.printf("%s %s ready, free heap %u, last start: %s\n", kProductName, versionString(), (unsigned)sys::freeHeap(),
                   system_info::resetReason());
    if (system_info::resetWasCrash()) {
        crash_report::print(console, nvs);
        bus.publish(Event::notification(crash_report::headline().c_str(), NotificationLevel::Warning, NotificationSource::None));
    }
    // A main loop stuck for 5 s panics (and leaves a core dump) instead of hanging forever: the task
    // watchdog only watches the idle task on core 0 by itself, and the loop runs on core 1.
    enableLoopWatchdog();
}

// Safe Mode: Wi-Fi, the clock, Firmware Updates and (if it's switched on) the Debug Console. No Apps,
// no IRC, no SD card: whatever crashed three times in a row is most likely among them.
static void setupSafeMode(int crashes) {
    clockService = new ClockService(settings, bus);
    savedNetworks = new SavedNetworks(nvs);
    savedNetworks->load();
    wifi = new WifiService(settings, *savedNetworks, *clockService);
    storageService = new StorageService(bus);  // never started: no card access
    update = new UpdateService(nvs, *wifi, *savedNetworks, *storageService, bus, settings);
    services.add(*clockService);
    services.add(*wifi);
    services.add(*update);
    debugConsole = new DebugConsole(*wifi, *storageService, settings);
    services.add(*debugConsole);
    bus.subscribe(EventType::Notification, [](const Event& e) { console.printf("notification: %s\n", e.text); });
    screen.begin();
    debugConsole->setFrame(screen.canvas());
    services.startAll(nowMs());
    console.printf("%s %s in SAFE MODE: %d crash restarts in a row. Only Wi-Fi and Firmware Updates run.\n",
                   kProductName, versionString(), crashes);
    crash_report::print(console, nvs);
    enableLoopWatchdog();
}

// Dev aid: commands to drive the UI without the keyboard, from the serial port or the Debug Console.
static bool listingWanted = false;
// Who asked for each reply that is printed later (Console::Origin): the Shell sees its own, only.
static Console::Origin listingFrom, fileOpFrom, updateFrom, tasksFrom, helpFrom;

static void printListingWhenReady() {
    if (!listingWanted || !storageService->listingReady()) return;
    listingWanted = false;
    Console::As as(listingFrom);
    auto listing = storageService->listing();
    for (size_t i = 0; i < listing.size(); i++) {
        uint64_t bytes = 0;
        for (auto& f : listing[i]) bytes += f.bytes;
        console.printf("sd list: %-20s %u files, %s\n", kCleanupCategories[i].label, (unsigned)listing[i].size(),
                       formatBytes(bytes).c_str());
        for (auto& f : listing[i]) console.printf("  %s (%u B)\n", f.path.c_str(), (unsigned)f.bytes);
    }
}

// sd put: a file sent over serial by scripts/sd_put.py. The main loop reads the bytes; every card
// access runs as a Storage Service job, which reports back through uploadResult. The card's side is
// lib/files' PartFile, as for every file put on the card; it lives on the storage task, from the first
// job to the last.
static FileReceiver upload;
enum UploadResult { kUploadFailed = 0, kUploadOk = 1, kUploadLost = 2 };
static std::atomic<int> uploadResult{-1};  // set by a job: an UploadResult; -1 nothing new
static bool uploadJobRunning = false;
struct UploadCard {  // only touched in storage jobs
    SdCardPort port;
    files::PartFile part;
    std::string why;        // begin()'s refusal
    bool readBackDone = false;
    UploadCard(const std::string& path, uint32_t size) : part(port, path, size) {}
};
static std::shared_ptr<UploadCard> uploadCard;
// Read back a slice per job, so that a large file neither holds the other card jobs (Logs, Tracks) back
// nor looks stalled to FileReceiver.
static constexpr uint32_t kReadBackSlice = 32 * 1024;

static void uploadJob(std::function<int()> job) {
    uploadJobRunning = true;
    storageService->runJob([job]() { uploadResult = job(); });
}

// Its file is closed on the storage task, where it was opened; a .part not checked whole goes.
static void endUploadCard() {
    if (!uploadCard) return;
    storageService->runJob([card = std::move(uploadCard)]() mutable {
        card->part.abandon();
        card.reset();
    });
    uploadCard.reset();
}

static void startUpload(const std::string& args) {
    if (upload.active() || uploadJobRunning) return (void)usb::out().println("sd put: error busy");
    std::string error = upload.begin(args.c_str(), nowMs());
    if (error.empty() && !storageService->state().present) error = "no SD card";
    if (!error.empty()) {
        upload.reset();
        return (void)usb::out().printf("sd put: error %s\n", error.c_str());
    }
    uploadCard = std::make_shared<UploadCard>(upload.path(), upload.size());
    auto card = uploadCard;
    uploadJob([card]() {
        card->why = card->part.begin();
        return card->why.empty() ? kUploadOk : kUploadFailed;
    });
}

static void readUploadBytes() {
    uint8_t buf[256];
    size_t want;
    while (!uploadJobRunning && (want = std::min(upload.wanted(), sizeof buf)) > 0 && usb::available() > 0) {
        size_t n = usb::read(buf, std::min<size_t>(want, usb::available()));
        upload.feed(buf, n, nowMs());
    }
}

static void uploadStep() {
    using S = FileReceiver::State;
    uint32_t now = nowMs();
    int result = uploadResult.exchange(-1);
    if (result >= 0) {
        uploadJobRunning = false;
        bool ok = result == kUploadOk;
        switch (upload.state()) {
            case S::Receiving:  // the job from startUpload: the sender may start
                if (ok) usb::out().printf("sd put: ready %u\n", (unsigned)FileReceiver::kChunk);
                else {
                    std::string why = uploadCard ? uploadCard->why : "";
                    upload.reset();
                    endUploadCard();
                    return (void)usb::out().printf("sd put: error %s\n", why.empty() ? "card not writable" : why.c_str());
                }
                break;
            case S::Writing:
                if (result == kUploadLost) upload.cardLost();
                else upload.chunkWritten(ok, now);
                if (upload.state() == S::Receiving) usb::out().printf("sd put: ok %u\n", (unsigned)upload.received());
                break;
            case S::Verifying:
                if (!ok || !uploadCard) upload.cardChecked(0, nullptr, now);
                else if (!uploadCard->readBackDone) upload.readingBack(now);
                else upload.cardChecked(uploadCard->part.readBack(), uploadCard->part.digest(), now);
                break;
            case S::Finishing: upload.finished(ok); break;
            default: break;  // a job that finished after the transfer failed
        }
    }
    if (!upload.active()) return;
    upload.tick(now);
    if (upload.state() == S::Failed) {
        // Reported even if a job never came back (no card: the storage task drops it).
        usb::out().printf("sd put: error %s\n", upload.error().c_str());
        endUploadCard();  // a checked copy whose rename failed is kept: the file it replaces may be gone already
        upload.reset();
        uploadJobRunning = false;
        return;
    }
    if (uploadJobRunning || !uploadCard) return;
    auto card = uploadCard;
    if (upload.state() == S::Writing) {
        auto chunk = std::make_shared<std::vector<uint8_t>>(upload.chunk());
        uploadJob([card, chunk]() {
            if (card->part.append(chunk->data(), chunk->size())) return kUploadOk;
            return card->part.lost() ? kUploadLost : kUploadFailed;
        });
    } else if (upload.state() == S::Verifying) {
        auto sha = std::make_shared<std::array<uint8_t, 32>>();
        std::copy(upload.expectedSha(), upload.expectedSha() + 32, sha->begin());
        uploadJob([card, sha]() {
            if (card->part.checkSome(kReadBackSlice)) {
                card->part.checkResult(sha->data());
                card->readBackDone = true;
            }
            return kUploadOk;
        });
    } else if (upload.state() == S::Finishing) {
        uploadJob([card]() {
            std::string why = card->part.place();
            if (!why.empty()) card->why = why;
            return why.empty() ? kUploadOk : kUploadFailed;
        });
    } else if (upload.state() == S::Done) {
        usb::out().printf("sd put: done %s %u B\n", upload.path().c_str(), (unsigned)upload.size());
        upload.reset();
        endUploadCard();
    }
}

// `wifi ip ... try <seconds>`: a trial IP setting that reverts unless `wifi ip keep` arrives, so a
// wrong address tried over Wi-Fi doesn't cut the device off for good.
static struct {
    bool active = false;
    uint32_t untilMs = 0;
    std::string ssid;
    bool wasFixed = false;
    net::FixedIp was;
} ipTrial;

static void ipTrialStep() {
    if (!ipTrial.active || static_cast<int32_t>(nowMs() - ipTrial.untilMs) < 0) return;
    ipTrial.active = false;
    savedNetworks->setIp(ipTrial.ssid, ipTrial.wasFixed ? &ipTrial.was : nullptr);
    console.printf("wifi ip: trial over, %s is back to %s\n", ipTrial.ssid.c_str(),
                   ipTrial.wasFixed ? net::formatFixed(ipTrial.was).c_str() : "Automatic (DHCP)");
    wifi->ipSettingChanged(ipTrial.ssid);
}

// `tasks`: the first sample, and when to take the second and print.
static std::vector<TaskSample> tasksBefore;
static uint32_t tasksTotal = 0, tasksDueMs = 0;
static bool tasksPending = false;
// `mem mark`: free memory and the largest block then, and the smallest largest block since, sampled each pass of
// the loop (TLS needs a 17 KB block, tls_room.h); the lowest free memory is the heap's own (local minimum).
static struct {
    bool on;
    uint32_t free, largest, smallestLargest;
} memMark;

// What the firmware is writing right now: the Storage App and the console leave those alone (Q130).
// The files being written (lib/files/src/in_use.h): each writer holds its own (a Track, a Capture, a file
// arriving, a note open in the editor); IRC's Logs of the day come and go, so they're a rule, given at start.
static std::vector<std::string> filesInUse(const std::string& path, bool folder) { return files::inUse().under(path, folder); }

static std::vector<std::string> ircLogsInUse(const std::string& path, bool folder) {
    std::vector<std::string> open;
    if (irc->running() && path != "/irc" && files::isInside(path, "/irc")) {
        // Today's Logs, and any folder that may hold one: the IRC Service appends whenever a line comes.
        std::string date = clockService->localDate();
        std::string today = (date.empty() ? "undated" : date) + ".log";
        if (folder) open.push_back(files::joinPath(path, today));
        else if (files::baseName(path) == today) open.push_back(path);
    }
    return open;
}

// `cp`, `mv`, `rm`, `mkdir`, `du` run as the Storage App's operations do; the result prints here.
static bool consoleFileOp = false;
static uint32_t consoleFileTicket = 0;  // its FileOps operation

// A pattern in a path (issue #67): `rm /notes/*.txt` is one `rm` for each name it matches, run one
// after the other, each when the one before is done. 64 at most: more is refused, not started.
constexpr size_t kMaxGlob = 64;
struct QueuedFileCommand {
    std::string line;
    Console::Origin from;
};
static std::deque<QueuedFileCommand> fileQueue;
static void fileCommand(const std::string& line);

// The paths a pattern matches, sorted. `more` when there were over kMaxGlob (or over 2000 entries to
// look through); empty when the pattern isn't in the last part of the path alone.
static std::vector<std::string> expandGlob(const std::string& path, bool& more) {
    std::vector<std::string> out;
    std::string folder, pattern;
    more = false;
    if (!files::splitGlob(path, folder, pattern) || !storageService->state().present) return out;
    storageService->runAndWait([&]() {
        card::Walk w = card::forEachEntry(folder, 2000, [&](card::File& f) {
            if (files::globMatch(pattern, f.name())) out.push_back(files::joinPath(folder, f.name()));
            return out.size() <= kMaxGlob;
        });
        if (w.cut) more = true;
    });
    if (out.size() > kMaxGlob) more = true;
    std::sort(out.begin(), out.end());
    return out;
}

static void fileQueueStep() {
    if (fileQueue.empty() || consoleFileOp) return;  // the one before is still running
    QueuedFileCommand next = std::move(fileQueue.front());
    fileQueue.pop_front();
    Console::As as(next.from);
    fileCommand(next.line.c_str());
}

static void fileOpsStep() {
    FileOps::Status s;
    if (!consoleFileOp || !fileOps->finished(consoleFileTicket, s)) return;
    consoleFileOp = false;
    Console::As as(fileOpFrom);
    static const char* const kNames[] = {"", "ls", "du", "cp", "mv", "rm", "mkdir"};
    const char* name = kNames[static_cast<int>(s.op)];
    if (!s.error.empty()) console.printf("%s: error %s\n", name, s.error.c_str());
    else if (s.cancelled) console.printf("%s: cancelled\n", name);
    else if (s.op == FileOps::Op::Count) console.printf("du: %s, %u files, %u bytes\n", s.path.c_str(), (unsigned)s.files, (unsigned)s.bytes);
    else if (s.op == FileOps::Op::Copy) console.printf("cp: ok %u files, %u bytes in %.1f s\n", (unsigned)s.files, (unsigned)s.doneBytes, s.ms / 1000.0);
    else if (s.op == FileOps::Op::Delete) console.printf("rm: ok %u files in %.1f s\n", (unsigned)s.files, s.ms / 1000.0);
    else console.printf("%s: ok\n", name);
}

// `update ...`: the project's releases on Gitea (R1, #6). The answers come from the Update Service's
// task a moment later; updateStep() prints them.
static int updateWatch = 0;  // 1: a check, 2: a list

static void printReleases(bool list) {
    GiteaReleases& g = update->gitea();
    if (g.status() == GiteaReleases::Status::Failed) return (void)console.printf("update: %s\n", g.error().c_str());
    std::string running = update->runningVersion();
    if (!list) {
        release::Release r;
        if (!g.latest(r)) return (void)console.println("update: nothing known yet");
        console.printf("update: latest %s of %s, %u bytes: %s (running %s)\n", r.tag.c_str(), r.date().c_str(), (unsigned)r.otaSize,
                       release::isNewer(r, running) ? "newer" : "not newer", running.c_str());
        console.printf("update: %s\n", r.notes.c_str());
        return;
    }
    for (auto& r : g.list())
        console.printf("update: %-8s %s %8u B  %s\n", r.tag.c_str(), r.date().c_str(), (unsigned)r.otaSize, r.notes.substr(0, 60).c_str());
    console.println("update: end of list");
}

static void updateStep() {
    if (!updateWatch || update->giteaBusy()) return;
    Console::As as(updateFrom);
    if (updateWatch == 3) {
        console.printf("update: probe: %s\n", update->probeResult().c_str());
        updateWatch = 0;
        return;
    }
    printReleases(updateWatch == 2);
    updateWatch = 0;
}

static void updateCommand(const std::string& args) {
    if (args == "check" || args == "list") {
        if (update->giteaBusy()) return (void)console.println("update: busy");
        args == "check" ? update->requestCheck() : update->requestList();
        updateWatch = args == "check" ? 1 : 2;
        updateFrom = console.origin();
    } else if (args == "status") {
        GiteaReleases& g = update->gitea();
        console.printf("update: running %s, failed here before: %s, daily check %s, heap %u\n", update->runningVersion().c_str(),
                       update->failedVersion().empty() ? "none" : update->failedVersion().c_str(),
                       settings.getBool(Setting::CheckUpdates) ? "on" : "off", (unsigned)sys::freeHeap());
        console.printf("update: installing by itself %s%s%s\n", settings.getBool(Setting::InstallUpdates) ? "on" : "off",
                       autoUpdate.waiting() ? ", waiting for a quiet moment to offer " : autoUpdate.asking() ? ", asking about " : "",
                       autoUpdate.waiting() || autoUpdate.asking() ? autoUpdate.tag().c_str() : "");
        std::string found = update->foundByDailyCheck();
        console.printf("update: the daily check found %s\n", found.empty() ? "nothing newer" : (found + ", said again after a restart until installed").c_str());
        console.printf("update: the last download was carried on %d time(s) after a break\n", update->lastResumes());
        console.printf("update: gitea %s %s\n", g.status() == GiteaReleases::Status::Done ? "done" : g.status() == GiteaReleases::Status::Failed ? "failed" : g.status() == GiteaReleases::Status::Busy ? "busy" : "never asked", g.error().c_str());
        printReleases(false);
    } else if (args.starts_with("install ")) {
        std::string rest = text::sub(args, 8);
        std::string why = update->requestInstall(rest.c_str());
        console.printf("update: %s\n", why.empty() ? "installing" : why.c_str());
    } else if (args.starts_with("probe ")) {  // update probe <host> [path]: is that server's certificate accepted?
        std::string rest = text::sub(args, 6);
        int space = text::indexOf(rest, ' ');
        update->requestProbe((space < 0 ? rest : text::sub(rest, 0, space)).c_str(), space < 0 ? "/" : text::sub(rest, space + 1).c_str());
        updateWatch = 3;
        updateFrom = console.origin();
    } else if (args.starts_with("damage ")) {  // update damage cut <bytes> | flip <offset>: for the next download
        long n = text::toInt(text::sub(args, text::lastIndexOf(args, ' ') + 1));
        args.starts_with("damage cut") ? update->damageNextDownload(n, -1) : update->damageNextDownload(-1, n);
        if (args.starts_with("damage cut")) console.printf("update: each connection of the next download will break after %ld bytes\n", n);
        else console.printf("update: the next download will be damaged at byte %ld\n", n);

    } else if (args == "daily") {  // forget today's check: the daily one runs again at once, if it may
        update->forgetToday();
        console.println("update: the daily check will run at the next tick if Wi-Fi, the clock and memory allow");
    } else if (args.starts_with("pretend ")) {  // update pretend v0.9.0 | off: what the comparisons take as running
        update->pretendVersion(text::sub(args, 8) == "off" ? "" : text::sub(args, 8).c_str());
        console.printf("update: running %s\n", update->runningVersion().c_str());
    } else {
        console.println("update: check | list | status | install <tag>");
    }
}

static void fileCommand(const std::string& line) {
    int space = text::indexOf(line, ' ');
    std::string command = text::sub(line, 0, space).c_str(), rest = text::sub(line, space + 1).c_str();
    const std::string everything = rest;     // rm reads its own switches
    bool force = rest.rfind("-f ", 0) == 0;  // replace what's there
    if (force) rest = rest.substr(3);
    size_t split = rest.find('\t');  // two paths: a tab between them if either has a space
    if (split == std::string::npos) split = rest.find(' ');
    std::string a = rest.substr(0, split), b = split == std::string::npos ? "" : rest.substr(split + 1);
    std::string why;
    bool exists = false, folder = false;
    if (command == "cancel") {
        fileQueue.clear();  // and what a pattern had lined up
        return fileOps->cancel();
    }
    // A pattern: the same command for each name it matches.
    files::RmArgs rmArgs = command == "rm" ? files::parseRm(everything) : files::RmArgs();
    const std::string globbed = command == "rm" ? rmArgs.path : command == "du" ? rest : command == "cp" || command == "mv" ? a : "";
    if (files::hasGlob(globbed) && storageService->state().present) {
        bool more = false, intoExists = false;
        std::string folder, pattern;
        std::vector<std::string> paths = expandGlob(globbed, more);
        if (!files::splitGlob(globbed, folder, pattern)) why = "a pattern goes in the last part of a path: /notes/*.txt";
        else if (more) why = "more than 64 match: a narrower pattern, please";
        else if (paths.empty()) why = "nothing matches";
        else if ((command == "cp" || command == "mv") && (b.empty() || !fileOps->isFolder(b, intoExists) || !intoExists)) why = "several files go into a folder that exists";
        if (!why.empty()) return (void)console.printf("%s: error %s\n", command.c_str(), why.c_str());
        console.printf("%s: %u match %s\n", command.c_str(), (unsigned)paths.size(), globbed.c_str());
        Console::Origin from = console.origin();
        for (auto& p : paths) {
            std::string one = command == "rm" ? std::string("rm ") + (rmArgs.recursive ? "-r " : "") + p
                              : command == "du" ? "du " + p
                              : command + (force ? " -f " : " ") + p + "\t" + b;  // a tab between two paths: either may hold a space
            fileQueue.push_back({one, from});
        }
        return;
    }
    if (!storageService->state().present) why = "no SD card";
    else if (command == "du") why = fileOps->count(rest);
    else if (command == "mkdir") why = fileOps->makeFolder(rest);
    else if (command == "rm") {  // as Unix has it: a folder needs -r. The questions are the Shell's (-f is its)
        files::RmArgs args = files::parseRm(everything);
        folder = fileOps->isFolder(args.path, exists);
        if (args.path.empty()) why = "rm [-r] [-f] <path>";
        else if (!exists) why = "It isn't there";
        else if (folder && !args.recursive) why = "It's a folder: rm -r removes it and what's in it";
        else why = fileOps->remove(args.path, folder);
    } else if (b.empty()) why = "two paths, please";
    else {
        folder = fileOps->isFolder(a, exists);
        bool intoExists = false;
        bool into = fileOps->isFolder(b, intoExists);  // `cp a /folder` keeps the name
        if (!exists) why = "It isn't there";
        else if (command == "cp") why = into ? fileOps->copy(a, folder, b, files::baseName(a), force) : fileOps->copy(a, folder, files::parentOf(b), files::baseName(b), force);
        else why = fileOps->move(a, folder, into ? files::joinPath(b, files::baseName(a)) : b, force);
    }
    if (!why.empty()) return (void)console.printf("%s: error %s\n", command.c_str(), why.c_str());
    consoleFileOp = true;
    consoleFileTicket = fileOps->ticket();
    fileOpFrom = console.origin();
}

static uint32_t loopPasses = 0;  // counted in loop(), for `tasks` (issue #40)
static bool loopSpin = false;  // `loop spin on`: no rest between passes, to compare load and radio noise
static uint32_t tasksPasses = 0;

// `help` is about 6 KB, more than the console's ring (4 KB) the Debug Console reads from: printed at once,
// it overwrote its own command's echo before the console's task sent it, and rdbg.py never saw it run. So
// a whole line at a time, up to 1 KB, each main-loop pass.
static size_t helpAt = std::string::npos;
static void helpStep() {
    if (helpAt == std::string::npos) return;
    Console::As as(helpFrom);
    const std::string_view all(debug::kCommandHelp);
    size_t end = helpAt + 1024 >= all.size() ? all.size() : all.rfind('\n', helpAt + 1024) + 1;
    if (end <= helpAt) end = std::min(all.size(), helpAt + 1024);
    console.print(std::string(all.substr(helpAt, end - helpAt)).c_str());
    helpAt = end >= all.size() ? std::string::npos : end;
}

static void tasksStep() {
    if (memMark.on) memMark.smallestLargest = std::min(memMark.smallestLargest, sys::largestBlock());
    if (!tasksPending || static_cast<int32_t>(nowMs() - tasksDueMs) < 0) return;
    tasksPending = false;
    Console::As as(tasksFrom);
    system_info::printTasks(console, tasksBefore, tasksTotal);
    console.printf("loop: %lu passes in the last second, chip %.1f C\n", (unsigned long)(loopPasses - tasksPasses), sys::chipCelsius());
    std::vector<TaskSample>().swap(tasksBefore);
}


// `screenshot [seconds]` (issue #67, Q209): the frame as it is composed, as a PNG on the card. The
// pause is for getting to the screen you want: from the Shell, "now" is always the Shell.
static bool shotPending = false;
static Console::Origin shotFrom;
static uint32_t shotDueMs = 0;
static std::atomic<bool> shotSaved{false};

static void saveScreenshot() {
    if (!storageService || !storageService->state().present) return (void)console.println("screenshot: error no SD card");
    char name[96];  // what six %d can write as far as GCC knows: 11 characters each
    int64_t now = clockService ? clockService->utcNow() : -1;
    if (now >= 0) {
        time_t t = static_cast<time_t>(now);
        struct tm local;
        localtime_r(&t, &local);
        snprintf(name, sizeof name, "/screenshots/%04d%02d%02d-%02d%02d%02d.png", local.tm_year + 1900, local.tm_mon + 1, local.tm_mday,
                 local.tm_hour, local.tm_min, local.tm_sec);
    } else snprintf(name, sizeof name, "/screenshots/shot-%lu.png", (unsigned long)(nowMs() / 1000));  // no clock yet
    std::string path = name;
    Console::Origin from = shotFrom;
    storageService->runJob([path, from]() {
        Console::As as(from);
        Canvas& frame = screen.canvas();
        const uint8_t* pixels = static_cast<const uint8_t*>(frame.getBuffer());
        int w = frame.width(), h = frame.height();
        if (!pixels) return (void)console.println("screenshot: error no frame");
        card::ensureFolder("/screenshots");
        card::File f = card::open(path.c_str(), "w");
        if (!f) return (void)console.printf("screenshot: error the card refused to make %s\n", path.c_str());
        png::Rgb332Writer writer(w, h, [&f](const uint8_t* data, size_t len) { return f.write(data, len) == len; });
        bool ok = writer.begin();
        for (int y = 0; ok && y < h; y++) ok = writer.row(pixels + y * w);  // read as it stands: it may tear
        ok = ok && writer.end();
        f.close();
        if (!ok) {
            card::remove(path.c_str());
            return (void)console.println("screenshot: error the card refused a write");
        }
        console.printf("screenshot: saved %s (%u bytes)\n", path.c_str(), (unsigned)png::Rgb332Writer::fileSize(w, h));
        shotSaved = true;  // the main loop says so on the screen, after the picture is taken
    });
}

// `ssh ...` (issue #2, Q265): the session is the SSH App's; this opens it there.
static void sshCommand(const std::string& arg) {
    if (!sshService) return (void)console.println("ssh: not available in Safe Mode");
    SshService& s = *sshService;
    if (arg == "status") {
        bool live = s.state() != SshService::State::Idle && s.state() != SshService::State::Ended;
        if (s.state() == SshService::State::Idle) console.println("ssh: no session");
        else console.printf("ssh: %s%s%s\n", s.target().text().c_str(), live ? ", " : ": ", s.state() == SshService::State::Open ? "open" : s.status().c_str());
        console.printf("ssh: this device's key: %s\n", s.hasKey() ? s.publicKey().c_str() : "none (the SSH App makes one)");
    } else if (arg == "stop") {
        s.disconnect();
        console.println("ssh: stopped");
    } else if (text::indexOf(arg, '@') > 0) {
        std::string why = sshApp->connectTo(arg.c_str());
        if (!why.empty()) return (void)console.printf("ssh: error %s\n", why.c_str());
        if (!apps->open("ssh")) return (void)console.println("ssh: connecting, but Setup is running");
        console.printf("ssh: connecting to %s, in the SSH App\n", s.target().text().c_str());
    } else {
        console.println("ssh: user@host[:port] | status | stop");
    }
}

// `scp ...`: see ScpService. It needs the key and the trusted server the SSH App sets up.
static void scpCommand(const std::string& arg) {
    if (!scpService) return (void)console.println("scp: not available in Safe Mode");
    term::ScpArgs args;
    std::string why = term::parseScp(arg.c_str(), args);
    if (!why.empty()) return (void)console.printf("scp: %s\n", why.c_str());
    why = scpService->start(args, sshService && sshService->state() != SshService::State::Idle && sshService->state() != SshService::State::Ended);
    if (!why.empty()) console.printf("scp: error %s\n", why.c_str());
}

// `vpn ...` (issue #8). Nothing here prints a key.
static void vpnCommand(const std::string& arg) {
    if (!vpnService) return (void)console.println("vpn: not available in Safe Mode");
    VpnService& v = *vpnService;
    if (arg == "up" || arg.starts_with("up ")) {
        if (!v.configured()) return (void)console.println("vpn: error not set: copy a .conf to /vpn/wg0.conf, then `vpn import`");
        uint32_t seconds = arg.length() > 3 ? text::clamp(text::toInt(text::sub(arg, 3)), 0, 86400) : 0;
        v.want(true, seconds);
        if (seconds) console.printf("vpn: on for %lu s\n", (unsigned long)seconds);
        else console.println("vpn: on");
    } else if (arg == "down") {
        v.want(false);
        console.println("vpn: off");
    } else if (arg == "import" || arg.starts_with("import ")) {
        std::string path = arg.length() > 7 ? text::sub(arg, 7).c_str() : "/vpn/wg0.conf";
        std::string why = v.importFile(*storageService, path);
        if (!why.empty()) return (void)console.printf("vpn: error %s\n", why.c_str());
        console.printf("vpn: imported, through it %s. %s still holds the private key: `rm -f` it\n", net::describeWgRouting(v.config()).c_str(), path.c_str());
    } else if (arg == "forget") {
        v.forget();
        console.println("vpn: forgotten");
    } else if (arg == "status") {
        if (!v.configured()) return (void)console.println("vpn: not set");
        const net::WgConfig& k = v.config();
        console.printf("vpn: %s%s, server %s:%u, this device %s/%d, through it %s\n", v.wanted() ? "" : "off, ", v.wanted() ? v.stateText() : "configured",
                       k.endpointHost.c_str(), (unsigned)k.endpointPort, net::formatIpv4(k.address).c_str(), k.prefix, net::describeWgRouting(k).c_str());
        int64_t now = clockService->utcNow(), last = v.lastHandshake();
        if (last > 0 && now >= last) console.printf("vpn: last handshake %ld s ago\n", (long)(now - last));
        if (!v.lastError().empty()) console.printf("vpn: %s\n", v.lastError().c_str());
        console.printf("vpn: start with Wi-Fi %s\n", settings.getBool(Setting::VpnAuto) ? "on" : "off");
    } else if (arg == "auto on" || arg == "auto off") {
        settings.setBool(Setting::VpnAuto, arg == "auto on");
        console.printf("vpn: start with Wi-Fi %s\n", arg == "auto on" ? "on" : "off");
    } else {
        console.println("vpn: status | up [seconds] | down | import [path] | forget | auto on|off");
    }
}

// Fn+p (issue #83): the screen as it is, dialog, help panel or Toast included. Not the page that
// shows the Debug Console's token: a picture of it is a copy of the token in a file.
static void screenshotKey() {
    const char* why = nullptr;
    if (apps->foreground().showsSecret()) why = "No screenshot here: it shows the token";
    else if (!storageService || !storageService->state().present) why = "No SD card for the screenshot";
    if (why) {
        bus.publish(Event::notification(why, NotificationLevel::Warning, NotificationSource::None));
        return;
    }
    shotFrom = Console::Origin::System;
    saveScreenshot();
}

// Every key goes through here, from the keyboard or from a console's `key`.
// Installing a release by itself (issue #52, Settings > System > Install updates): once the daily
// check has found one, wait until nothing would be cut by a restart and no key was pressed for a
// while, then ask on the screen, over whatever is open. Left unanswered for 30 s, it is installed.

// Would a restart now cut something short?
static bool busyForRestart() {
    return gnssService->tracking() || loraCapture->capturing() || upload.active() || fileOps->busy() ||
           (scpService && scpService->busy()) || (sshService && sshService->active()) || (webShare && webShare->running()) ||
           (noiseTest && noiseTest->running()) || update->phase() != UpdateService::Phase::Idle || update->onProbation() ||
           update->giteaBusy();
}

static void autoUpdateStep(uint32_t now) {
    static int shownSeconds = -1;
    if (!settings.getBool(Setting::InstallUpdates) && (autoUpdate.waiting() || autoUpdate.asking())) autoUpdate.withdraw();
    std::string tag;
    if (update->takeOffer(tag)) autoUpdate.offer(tag);
    if (auto answer = autoQuestion.answer()) autoUpdate.answer(answer->confirmed());
    switch (autoUpdate.step(now, busyForRestart(), now - lastKeyMs)) {
        case release::AutoUpdate::Action::None: break;
        case release::AutoUpdate::Action::Ask:
            autoQuestion.ask(Asked::It, {"Cancel", "Accept"});
            power->onNotification(now, now + release::AutoUpdate::kAskMs);  // a screen that is off lights up for it
            autoRedraw = true;
            break;
        case release::AutoUpdate::Action::Dismiss:
            autoQuestion.close();
            autoRedraw = true;
            break;
        case release::AutoUpdate::Action::Install: {
            autoQuestion.close();
            autoRedraw = true;
            std::string why = update->requestInstall(autoUpdate.tag(), true);
            if (!why.empty())
                bus.publish(Event::notification(("Update not installed: " + why).c_str(), NotificationLevel::Warning, NotificationSource::Settings));
            break;
        }
    }
    int seconds = autoUpdate.asking() ? autoUpdate.secondsLeft(now) : -1;
    if (seconds != shownSeconds) {
        shownSeconds = seconds;
        autoRedraw = true;
    }
}

// The PIN, while a phone pairs (Q322): over everything, until the pairing ends or it is put away.
static void pinStep() {
    uint32_t pin = companionService ? companionService->pin() : 0;
    if (pinQuestion.answer()) {  // put away
        pinHidden = pin;
        autoRedraw = true;
    }
    if (pin && pin != pinHidden && !pinQuestion.open()) {
        pinQuestion.ask(Asked::It, {"OK"});
        pinShown = pin;
        power->onNotification(nowMs(), nowMs() + 60000);  // a screen that is off lights up for it
        autoRedraw = true;
    }
    if (!pin && pinQuestion.open()) {
        pinQuestion.close();
        autoRedraw = true;
    }
}

// Fn+- and Fn+= on any screen: the Volume a step down or up, shown for a moment and heard as a click
// at the new level. The screen off, it stays off: the bar isn't drawn, the click still says how loud.
static void volumeKey(int direction) {
    settings.setInt(Setting::Volume, sound::stepped(settings.getInt(Setting::Volume), direction));
    audio::setVolume(settings.getInt(Setting::Volume));  // now, not when the event is dispatched: the click follows
    audio::click();
    volumeShownUntil = nowMs() + kVolumeShownMs;
    if (!volumeShownUntil) volumeShownUntil = 1;
    autoRedraw = true;
}

static bool pocketKey(const KeyEvent& e) { return e.key == Key::VolumeDown || e.key == Key::VolumeUp || e.key == Key::PlayPause; }

static void handleKey(const KeyEvent& e) {
    if (e.key == Key::Screenshot) return screenshotKey();
    if (e.key == Key::PlayPause) return player ? player->togglePause() : void();
    if (pocketKey(e)) return volumeKey(e.key == Key::VolumeUp ? 1 : -1);
    if (pinQuestion.onKey(e)) return;
    if (autoQuestion.onKey(e)) return;  // the question takes every key until it is answered
    if (e.key == Key::Notifications) return (void)apps->visit("notifications");  // or back where it was opened
    apps->handleKey(e);
}

static void screenshotStep() {
    if (shotPending && static_cast<int32_t>(nowMs() - shotDueMs) >= 0) {
        shotPending = false;
        saveScreenshot();
    }
    if (shotSaved.exchange(false))
        bus.publish(Event::notification("Screenshot saved in /screenshots", NotificationLevel::Info, NotificationSource::Storage));
}

// Commands that only touch what Safe Mode starts.
// `debug off <seconds>`: the console closes and comes back by itself. It can't open itself wider
// that way (it was on, with the same token), and it's how its closing and reopening is tested from afar.
static bool debugResumes = false;
static uint32_t debugResumeMs = 0;
static void debugResumeStep() {
    if (!debugResumes || static_cast<int32_t>(nowMs() - debugResumeMs) < 0) return;
    debugResumes = false;
    settings.setBool(Setting::DebugConsole, true);
}

// `debug ...`: the Debug Console's switch and token (ADR 0010). Switching it on and setting its token
// are for USB serial only (Q192): whoever holds the cable holds the device anyway, and the console
// can't be used to open itself wider. The token is never printed.
static void debugCommand(const std::string& args, bool fromSerial) {
    if (args == "status") {
        console.printf("debug: %s, token %s, client %s\n", settings.getBool(Setting::DebugConsole) ? "on" : "off",
                       settings.getString(Setting::DebugToken).empty() ? "not set" : "set", debugConsole->clientConnected() ? "connected" : "none");
    } else if (args == "off") {
        settings.setBool(Setting::DebugConsole, false);
        console.println("debug: off");
    } else if (args.starts_with("off ")) {  // debug off <seconds>: a pause, then on again as it was
        uint32_t seconds = text::clamp(text::toInt(text::sub(args, 4)), 1, 600);
        if (!settings.getBool(Setting::DebugConsole)) return (void)console.println("debug: it is off");
        settings.setBool(Setting::DebugConsole, false);
        debugResumeMs = nowMs() + seconds * 1000;
        debugResumes = true;
        console.printf("debug: off for %lu s\n", (unsigned long)seconds);
    } else if (!fromSerial) {
        console.println("debug: over USB serial only (or Settings > System > Debug Console)");
    } else if (args == "on") {
        DebugConsole::switchOn(settings);
        console.println("debug: on (the token is in Settings > System > Debug Console)");
    } else if (args == "token new") {
        settings.setString(Setting::DebugToken, DebugConsole::freshToken());
        console.println("debug: a new token (it is in Settings > System > Debug Console)");
    } else if (args.starts_with("token ")) {
        std::string token = debug::tidyToken(text::sub(args, 6).c_str());
        bool ok = debug::validToken(token) && settings.setString(Setting::DebugToken, token);
        console.println(ok ? "debug: token set" : "debug: a token is 16 to 64 characters");
    } else console.println("debug: status | off [seconds] | on | token <16 to 64 characters> | token new");
}


// `lora noise test [gnss|quiet]` (issue #20): the Sweep under one changed condition at a time.
static void startNoiseTest(const std::string& which) {
    using C = NoiseTest::Condition;
    if (which.empty()) {
        // One thing changed at a time, each put back before the next (issue #20). Wi-Fi off cuts the
        // Debug Console: the report prints when it's over, and `lora noise report` shows it again.
        auto radioOptions = [](bool ldo, bool boosted) { return [=]() { radioService->debugOptions(ldo, boosted); }; };
        std::vector<C> conditions = {
            {"as it is", nullptr, nullptr},
            {"loop spinning", []() { loopSpin = true; }, []() { loopSpin = false; }},
            {"GNSS in standby", []() { gnssService->send("PCAS12,30"); }, []() { gnssService->restart(nowMs()); }, 2500},
            {"CPU at 160 MHz", []() { sys::setCpuMhz(160); }, []() { sys::setCpuMhz(240); }},
            {"CPU at 80 MHz", []() { sys::setCpuMhz(80); }, []() { sys::setCpuMhz(240); }},
            {"radio regulator: LDO", radioOptions(true, true), radioOptions(false, true)},
            {"radio gain not boosted", radioOptions(false, false), radioOptions(false, true)},
            {"as it is, again", nullptr, nullptr},
            {"Wi-Fi off", []() { wifi->debugPause(true); }, []() { wifi->debugPause(false); }, 4000},
            {"screen on", []() { power->onKey(nowMs()); }, nullptr, 1000},
            {"as it is, at the end", nullptr, nullptr, 8000},
        };
        noiseTest->start(std::move(conditions));
    } else if (which == "quiet") {
        // The same conditions as the first test, with the GNSS receiver in standby throughout: with
        // the loudest source out of the way, what else shows?
        auto radioOptions = [](bool ldo, bool boosted) { return [=]() { radioService->debugOptions(ldo, boosted); }; };
        std::vector<C> conditions = {
            {"GNSS on (reference)", nullptr, nullptr},
            {"GNSS in standby", []() { gnssService->send("PCAS12,300"); }, nullptr, 2500},
            {"+ loop spinning", []() { loopSpin = true; }, []() { loopSpin = false; }},
            {"+ CPU at 160 MHz", []() { sys::setCpuMhz(160); }, []() { sys::setCpuMhz(240); }},
            {"+ CPU at 80 MHz", []() { sys::setCpuMhz(80); }, []() { sys::setCpuMhz(240); }},
            {"+ radio regulator: LDO", radioOptions(true, true), radioOptions(false, true)},
            {"+ radio gain not boosted", radioOptions(false, false), radioOptions(false, true)},
            {"GNSS in standby, again", nullptr, nullptr},
            {"+ Wi-Fi off", []() { wifi->debugPause(true); }, []() { wifi->debugPause(false); }, 4000},
            {"+ screen on", []() { power->onKey(nowMs()); }, nullptr, 1000},
            {"+ antenna switched off", []() { radioService->debugAntenna(false); }, []() { radioService->debugAntenna(true); }},
            {"+ antenna off, gain not boosted", []() { radioService->debugAntenna(false); radioService->debugOptions(false, false); },
             []() { radioService->debugAntenna(true); radioService->debugOptions(false, true); }},
            {"GNSS in standby, at the end", nullptr, []() { gnssService->restart(nowMs()); }, 8000},
        };
        noiseTest->start(std::move(conditions));
    } else {
        // The first test pointed at the GNSS receiver. Is it the receiver working, or its serial
        // line (about 20 sentences a second, next to the antenna)? Standby stops both; one sentence
        // a second quietens the line and leaves the receiver tracking. PCAS03 picks the sentences:
        // GGA, GLL, GSA, GSV, RMC, VTG, ZDA, ANT; all eight are on by default.
        auto standby = []() { gnssService->send("PCAS12,30"); };
        auto wake = []() { gnssService->restart(nowMs()); };
        std::vector<C> conditions = {
            {"as it is", nullptr, nullptr},
            {"GNSS in standby", standby, wake, 2500},
            {"GNSS on again", nullptr, nullptr, 5000},
            {"GNSS: RMC only", []() { gnssService->send("PCAS03,0,0,0,0,1,0,0,0,0,0,,,0,0"); },
             []() { gnssService->send("PCAS03,1,1,1,1,1,1,1,1,0,0,,,0,0"); }, 2500},
            {"GNSS: all sentences again", nullptr, nullptr, 3000},
            {"GNSS in standby, again", standby, wake, 2500},
            {"GNSS on again", nullptr, nullptr, 5000},
        };
        noiseTest->start(std::move(conditions));
    }
}

// `play`: the Player Service from the console (play <path>, pause, stop, next, prev, resume, seek <+-s>, status).
static void playCommand(const std::string& args) {
    if (!player) return (void)console.println("play: error not in Safe Mode");
    std::string why;
    if (args == "pause") player->togglePause();
    else if (args == "stop") player->stopPlaying();
    else if (args == "next") player->next();
    else if (args == "prev") player->previous();
    else if (args == "resume") why = player->resume();
    else if (args.rfind("seek ", 0) == 0) player->seekBy(std::atoi(args.c_str() + 5) * 1000);
    else if (!args.empty() && args != "status") why = player->playFile(args[0] == '/' ? args : "/" + args);
    if (!why.empty()) return (void)console.printf("play: error %s\n", why.c_str());
    if (!args.empty() && args != "status") return (void)console.println("play: ok");
    auto st = player->status();
    const char* mode = st.mode == PlayerService::Mode::Playing ? "playing" : st.mode == PlayerService::Mode::Paused ? "paused" : "stopped";
    if (st.mode == PlayerService::Mode::Stopped) {
        console.printf("play: stopped%s%s\n", player->canResume() ? ", resume " : "", player->canResume() ? (player->resumePath() + " at " + sound::lengthText(player->resumeMs())).c_str() : "");
        return;
    }
    console.printf("play: %s %s (%d/%d) %s / %s | %s %lu Hz %u ch %u bit %lu kbit/s | holds %u KB, stack left %u, underruns %lu%s%s\n", mode,
                   st.path.c_str(), st.place, st.count, sound::lengthText(st.positionMs).c_str(), sound::lengthText(st.durationMs).c_str(),
                   sound::formatName(st.format), (unsigned long)st.sampleRate, st.channels, st.bits, (unsigned long)(st.bitrate / 1000),
                   (unsigned)(st.memory / 1024), (unsigned)st.stackLeft, (unsigned long)st.underruns, st.shuffle ? " | shuffle" : "", st.repeat ? " | repeat" : "");
    if (!st.title.empty()) console.printf("play: %s%s%s\n", st.title.c_str(), st.artist.empty() ? "" : " - ", st.artist.c_str());
}

// `key <name|char>`: a key as if pressed (key up|down|left|right|select|back|home|del|tab|space|help|shot|voldown|volup).
static void keyCommand(std::string k) {
    // ctrl- alt- shift- before the name, in any order: `key ctrl-down`, `key alt-up`, `key ctrl-b`.
    bool ctrl = false, alt = false, shift = false;
    for (bool more = true; more;) {
        more = false;
        if (k.starts_with("ctrl-") && k.length() > 5) ctrl = more = true, k = text::sub(k, 5);
        if (k.starts_with("alt-") && k.length() > 4) alt = more = true, k = text::sub(k, 4);
        if (k.starts_with("shift-") && k.length() > 6) shift = more = true, k = text::sub(k, 6);
    }
    Key key = k == "up" ? Key::Up : k == "down" ? Key::Down : k == "left" ? Key::Left
            : k == "right" ? Key::Right : k == "back" ? Key::Back : k == "home" ? Key::Home
            : k == "del" ? Key::Delete : k == "tab" ? Key::Tab : k == "help" ? Key::Help : k == "shot" ? Key::Screenshot
            : k == "voldown" ? Key::VolumeDown : k == "volup" ? Key::VolumeUp : k == "playpause" ? Key::PlayPause
            : k == "notifications" ? Key::Notifications : Key::Select;
    KeyEvent ev = k == "space"                       ? KeyEvent::character(' ')
                  : k.length() == 1 && k[0] > ' ' ? KeyEvent::character((unsigned char)k[0])
                                                  : KeyEvent::of(key);
    ev.ctrl = ctrl;
    ev.alt = alt;
    ev.shift = shift;
    if (pocketKey(ev) && power->screen() == ScreenState::Off) return handleKey(ev);  // as on the keyboard: it stays dark
    if (!power->onKey(nowMs()) || ev.key == Key::Notifications) handleKey(ev);  // Fn+n wakes the screen and opens
}

static void wifiStatusCommand() {
    console.printf("wifi: state %d ssid '%s' rssi %d ip %s clock %s heap %u min %u | fw %s%s\n",
                   (int)wifi->state(), wifi->ssid().c_str(), wifi->rssi(), wifi->ip().c_str(),
                   clockService->displayTime().c_str(), (unsigned)sys::freeHeap(), (unsigned)sys::minFreeHeap(), versionString(),
                   update->onProbation() ? " (on probation)" : "");
    WifiService::Connection c = wifi->connection();  // S1, Q115: what's in use and where it came from
    if (c.connected) {
        console.printf("wifi: address %s/%d (%s), gateway %s\n", c.address.c_str(), c.prefix, c.fixed ? "fixed" : "DHCP",
                       c.gateway.empty() ? "none" : c.gateway.c_str());
        console.printf("wifi: dns %s %s (%s)\n", c.dns[0].empty() ? "none" : c.dns[0].c_str(), c.dns[1].c_str(),
                       vpnService && vpnService->dnsThroughIt() ? "VPN" : c.dnsFromSettings ? "Settings" : "DHCP");
        console.print("wifi: ntp");
        for (int i = 0; i < c.ntpCount; i++) console.printf(" %s (%s%s)", c.ntp[i].server.c_str(), c.ntp[i].fromDhcp ? "DHCP" : "Settings", c.ntp[i].answered ? ", answered" : "");
        console.println(c.ntpCount ? "" : " none");
    }
}

// `wifi ip <ssid> dhcp | <address>/<prefix> [gateway] [try <seconds>] | keep` (the SSID may hold spaces).
static void wifiIpCommand(std::string rest) {
    if (rest == "keep") {  // the trial setting stays
        console.println(ipTrial.active ? "wifi ip: kept" : "wifi ip: no trial running");
        ipTrial.active = false;
        return;
    }
    uint32_t trialS = 0;
    size_t tryAt = rest.rfind(" try ");
    if (tryAt != std::string::npos) {
        trialS = strtoul(rest.c_str() + tryAt + 5, nullptr, 10);
        rest = rest.substr(0, tryAt);
    }
    std::string ssid, why;
    net::FixedIp fixed;
    bool dhcp = rest.size() > 5 && rest.compare(rest.size() - 5, 5, " dhcp") == 0;
    if (dhcp) ssid = rest.substr(0, rest.size() - 5);
    else {
        size_t slash = rest.rfind('/'), space = slash == std::string::npos ? slash : rest.rfind(' ', slash);
        if (space == std::string::npos) why = "usage: wifi ip <ssid> dhcp | <address>/<prefix> [gateway]";
        else {
            ssid = rest.substr(0, space);
            why = net::parseFixed(rest.substr(space + 1), fixed);
        }
    }
    const SavedNetwork* before = why.empty() ? savedNetworks->find(ssid) : nullptr;
    if (before && trialS) ipTrial = {true, nowMs() + trialS * 1000, ssid, before->fixed, before->ip};
    if (why.empty()) why = savedNetworks->setIp(ssid, dhcp ? nullptr : &fixed);
    if (!why.empty()) return (void)console.printf("wifi ip: %s\n", why.c_str());
    console.printf("wifi ip: %s is now %s\n", ssid.c_str(), dhcp ? "Automatic (DHCP)" : net::formatFixed(fixed).c_str());
    wifi->ipSettingChanged(ssid);
}

// The console's commands (lib/debug/src/command_table.h): the table says which command a line is and what
// follows its name; each has its `case` here, and a command without one doesn't build.
#pragma GCC diagnostic push
#pragma GCC diagnostic error "-Wswitch"
static void runCommand(std::string line, bool fromSerial = false) {
    using debug::Cmd;
    text::trim(line);
    if (line.empty()) return;
    if (line[0] >= 'A' && line[0] <= 'Z') {  // an App, by its name with a capital
        if (safeMode) return (void)console.println("not available in Safe Mode");
        const AppInfo* app = apps ? apps->byCommand(line.c_str()) : nullptr;
        if (!app) {
            console.printf("No App called %s:", line.c_str());
            if (apps)
                for (auto* a : apps->visibleApps()) console.printf(" %s", AppManager::commandFor(a->id).c_str());
            console.println();
        } else if (apps->open(app->id)) console.printf("%s\n", app->title);
        else console.println("Not now: Setup is running");
        return;
    }
    debug::ParsedCommand parsed = debug::parseCommand(line);
    if (parsed.result != debug::ParsedCommand::Result::Ok) return (void)console.println(debug::commandProblem(parsed, line).c_str());
    if (safeMode && !parsed.spec->safeMode) return (void)console.println("not available in Safe Mode");
    const std::string& args = parsed.args;
    const std::string name = parsed.spec->name;
    const bool on = name.ends_with(" on") || name.ends_with(" start");  // the on|off and start|stop pairs
    switch (parsed.spec->cmd) {
        case Cmd::Help:  // printed a part at a time by helpStep()
            helpAt = 0;
            helpFrom = console.origin();
            break;
        case Cmd::NetTool: netTools.command(line.c_str()); break;
        case Cmd::Cancel:  // whichever is running: a network tool, a copy, a file operation
            netTools.cancel();
            if (scpService) scpService->cancel();
            fileCommand(line);
            break;
        case Cmd::Uname: console.println(unameString().c_str()); break;
        case Cmd::Scp: scpCommand(args); break;
        case Cmd::Ssh: sshCommand(args.empty() ? std::string("status") : args); break;
        case Cmd::Vpn: vpnCommand(args.empty() ? std::string("status") : args); break;
        case Cmd::Debug: debugCommand(args, fromSerial); break;
        case Cmd::Screenshot: {
            uint32_t seconds = text::clamp(text::toInt(args), 0, 60);
            shotPending = true;
            shotFrom = console.origin();
            shotDueMs = nowMs() + seconds * 1000;
            if (seconds) console.printf("screenshot: in %lu s\n", (unsigned long)seconds);
            break;
        }
        // Over the Debug Console these never get here: its own task answers them.
        case Cmd::RdbgOnly: console.println("Debug Console only: scripts/rdbg.py speaks it"); break;
        case Cmd::Info:
            system_info::printSystem(console);
            console.printf("wifi: %s, ip %s, rssi %d | sd: %s, %u write faults\n", wifi->ssid().c_str(), wifi->ip().c_str(),
                           wifi->rssi(), storageService->state().present ? "present" : "none", (unsigned)card::faults().count);
            if (apps) console.printf("app: %s%s\n", apps->foregroundTitle() ? apps->foregroundTitle() : "Launcher", apps->help().isOpen() ? " (the help panel is open)" : "");
            console.printf("update: %s | debug console: %s\n", update->onProbation() ? "on probation" : "confirmed",
                           !debugConsole->on() ? "off" : debugConsole->clientConnected() ? "on, a client connected" : "on");
            system_info::printSlots(console, nvs);
            break;
        case Cmd::LoopSpin:
            loopSpin = on;
            console.printf("loop: %s\n", loopSpin ? "spinning, no rest" : "resting between passes");
            break;
        case Cmd::MemMark:  // what a feature costs (ADR 0006, 0012): mark, use it, then `mem peak`
            heap_caps_monitor_local_minimum_free_size_stop();  // a mark before: from now instead
            heap_caps_monitor_local_minimum_free_size_start();
            memMark = {true, sys::freeHeap(), sys::largestBlock(), sys::largestBlock()};
            console.printf("mem: marked, %u B free, largest block %u B\n", (unsigned)memMark.free, (unsigned)memMark.largest);
            break;
        case Cmd::MemPeak: {
            if (!memMark.on) return (void)console.println("mem: `mem mark` first");
            uint32_t low = sys::minFreeHeap();
            console.printf("mem: %u B free now, lowest %u B since the mark: it cost %u B; smallest largest block %u B (%u at the mark)\n",
                           (unsigned)sys::freeHeap(), (unsigned)low, (unsigned)(memMark.free > low ? memMark.free - low : 0),
                           (unsigned)memMark.smallestLargest, (unsigned)memMark.largest);
            break;
        }
        case Cmd::Tasks:  // sampled now, printed a second later by tasksStep(): the loop must run in between
            tasksTotal = system_info::sampleTasks(tasksBefore);
            tasksDueMs = nowMs() + 1000;
            tasksPasses = loopPasses;
            tasksPending = true;
            tasksFrom = console.origin();
            break;
        case Cmd::Net:  // bytes each service has read and written since boot (S1, Q121)
            for (int i = 0; i < static_cast<int>(net::User::Count); i++) {
                net::Traffic t = net::traffic(static_cast<net::User>(i));
                console.printf("net: %-14s in %10lu  out %10lu\n", net::userName(static_cast<net::User>(i)), (unsigned long)t.in,
                               (unsigned long)t.out);
            }
            break;
        case Cmd::Reboot:
            console.println("restarting");
            delayMs(300);
            sys::restart();
            break;
        case Cmd::BootOther: console.printf("boot other: %s\n", system_info::bootOtherSlot()); break;
        case Cmd::LogLevel: {
            int level = text::clamp(text::toInt(args), 0, 5);
            esp_log_level_set("*", static_cast<esp_log_level_t>(level));
            console.printf("log level: %d\n", level);
            break;
        }
        case Cmd::Update: updateCommand(args); break;
        case Cmd::Install: update->installFromSd(args.c_str()); break;  // Update from SD
        case Cmd::FileOp: fileCommand(line); break;
        case Cmd::Ls: {
            if (!storageService->state().present) return (void)console.println("sd: no card");
            std::string path = args.empty() ? "/" : args, pattern;
            const std::string asked = path;
            if (files::hasGlob(path) && !files::splitGlob(asked, path, pattern))  // /notes/*.txt: the folder, and what to show of it
                return (void)console.println("ls: error a pattern goes in the last part of a path: /notes/*.txt");
            Console::Origin from = console.origin();
            storageService->runJob([path, pattern, asked, from]() {  // card access stays on the storage task
                Console::As as(from);
                card::Walk w = card::forEachEntry(path, 2000, [&](card::File& f) {
                    if (pattern.empty() || files::globMatch(pattern, f.name()))
                        console.printf("%10u  %-16s  %s%s\n", f.isDirectory() ? 0u : (unsigned)f.size(),
                                       files::formatStamp(static_cast<uint32_t>(f.getLastWrite())).c_str(), f.name(), f.isDirectory() ? "/" : "");
                    return true;
                });
                if (!w.opened) return (void)console.printf("ls: %s is not a folder\n", path.c_str());
                if (w.cut) console.printf("ls: only the first %u entries\n", (unsigned)w.seen);
                console.printf("ls: end of %s\n", asked.c_str());
            });
            break;
        }
        case Cmd::Cat: {  // the first 1200 bytes, read on the storage task (card access stays there) and printed here
            if (!storageService->state().present) return (void)console.println("cat: no SD card");
            constexpr size_t kShown = 1200;
            std::string text;
            size_t size = 0;
            bool opened = false;
            bool ran = storageService->runAndWait([&]() {
                card::File f = card::open(args.c_str());
                if (!f) return;
                opened = true;
                size = f.size();
                text.resize(kShown);
                text.resize(f.read(reinterpret_cast<uint8_t*>(text.data()), kShown));
                f.close();
            });
            if (!ran) return (void)console.println("cat: the card didn't answer, try again");
            if (!opened) return (void)console.printf("cat: cannot open %s\n", args.c_str());
            console.printf("--- %s (%u B) ---\n", args.c_str(), (unsigned)size);
            console.print(text);
            console.println("\n--- end ---");
            break;
        }
        case Cmd::SdFill: {  // sd fill <folder> <count>: small files, to test a crowded folder
            int space = text::lastIndexOf(args, ' ');
            if (space < 1) return (void)console.println("sd fill: usage: sd fill <folder> <count>");
            std::string folder = text::sub(args, 0, space);
            int count = text::clamp(text::toInt(text::sub(args, space + 1)), 0, 1000);
            Console::Origin from = console.origin();
            storageService->runJob([folder, count, from]() {
                Console::As as(from);
                int made = 0;
                for (int i = 1; i <= count; i++) {
                    char file[24];
                    snprintf(file, sizeof file, "file-%04d.txt", i);
                    card::File f = card::open(files::joinPath(folder, file).c_str(), "w");
                    if (!f) break;
                    f.printf("file %d\n", i);
                    f.close();
                    made++;
                }
                console.printf("sd fill: %d files in %s\n", made, folder.c_str());
            });
            break;
        }
        case Cmd::SdPut: startUpload(args); break;  // then raw bytes: see uploadStep()
        case Cmd::SdCard: {  // what the card says it is, from its CID register
            if (!storageService->state().present) return (void)console.println("sd card: no card");
            Console::Origin from = console.origin();
            storageService->runJob([from]() {
                Console::As as(from);
                uint8_t cid[16];
                const char* type = card::isSdhc() ? "SDHC/SDXC" : "SDSC";
                if (!card::cid(cid)) return (void)console.println("sd card: no SD card mounted");
                console.printf("sd card: %s, %.1f GB, %s\n", type, card::cardBytes() / 1e9, sdCardSummary(parseSdCid(cid)).c_str());
                console.printf("sd card: CID");
                for (uint8_t b : cid) console.printf(" %02x", b);
                console.println();
            });
            break;
        }
        case Cmd::SdList:
            storageService->requestListing();
            listingWanted = true;
            listingFrom = console.origin();
            break;
        case Cmd::Log: {  // appends to a test IRC Log
            std::string path = storage::dailyLogPath({"irc", "dev", "#test"}, clockService->localDate());
            storageService->appendLine(path, clockService->displayTime() + " " + args);
            console.printf("log: queued to %s\n", path.c_str());
            break;
        }
        case Cmd::LoraProbe: radioService->probe(console); break;
        case Cmd::LoraStatus: radioService->printStatus(console); break;
        case Cmd::LoraRx: radioService->setEcho(on); break;
        case Cmd::LoraPreset: {
            lora::ScanPreset p;
            bool found = lora::findScanPreset(args.c_str(), p);
            if (found) radioService->setPreset(p);
            console.printf("lora preset: %s\n", found ? p.name : "unknown (LongFast LongSlow MediumSlow MediumFast ShortSlow ShortFast LongMod MeshCore)");
            break;
        }
        case Cmd::LoraCustom: {
            double mhz = 0, bw = 0;
            unsigned sf = 0, cr = 0, sync = 0, preamble = 8;
            int n = sscanf(args.c_str(), "%lf %lf %u %u %x %u", &mhz, &bw, &sf, &cr, &sync, &preamble);
            // Inside what the Cap's SX1262 tunes (868 to 923 MHz) and LoRa's own limits.
            if (n < 5 || mhz < 863 || mhz > 928 || bw < 7 || bw > 500 || sf < 5 || sf > 12 || cr < 5 || cr > 8 || sync > 0xFF)
                console.println("lora custom: usage: lora custom <MHz> <BW kHz> <SF 5-12> <CR 5-8> <sync hex> [preamble]");
            else {
                radioService->setConfig({static_cast<uint32_t>(mhz * 1e6 + 0.5), static_cast<float>(bw), static_cast<uint8_t>(sf),
                                         static_cast<uint8_t>(cr), static_cast<uint8_t>(sync), static_cast<uint16_t>(preamble), "Custom"});
                console.printf("lora custom: %.3f MHz, BW %.1f kHz, SF %u, CR 4/%u, sync 0x%02X, preamble %u\n", mhz, bw, sf, cr, sync, preamble);
            }
            break;
        }
        case Cmd::LoraSweep:  // on [from MHz] [to MHz] [step kHz] | off | dump
            if (name == "lora sweep dump") radioService->printSweep(console);
            else if (name == "lora sweep off") {
                radioService->setSweepEcho(false);
                radioService->sweep(RadioService::ConsoleSweep, false);  // the console's own: not the App's
            } else {
                double from = 863, to = 870, step = 100;
                sscanf(args.c_str(), "%lf %lf %lf", &from, &to, &step);
                radioService->setSweepEcho(true);
                radioService->sweep(RadioService::ConsoleSweep, true, from * 1e6 + 0.5, to * 1e6 + 0.5, step * 1e3 + 0.5);
            }
            break;
        case Cmd::LoraCapture:
            if (!on) loraCapture->stop();
            else {
                std::string why = loraCapture->begin(nowMs());
                console.printf("lora capture: %s\n", why.empty() ? loraCapture->path().c_str() : why.c_str());
            }
            break;
        case Cmd::LoraInject: {  // <hex> [rssi] [snr]: as if received
            std::string hex = args;
            int space = text::indexOf(hex, ' ');
            float rssi = -100, snr = 5;
            if (space > 0) sscanf(hex.c_str() + space + 1, "%f %f", &rssi, &snr), hex = text::sub(hex, 0, space);
            uint8_t data[255];
            size_t n = 0;
            if (!roro::debug::parseHexBytes(hex.c_str(), data, sizeof data, n))
                return (void)console.println("lora inject: usage: lora inject <hex> [rssi] [snr], two digits a byte, 255 bytes at most");
            radioService->inject(data, n, rssi, snr);
            break;
        }
        case Cmd::LoraTx: {  // <hex>: a packet on the mesh, as it is (M5 step 1)
            uint8_t data[255];
            size_t n = 0;
            // Nothing goes out unless Mesh is Sending (Q316), and a typo is not a packet: `lora tx hello`
            // once sent two zero bytes on the public setting.
            if (!meshService || !meshService->sending())
                return (void)console.println("lora tx: Mesh is not Sending (Settings > GNSS and radio > Mesh)");
            if (!roro::debug::parseHexBytes(args.c_str(), data, sizeof data, n))
                return (void)console.println("lora tx: usage: lora tx <hex>, two digits a byte, 255 bytes at most");
            uint32_t wait = 0;
            RadioService::TxResult r = radioService->transmit(data, n, &wait);
            console.printf("lora tx: %u B, %s", (unsigned)n, RadioService::txResultText(r));
            if (r == RadioService::TxResult::OverBudget)
                wait == 0xFFFFFFFFu ? console.print(": longer than the whole hour allows") : console.printf(", %lu s to wait", (unsigned long)(wait / 1000));
            console.println();
            break;
        }
        case Cmd::LoraNoiseReport: noiseTest->printReport(console); break;
        case Cmd::LoraNoiseTest:
            if (noiseTest->running()) return (void)console.println("lora noise test: one is running");
            if (args.empty() || args == "gnss" || args == "quiet") startNoiseTest(args);
            else console.println("lora noise test [gnss|quiet]");
            break;
        // Bluetooth (M6, Q328): on and off is Settings > Bluetooth, which takes a restart to switch on.
        case Cmd::BleStatus: companionService->printStatus(console); break;
        case Cmd::BleOn:
            if (companionService->on()) return (void)console.println("ble: it is on");
            settings.setBool(Setting::Bluetooth, true);  // as Settings does: on from a restart
            console.println("ble: on; restarting");
            delayMs(300);
            sys::restart();
            break;
        case Cmd::BleOff:
            settings.setBool(Setting::Bluetooth, false);
            console.println("ble: off");
            break;
        case Cmd::BleForget: console.println(companionService->forgetPhone() ? "ble: the phone is forgotten: it must pair again" : "ble: it couldn't be forgotten"); break;
        // The mesh (M4, Q302): on and off is Settings > Mesh.
        case Cmd::MeshStatus: meshService->printStatus(console); break;
        case Cmd::MeshNodes: meshService->printNodes(console); break;
        case Cmd::MeshChannels: meshService->printChannels(console); break;
        case Cmd::MeshRx: meshService->setEcho(on); break;
        case Cmd::MeshOnOff: settings.setBool(Setting::MeshEnabled, on); break;
        case Cmd::MeshSendMode:  // Settings > Mesh: Sending, or back to Listening (Q316)
            if (on && !settings.canTransmit()) console.println("mesh: confirm the Region in Settings first: nothing transmits before");
            else {
                if (on) settings.setBool(Setting::MeshEnabled, true);
                settings.setBool(Setting::MeshSend, on);
                console.printf("mesh: %s\n", on ? "Sending" : "Listening");
            }
            break;
        case Cmd::MeshSend: {  // Q312: `mesh send <channel number> <text>`
            int space = text::indexOf(args, ' ');
            std::string why = space < 1 ? "usage: mesh send <channel number> <text>"
                                        : meshService->sendChannel(text::toInt(text::sub(args, 0, space)), text::sub(args, space + 1).c_str());
            console.printf("mesh: %s\n", why.empty() ? "sent" : why.c_str());
            break;
        }
        case Cmd::MeshDm: {  // `mesh dm <key's start or name> <text>`
            int space = text::indexOf(args, ' ');
            std::string who = space < 1 ? "" : text::sub(args, 0, space), why = "usage: mesh dm <key's start or name> <text>";
            for (const roro::mesh::NodeRecord& n : meshService->nodes())
                if (!who.empty() && (n.keyHex().rfind(who, 0) == 0 || n.name == who)) {
                    why = meshService->sendDirect(n.key, text::sub(args, space + 1).c_str());
                    if (why.empty()) why = "on its way to " + n.name;
                    break;
                }
            console.printf("mesh: %s\n", why.c_str());
            break;
        }
        case Cmd::MeshLogin: {  // Rooms (M6, Q339): `mesh login <key's start or name> [password]`: without one, the password kept.
            int space = text::indexOf(args, ' ');
            std::string who = space < 0 ? args : text::sub(args, 0, space);
            std::string password = space < 0 ? "" : text::sub(args, space + 1);
            std::string why = "no node " + who;
            for (const roro::mesh::NodeRecord& n : meshService->nodes())
                if (!who.empty() && (n.keyHex().rfind(who, 0) == 0 || n.name == who)) {
                    why = meshService->login(n.key, password);
                    if (why.empty()) why = "logging in to " + n.name;
                    break;
                }
            console.printf("mesh: %s\n", why.c_str());
            break;
        }
        case Cmd::MeshDms:
            for (const auto& t : meshService->direct().threads()) {
                console.printf("%02x%02x%02x%02x %s, %u messages, %d unread\n", t.peer[0], t.peer[1], t.peer[2], t.peer[3],
                               t.name.c_str(), (unsigned)t.messages.size(), t.unread);
                for (const auto& m : t.messages)
                    console.printf("  %s %s%s%s\n", m.own ? ">" : "<", m.text.c_str(), m.own ? "  " : "", m.own ? roro::mesh::messageStateText(m.state) : "");
            }
            break;
        case Cmd::MeshAdvert: {  // Q312
            if (!args.empty() && args != "flood") return (void)console.println("mesh advert [flood]");
            std::string why = meshService->advertise(args == "flood");
            if (!why.empty()) console.printf("mesh: no advert: %s\n", why.c_str());
            break;
        }
        case Cmd::MeshKey: {
            std::string key = meshService->publicKey();
            console.printf("mesh: %s\n", key.empty() ? "no key yet: it is made when Mesh is first Sending" : ("this device's public key " + key).c_str());
            break;
        }
        // The private key: USB serial (or the device's own Shell) only, as `debug token` (Q306, ADR 0010).
        case Cmd::MeshKeyExport:
        case Cmd::MeshKeyImport:
            if (!fromSerial) console.println("mesh: the key goes in and out over USB only");
            // While the Debug Console is on, its client can drive the Shell with `key` and read the
            // screen with `screenshot`: the key would leave over Wi-Fi after all.
            else if (debugConsole && debugConsole->on()) console.println("mesh: the key goes in and out over USB only: `debug off` first");
            else if (parsed.spec->cmd == Cmd::MeshKeyExport) {
                std::string key = meshService->exportKey();
                if (key.empty()) console.println("mesh: no key yet");
                else  // never into the Debug Console's ring, even while it is on (Q306, ADR 0004)
                    console.printPrivate(("mesh: this device's key, private then public; whoever has it can be this device:\n" + key + "\n").c_str());
            } else {
                std::string why = meshService->importKey(args.c_str());
                console.printf("mesh: %s\n", why.empty() ? "key taken" : why.c_str());
            }
            break;
        case Cmd::MeshChannelAdd: {  // #name, or <name><TAB><32 hex digits>
            int tab = text::indexOf(args, '\t');
            std::string channel = tab < 0 ? args : text::sub(args, 0, tab);
            std::string secret = tab < 0 ? "" : text::sub(args, tab + 1);
            std::string why = meshService->addChannel(channel, secret);
            console.printf("mesh: %s\n", why.empty() ? ("channel " + channel + " added").c_str() : why.c_str());
            break;
        }
        case Cmd::MeshChannelRemove: {
            std::string why = meshService->removeChannel(args);
            console.printf("mesh: %s\n", why.empty() ? ("channel " + args + " removed").c_str() : why.c_str());
            break;
        }
        case Cmd::GnssStatus: gnssService->printStatus(console, nowMs()); break;
        case Cmd::GnssRestart: gnssService->restart(nowMs()); break;
        case Cmd::GnssTrack:
            if (!on) gnssService->stopTrack();
            else {
                std::string why = gnssService->startTrack(nowMs());
                console.printf("gnss track: %s\n", why.empty() ? "recording" : why.c_str());
            }
            break;
        case Cmd::GnssNmea: gnssService->setEcho(on); break;
        case Cmd::GnssSend: console.println(gnssService->send(args.c_str()) ? "gnss: sent" : "gnss: off"); break;  // the checksum is added
        case Cmd::GnssQuiet:  // Settings > GNSS and radio > Pause GNSS for LoRa (issue #20)
            settings.setBool(Setting::GnssQuietForLora, on);
            console.printf("gnss quiet: %s\n", on ? "GNSS pauses while the LoRa radio listens" : "GNSS stays on");
            break;
        case Cmd::Imu:  // the Compass's sensor (issue #16), as it reads now
            if (!M5.Imu.update()) console.println("imu: no reading");
            else {
                auto d = M5.Imu.getImuData();
                console.printf("imu: type %d, accel %.2f %.2f %.2f g, gyro %.1f %.1f %.1f deg/s\n", static_cast<int>(M5.Imu.getType()),
                               d.accel.x, d.accel.y, d.accel.z, d.gyro.x, d.gyro.y, d.gyro.z);
            }
            break;
        case Cmd::Crash: crash_report::print(console, nvs); break;
        case Cmd::CrashAbort: abort();
        case Cmd::CrashWdt:
            for (;;) {}  // the main loop never yields: the task watchdog fires
        case Cmd::CoredumpErase: console.println(crash_report::erase() ? "coredump: erased" : "coredump: nothing to erase"); break;
        case Cmd::Led: {  // led <r> <g> <b> | led off: held until changed (the LED's test)
            int r = 0, g = 0, b = 0;
            if (args == "off") {
                statusLed->release();
                console.println("led: off");
            } else if (std::sscanf(args.c_str(), "%d %d %d", &r, &g, &b) == 3) {
                statusLed->hold(static_cast<uint8_t>(r), static_cast<uint8_t>(g), static_cast<uint8_t>(b), 100);
                console.printf("led: %s %d %d %d, the backlight at 100%% while lit\n", M5.Led.isEnabled() ? "lit" : "none on this board", r, g, b);
            } else {
                console.println("led <red> <green> <blue> (0-255) | led off");
            }
            break;
        }
        case Cmd::Burst:
            for (int i = 1; i <= 5; i++)
                bus.publish(Event::notification(("Burst " + std::to_string(i)).c_str(), NotificationLevel::Info, NotificationSource::None));
            break;
        case Cmd::Key: keyCommand(args); break;
        case Cmd::Theme:  // theme [0-6] [light|dark]
            if (!args.empty() && isdigit(static_cast<unsigned char>(args[0]))) settings.setInt(Setting::Theme, args[0] - '0');
            if (args.find("light") != std::string::npos) settings.setBool(Setting::ThemeLight, true);
            if (args.find("dark") != std::string::npos) settings.setBool(Setting::ThemeLight, false);
            for (int t = 0; t < ui::kThemeCount; ++t)
                console.printf("theme: %d %s%s\n", t, ui::themeName(t), t == settings.getInt(Setting::Theme) ? (settings.getBool(Setting::ThemeLight) ? " (light)" : " (dark)") : "");
            break;
        case Cmd::Sound: settings.setBool(Setting::Sound, on); break;
        case Cmd::Play: playCommand(args); break;
        case Cmd::Reminders: {
            int64_t now = reminderService->now();
            for (const reminders::Reminder* r : reminderService->book().sorted())
                console.printf("reminders: %s | %s | %s%s%s\n", r->done ? "done" : "to come", now >= 0 ? reminders::whenText(r->at, now).c_str() : "?",
                               r->name.c_str(), r->repeat == reminders::Repeat::Once ? "" : " | ", r->repeat == reminders::Repeat::Once ? "" : reminders::repeatName(r->repeat));
            console.printf("reminders: %u, %u to come%s\n", (unsigned)reminderService->book().all().size(), (unsigned)reminderService->book().pending(),
                           reminderService->clockSet() ? "" : "; the clock isn't set");
            break;
        }
        case Cmd::Remind: {  // remind <minutes> <name>
            size_t space = args.find(' ');
            int minutes = std::atoi(args.c_str());
            std::string name = space == std::string::npos ? "" : args.substr(space + 1);
            if (minutes <= 0 || name.empty()) return (void)console.println("remind: error remind <minutes> <name>");
            if (!reminderService->clockSet()) return (void)console.println("remind: error the clock isn't set");
            reminders::Reminder r;
            r.name = name;
            r.at = reminderService->now() + minutes * 60;
            console.println(reminderService->add(r) ? "remind: ok" : "remind: error a hundred already");
            break;
        }
        case Cmd::Todo: {
            std::vector<TodoApp::Summary> lists;
            if (!storageService->runAndWait([&]() { lists = TodoApp::readLists(); })) return (void)console.println("todo: no SD card");
            for (const auto& l : lists) console.printf("todo: %s | %d/%d | %s\n", l.name.c_str(), l.done, l.total, l.title.c_str());
            console.printf("todo: %u lists\n", (unsigned)lists.size());
            break;
        }
        case Cmd::Notifications: {  // notifications [clear]
            if (args == "clear") {
                notificationLog.clear();
                return (void)console.println("notifications: cleared");
            }
            if (notificationLog.entries().empty()) return (void)console.println("notifications: none");
            uint32_t now = nowMs();
            for (const auto& n : notificationLog.entries()) {
                const char* app = notificationApp(n.source);
                const char* level = n.level == NotificationLevel::Warning ? "warning" : n.level == NotificationLevel::Info ? "info" : "message";
                console.printf("notifications: %s | %s | %s%s%s\n", notificationWhen(n.ms, now, clockService->utcNow()).c_str(), level, n.text.c_str(),
                               app ? " | " : "", app ? app : "");
            }
            console.printf("notifications: %u, %d not seen\n", (unsigned)notificationLog.entries().size(), notificationLog.unseen());
            break;
        }
        case Cmd::Volume:  // volume [0-10]
            if (!args.empty() && !settings.setInt(Setting::Volume, std::atoi(args.c_str())))
                return (void)console.println("volume: error 0 to 10");
            console.printf("volume: %d/10\n", (int)settings.getInt(Setting::Volume));
            break;
        case Cmd::Short:
            settings.setInt(Setting::DimTimeoutS, 5);
            settings.setInt(Setting::OffTimeoutS, 10);
            break;
        case Cmd::Normal:  // one at a time, each below or above the other: this order reaches 30/60 from any pair (test_settings)
            settings.setInt(Setting::DimTimeoutS, 30);
            settings.setInt(Setting::OffTimeoutS, 60);
            settings.setInt(Setting::DimTimeoutS, 30);
            break;
        case Cmd::WifiStatus: wifiStatusCommand(); break;
        case Cmd::WifiAdd: {  // wifi add <ssid>\t<password>: credentials never touch the repo
            int tab = text::indexOf(args, '\t');
            std::string ssid = tab > 0 ? text::sub(args, 0, tab) : args;
            std::string pass = tab > 0 ? text::sub(args, tab + 1) : "";
            std::string error = savedNetworks->add(ssid, pass);
            console.printf("wifi add: %s\n", error.empty() ? "ok" : error.c_str());
            wifi->savedNetworksChanged();
            break;
        }
        case Cmd::WifiIp: wifiIpCommand(args); break;
        case Cmd::WifiServers: {  // wifi dns|ntp <a> [b]
            bool dns = name == "wifi dns";
            size_t space = args.find(' ');
            std::string first = args.substr(0, space), second = space == std::string::npos ? "" : args.substr(space + 1);
            Setting a = dns ? Setting::Dns1 : Setting::Ntp1, b = dns ? Setting::Dns2 : Setting::Ntp2;
            bool ok = settings.setStrings({{a, first}, {b, second}});  // both or neither
            if (!ok) console.printf("wifi %s: %s\n", dns ? "dns" : "ntp", dns ? "an IPv4 address, then a second one if you like" : "a host name or an IPv4 address, then a second one if you like");
            else {
                console.printf("wifi %s: %s %s\n", dns ? "dns" : "ntp", first.c_str(), second.c_str());
                wifi->serversChanged();
            }
            break;
        }
        case Cmd::WifiDnsAlways:
            settings.setBool(Setting::DnsAlways, on);
            wifi->serversChanged();
            break;
        case Cmd::GeminiGet:
            if (!geminiService || !geminiService->fetchToConsole(args.c_str())) console.println("gemini: busy, or unavailable in Safe Mode");
            break;
        case Cmd::GeminiTrust: {  // gemini trust <host> <port> <sha256>: accept a changed certificate
            char host[96] = "", fp[80] = "";
            int port = 1965;
            if (sscanf(args.c_str(), "%95s %d %79s", host, &port, fp) == 3) geminiService->trust(host, port, fp);
            else console.println("gemini trust <host> <port> <sha256>");
            break;
        }
        case Cmd::IrcStart: irc->connect(); break;
        case Cmd::IrcStop: irc->disconnect(); break;
        case Cmd::IrcSay: {  // irc say <buffer index> <text>
            int space = text::indexOf(args, ' ');
            int b = text::toInt(text::sub(args, 0, space));
            std::string said = text::sub(args, space + 1);
            irc->withSession([&](IrcSession& s) { s.input(b, said, clockService->utcNow()); });
            break;
        }
        case Cmd::IrcDump:
            console.printf("irc: status %d, unread %d, heap %u min %u\n", (int)irc->status(), irc->totalUnread(),
                           (unsigned)sys::freeHeap(), (unsigned)sys::minFreeHeap());
            {
                IrcConfig c = irc->draftConfig();  // which login is configured, never the secrets
                console.printf("irc: nick %s, sasl %s, nickserv %s, autojoin %u channels\n", c.nick.c_str(),
                               c.saslUser.empty() || c.saslPassword.empty() ? "off" : "on",
                               c.nickservPassword.empty() ? "off" : "on", (unsigned)c.autojoin.size());
            }
            irc->withSession([](IrcSession& s) {
                for (int i = 0; i < s.bufferCount(); i++) {
                    const auto& b = s.buffer(i);
                    console.printf("irc buffer %d %s unread %d%s\n", i, b.name.c_str(), b.unread, b.joined ? " joined" : "");
                    for (size_t j = 0; j < b.lines.size(); j++)
                        console.printf("   <%s> %s\n", b.lines[j].nick.c_str(), b.lines[j].text.c_str());
                }
            });
            break;
    }
}
#pragma GCC diagnostic pop

// What the Shell App runs (issue #67): trusted like USB serial (Q205), and echoed into the console so
// that a session reads the same from afar, except a token being set (Q210).
//
// The App only hands the line over: it is run from the main loop, like the consoles' commands, not
// from inside the key handler. Run from there, `rm` on a folder overflowed the main loop's stack
// (a key from the Debug Console, the App manager, the Shell, then runCommand a second time and
// printf under all of it): the loop has under 2 KB of stack to spare.
static std::deque<std::string> shellLines;

// A line that carries a secret (a console token, the mesh's private key, a password) is never echoed
// into the console, whose backlog a later client reads (Q210, M5 Q306): roro::debug::carriesSecret.

static void shellRun(const std::string& line) {
    if (shellLines.size() < 8) shellLines.push_back(line);
}

static void shellCommands() {
    while (!shellLines.empty()) {
        std::string line = std::move(shellLines.front());
        shellLines.pop_front();
        Console::As as(Console::Origin::Shell);  // what it prints, and what answers it later, is the Shell's
        if (!roro::debug::carriesSecret(line)) console.printf("> %s\n", line.c_str());  // the Shell shows its own, masked
        runCommand(line.c_str(), true);
    }
}

// What a path is, for the Shell to know whether `rm` deserves a question (Q209). With no card
// `rm` says so itself; a card that doesn't answer in time leaves it a file, which is asked about.
static ShellApp::Target shellProbe(const std::string& path) {
    if (!storageService->state().present) return ShellApp::Target::Missing;
    ShellApp::Target target = ShellApp::Target::File;
    storageService->runAndWait([&]() {
        card::File f = card::open(path.c_str());
        if (!f) target = ShellApp::Target::Missing;
        else if (f.isDirectory()) target = f.openNextFile() ? ShellApp::Target::FullFolder : ShellApp::Target::EmptyFolder;
    });
    return target;
}

// The entries of a folder that Tab could complete to, for the Shell (issue #67). Read on the storage
// task while the main loop waits, so it is held to what a crowded folder allows: 400 entries looked
// at, 24 given back.
static std::vector<std::string> shellList(const std::string& folder, const std::string& prefix, bool& more) {
    std::vector<std::string> names;
    more = false;
    if (!storageService->state().present) return names;
    storageService->runAndWait([&]() {
        std::string path = folder.size() > 1 ? folder.substr(0, folder.size() - 1) : folder;  // without the slash at its end
        card::Walk w = card::forEachEntry(path, 400, [&](card::File& f) {
            std::string name = f.name();
            bool fits = name.size() >= prefix.size();
            for (size_t i = 0; fits && i < prefix.size(); i++) fits = tolower(static_cast<unsigned char>(name[i])) == tolower(static_cast<unsigned char>(prefix[i]));
            if (!fits) return true;
            if (names.size() >= 24) {
                more = true;
                return false;
            }
            names.push_back(name + (f.isDirectory() ? "/" : ""));
            return true;
        });
        if (w.cut) more = true;
    });
    std::sort(names.begin(), names.end());
    return names;
}

static int shellCount(const std::string& pattern, bool& more) { return static_cast<int>(expandGlob(pattern, more).size()); }

static void serialCommands() {
    if (upload.active()) return readUploadBytes();  // raw file bytes, not commands
    // A line ends at LF, CR or CR LF: most terminals send a bare CR for Enter.
    static std::string line;
    static bool afterCr = false;
    while (usb::available() && !upload.active()) {  // once `sd put` has started, what follows is the file
        char c = usb::read();
        bool lfOfCrLf = c == '\n' && afterCr;
        afterCr = c == '\r';
        if (lfOfCrLf) continue;
        if (c != '\r' && c != '\n') {
            line += c;
            continue;
        }
        runCommand(line, true);
        line = "";
    }
}

static void remoteCommands() {
    for (std::string remote; debugConsole->takeCommand(remote);) {
        // So the transcript reads the same on both ends; a secret stays out of it. Some lines with one
        // run from here (wifi add, mesh login, mesh channel add), so the mask matters: the backlog
        // goes to later clients.
        console.printf("> %s\n", roro::debug::withoutSecret(remote).c_str());
        runCommand(remote.c_str());
    }
    debugResumeStep();
    for (std::string alert; debugConsole->takeAlert(alert);)
        bus.publish(Event::notification(alert.c_str(), NotificationLevel::Warning, NotificationSource::Settings));
}

// After a minute up, the crash streak is over (SafeMode counts starts that crash in a row).
static void noteStableOnce(uint32_t now) {
    static bool noted = false;
    if (noted || now < SafeMode::kStableAfterMs) return;
    noted = true;
    crash_report::noteStable(nvs);
}

// A Firmware Update takes the screen while it arrives (true then), and the device restarts into it once it's
// installed and nobody is typing, or after UpdateService::kTypingGraceMs all the same: don't pull the rug out
// from under someone typing. Both loops, Safe Mode's and the normal one.
static bool updateTakeover(uint32_t now, bool typing) {
    static int shownPercent = -1;
    static uint32_t installedAt = 0;
    switch (update->phase()) {
        case UpdateService::Phase::Receiving:
            if (update->percent() != shownPercent) {
                shownPercent = update->percent();
                screen.renderUpdate("Firmware update", "Receiving " + update->incomingVersion(), shownPercent);
            }
            return true;
        case UpdateService::Phase::Installed:
            if (!installedAt) installedAt = now;
            if (!typing || now - installedAt >= UpdateService::kTypingGraceMs) {
                screen.renderUpdate("Restarting", "into " + update->incomingVersion(), -1);
                delayMs(800);
                sys::restart();
            }
            return false;
        default:
            shownPercent = -1;
            return false;
    }
}

static void loopSafeMode() {
    uint32_t now = nowMs();
    serialCommands();
    remoteCommands();
    tasksStep();
    helpStep();
    services.tick(now);
    bus.dispatch();
    noteStableOnce(now);
    static uint32_t lastDraw = 0;
    if (!updateTakeover(now, false) && (now - lastDraw > 2000 || !lastDraw)) {  // nobody types in Safe Mode
        lastDraw = now;
        bool up = wifi->state() == WifiController::State::Connected;
        screen.renderUpdate("Safe Mode", up ? "Updates: " + wifi->ip() + ":3232" : "Waiting for Wi-Fi", -1);
    }
    delayMs(10);
}

// How long the main loop rests after a pass (issue #40). Spinning, it made 50,000 passes a
// second and kept core 1 100 % busy for nothing: keys are buffered by the keyboard controller,
// the consoles and the radio have their own tasks, and no Service asks for a tick more often than
// every 50 ms. Shorter with the screen on, so a key or a redraw never waits long.
constexpr uint32_t kLoopRestScreenOnMs = 5;
constexpr uint32_t kLoopRestScreenOffMs = 20;
static void loopPass();

void loop() {
    loopPasses++;
    if (storageService) storageService->newPass();  // the pass's budget for waiting on the card
    if (safeMode) {
        loopSafeMode();
        delayMs(kLoopRestScreenOnMs);
        return;
    }
    loopPass();
    if (loopSpin) return;
    if (upload.active()) return;  // a serial file transfer: every byte is read promptly
    delayMs(power->screen() == ScreenState::Off ? kLoopRestScreenOffMs : kLoopRestScreenOnMs);
}

static void loopPass() {
#ifdef RORO_TEST_CRASH
    // Test builds only (never in a release): crash during Probation to exercise Rollback.
    if (nowMs() > 5000) abort();
#endif
    static StatusInfo lastStatus;
    static uint32_t lastLog = 0;
    uint32_t now = nowMs();
    // Nothing transmits until the region is confirmed, and only EU868's mesh setting exists (M5).
    if (radioService) radioService->allowTransmit(settings.canTransmit());

    serialCommands();
    remoteCommands();
    shellCommands();
    tasksStep();
    helpStep();
    screenshotStep();
    ipTrialStep();
    if (noiseTest) noiseTest->step(now);
    noteStableOnce(now);
    updateStep();
    fileOpsStep();
    fileQueueStep();
    uploadStep();
    printListingWhenReady();
    cardputer::update();
    if (cardputer::keyboard().isChange()) {
        lastKeyMs = now;
        keyMapper.setTextEntry(apps->foreground().textEntryActive());
        RawKeys raw = readKeys();
        auto events = keyMapper.update(raw);  // always, so held keys are tracked
        // The screen off, the Volume keys act and leave it dark, as in a pocket: Fn alone waits for the key
        // pressed with it. Any other key only wakes the screen.
        bool pocket = power->screen() == ScreenState::Off &&
                      (events.empty() ? raw.fn : std::all_of(events.begin(), events.end(), pocketKey));
        // Fn+n wakes the screen and opens the Notifications: what woke it is worth a look.
        bool opens = !events.empty() && std::all_of(events.begin(), events.end(), [](const KeyEvent& e) { return e.key == Key::Notifications; });
        bool swallow = !pocket && cardputer::keyboard().isPressed() && power->onKey(now) && !opens;  // only woke the screen
        if (!swallow)
            for (auto& e : events) handleKey(e);
    }

    // Issue #20: the GNSS receiver costs the LoRa radio 8 dB while it runs. If the user chose so,
    // it waits in standby while the radio listens or sweeps; never while a Track is recording.
    gnssService->holdForLora(lora::gnssHoldsForLora(settings.getBool(Setting::GnssQuietForLora), gnssService->tracking(),
                                                    radioService->listening() || radioService->sweeping()));
    services.tick(now);
    bus.dispatch();
    notifier->update(now);
    statusLed->update(now);
    apps->update(now);
    // An App in use with no key pressed (a Game being played): the screen stays lit, and it is
    // not the quiet moment an update waits for.
    static uint32_t keptOnMs = 0;
    if (apps->foreground().keepsScreenOn() && now - keptOnMs >= 1000) {
        keptOnMs = now;
        lastKeyMs = now;
        power->onKey(now);
    }
    autoUpdateStep(now);
    pinStep();

    if (now - lastLog > 10000) {
        lastLog = now;
        console.printf("status: heap %u min %u\n", (unsigned)sys::freeHeap(), (unsigned)sys::minFreeHeap());
    }

    // Firmware Update: its progress takes over the screen, then the device restarts when it's safe.
    static bool redrawAfterUpdate = false;
    if (updateTakeover(now, apps->foreground().textEntryActive())) {
        redrawAfterUpdate = true;
        return;
    }

    if (volumeShownUntil && static_cast<int32_t>(now - volumeShownUntil) >= 0) {
        volumeShownUntil = 0;
        autoRedraw = true;
    }
    if (power->screen() == ScreenState::Off) return;
    StatusInfo status = currentStatus();
    const Toast* toast = notifier->toasts().current(now);
    bool toastChanged = notifier->toasts().takeChanged();
    // The theme, when the Settings (or the `theme` command) changed it: every colour is drawn again.
    static int shownTheme = settings.getInt(Setting::Theme) * 2 + settings.getBool(Setting::ThemeLight);
    int wantedTheme = settings.getInt(Setting::Theme) * 2 + settings.getBool(Setting::ThemeLight);
    if (wantedTheme != shownTheme) {
        shownTheme = wantedTheme;
        theme::apply(ui::palette(wantedTheme / 2, wantedTheme % 2));
        screen.invalidate();
        redrawAfterUpdate = true;
    }
    if (apps->takeRedraw() || toastChanged || status != lastStatus || redrawAfterUpdate || autoRedraw) {
        lastStatus = status;
        redrawAfterUpdate = false;
        autoRedraw = false;
        int volumeShown = volumeShownUntil ? settings.getInt(Setting::Volume) : -1;
        if (pinQuestion.open()) {
            char pin[24];  // six digits, leading zeros kept: 012 345 (room for two whole %u, as GCC counts)
            snprintf(pin, sizeof pin, "%03u %03u", (unsigned)(pinShown / 1000 % 1000), (unsigned)(pinShown % 1000));
            Screen::Question question{"Pair with the phone", "Type this PIN on the phone:", &pinQuestion.dialog(), pin};
            screen.render(*apps, status, toast, &question, volumeShown);
        } else if (autoQuestion.open()) {
            Screen::Question question{"Update to " + autoUpdate.tag() + "?",
                                      "It installs in " + std::to_string(autoUpdate.secondsLeft(now)) + " s unless you cancel, and the device restarts.", &autoQuestion.dialog()};
            screen.render(*apps, status, toast, &question, volumeShown);
        } else screen.render(*apps, status, toast, nullptr, volumeShown);
        update->firstFrameDrawn();
    }
}
