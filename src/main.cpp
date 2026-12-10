// roro9stack firmware entry point: wires Services, Apps and the UI loop together. Start-up and the main
// loop are here; the console's commands, the uploads over USB, the file queue and the system's questions
// are parts of their own, each handed the Device.
#include "platform/cardputer.h"
#include "volume.h"


#include <algorithm>
#include <functional>
#include <memory>
#include <optional>
#include <esp_system.h>

#include "app_manager.h"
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
#include "console_commands.h"
#include "device.h"
#include "file_queue.h"
#include "in_use.h"
#include "event_bus.h"
#include "file_receiver.h"
#include "key_mapper.h"
#include "platform/audio.h"
#include "platform/console.h"
#include "platform/startup.h"
#include "platform/usb_serial.h"
#include "platform/crash_report.h"
#include "platform/nvs_store.h"
#include "platform/system_info.h"
#include "service_manager.h"
#include "platform/identity.h"
#include "file_names.h"
#include "services/battery_service.h"
#include "services/irc_service.h"
#include "services/clock_service.h"
#include "services/debug_console.h"
#include "services/file_ops.h"
#include "services/gemini_service.h"
#include "services/gnss_service.h"
#include "services/power_service.h"
#include "services/lora_capture_service.h"
#include "services/noise_test.h"
#include "platform/memory_holders.h"
#include "region_plan.h"
#include "services/radio_service.h"
#include "services/mesh_service.h"
#include "services/companion_service.h"
#include "apps/mesh_app.h"
#include "apps/repeater_admin_app.h"
#include "platform/sodium_random.h"
#include "services/player_service.h"
#include "services/storage_service.h"
#include "services/update_service.h"
#include "services/wifi_service.h"
#include "safe_mode.h"
#include "settings.h"
#include "system_dialogs.h"
#include "ui/icons.h"
#include "ui/notifier.h"
#include "ui/screen.h"
#include "uploads.h"
#include "version.h"
#include "platform/clock.h"
#include "platform/sys.h"

using namespace roro;

// The one Device, and the parts handed it. Static, as the globals they replace were: built before setup(),
// in this order, and never torn down.
static Device device;
static Uploads uploads(device);
static FileQueue fileQueue(device);
static SystemDialogs dialogs(device, uploads);
static void pressKey(const KeyEvent& e);
static ConsoleCommands commands(device, uploads, fileQueue, dialogs, pressKey);

constexpr uint32_t kVolumeShownMs = 1500;  // how long the Volume bar stays over the screen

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
    if (device.apps->foregroundTitle()) s.title = device.apps->foregroundTitle();
    if (device.battery->estimator().hasReading()) s.batteryPercent = device.battery->estimator().percent();
    s.clock = device.clockService->displayTime();
    auto storageState = device.storageService->state();
    s.sdPresent = storageState.present;
    s.sdLevel = storageState.level;
    s.compose = device.keyMapper.pendingCompose();
    s.unread = device.irc->totalUnread();
    if (device.gnssService && device.gnssService->on()) {
        const auto& g = device.gnssService->state();
        bool fresh = device.gnssService->receiving(nowMs());
        s.gnss = !fresh || g.fix == gnss::FixType::None ? StatusInfo::Gnss::Searching
                 : g.fix == gnss::FixType::TwoD        ? StatusInfo::Gnss::TwoD
                                                       : StatusInfo::Gnss::ThreeD;
        s.gnssSatellites = g.satellitesUsed;
        s.tracking = device.gnssService->tracking();
    }
    if (device.radioService && device.radioService->sweeping()) s.radio = StatusInfo::Radio::Sweep;
    else if (device.radioService && device.radioService->listening()) {
        uint32_t last = device.radioService->lastPacketMs();
        s.radio = status::packetFlash(last, nowMs()) ? StatusInfo::Radio::Packet : StatusInfo::Radio::Listening;
    }
    s.capturing = device.loraCapture && device.loraCapture->capturing();
    s.meshUnread = device.meshService && device.meshService->totalUnread() > 0;
    s.muted = device.settings.getInt(Setting::Volume) == 0;
    if (device.player && device.player->active()) s.player = device.player->playing() ? StatusInfo::Player::Playing : StatusInfo::Player::Paused;
    s.notifications = device.notificationLog.unseen();
    if (device.vpnService && device.vpnService->wanted())
        s.vpn = device.vpnService->state() == VpnService::State::Up ? StatusInfo::Vpn::Up : StatusInfo::Vpn::Trying;
    s.ssh = device.sshService && device.sshService->active();
    if (device.companionService && device.companionService->on()) s.ble = device.companionService->connected() ? StatusInfo::Ble::Connected : StatusInfo::Ble::On;
    s.debug = !device.debugConsole->on() ? StatusInfo::Debug::Off : device.debugConsole->clientConnected() ? StatusInfo::Debug::Client : StatusInfo::Debug::On;
    using WifiState = WifiController::State;
    switch (device.wifi->state()) {
        case WifiState::Connected: {
            s.wifi = StatusInfo::Wifi::Connected;
            int rssi = device.wifi->rssi();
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
    if (!device.irc) return false;
    auto s = device.irc->status();
    return s == IrcService::Status::Connecting || s == IrcService::Status::Registering || s == IrcService::Status::Online;
}
// What holds much memory now (memory::Holder), for what a refusal advises (memory::advice).
static uint16_t memoryHolders() {
    uint16_t h = 0;
    if (device.companionService && device.companionService->on()) h |= memory::Bluetooth;
    if (device.sshService && device.sshService->state() != SshService::State::Idle && device.sshService->state() != SshService::State::Ended)
        h |= memory::Ssh;
    if (device.scpService && device.scpService->busy()) h |= memory::Scp;
    if (ircConnected()) h |= memory::Irc;
    if ((device.geminiService && device.geminiService->busy()) || (device.geminiApp && device.geminiApp->pageBytes() >= 4096)) h |= memory::Gemini;
    if (device.radioService && device.radioService->listening() && device.radioService->ringSize() == lora::kScannerRing) h |= memory::Scanner;
    if (device.meshService && device.meshService->running()) h |= memory::Mesh;
    if (device.player && device.player->active()) h |= memory::Player;
    return h;
}

// What the firmware is writing right now: the Storage App and the console leave those alone (Q130).
// The files being written (lib/files/src/in_use.h): each writer holds its own (a Track, a Capture, a file
// arriving, a note open in the editor); IRC's Logs of the day come and go, so they're a rule, given at start.
static std::vector<std::string> filesInUse(const std::string& path, bool folder) { return files::inUse().under(path, folder); }

static std::vector<std::string> ircLogsInUse(const std::string& path, bool folder) {
    std::vector<std::string> open;
    if (device.irc->running() && path != "/irc" && files::isInside(path, "/irc")) {
        // Today's Logs, and any folder that may hold one: the IRC Service appends whenever a line comes.
        std::string date = device.clockService->localDate();
        std::string today = (date.empty() ? "undated" : date) + ".log";
        if (folder) open.push_back(files::joinPath(path, today));
        else if (files::baseName(path) == today) open.push_back(path);
    }
    return open;
}

void setup() {
    device.nvs.begin();
    UpdateService::bootGuard(device.nvs);  // first: before anything that could crash on new firmware
    int crashes = crash_report::noteBoot(device.nvs);
    device.safeMode = SafeMode::active(crashes);

    auto cfg = M5.config();
    cardputer::begin(cfg);
    M5.Display.setRotation(0);  // landscape, keyboard below: 0 since M5GFX 0.3.0 (it was 1)
    // Receive: sd put sends 1 chunk at a time. Send: the console skips the port when it's full, room for a
    // burst like `tasks`.
    usb::begin(2 * FileReceiver::kChunk, 1024);

    device.settings.load();
    // The Region the radio works in, from now until the next start: before the Radio Service is made, which
    // tunes to the mesh's settings (region_plan.h). An unknown one can't be stored (Settings), so this holds.
    lora::selectRegion(device.settings.getString(Setting::Region));
    audio::begin(device.settings.getInt(Setting::Volume));  // before any sound
    // Before anything uses libsodium: it has no random source of its own here. One that failed to start
    // would sign all the same, so it is a crash: the crash report says why, and three in a row bring
    // Safe Mode, which doesn't use it.
    if (!initSodium() && !device.safeMode) esp_system_abort("libsodium failed to start");
    theme::apply(ui::palette(device.settings.getInt(Setting::Theme), device.settings.getBool(Setting::ThemeLight)));
    if (device.safeMode) return setupSafeMode(crashes);

    device.battery = new BatteryService(device.bus);
    device.storageService = new StorageService(device.bus);
    device.power = new PowerService(device.settings);
    device.clockService = new ClockService(device.settings, device.bus);
    device.geminiService = new GeminiService(device.nvs, *device.storageService, *device.clockService, device.bus);
    device.gnssService = new GnssService(device.settings, *device.clockService, *device.storageService, device.bus);
    device.radioService = new RadioService();
    device.radioService->clockKnown = []() { return device.clockService->model().isSet(); };  // Q308: nothing transmits without the time
    device.savedNetworks = new SavedNetworks(device.nvs);
    device.savedNetworks->load();
    device.wifi = new WifiService(device.settings, *device.savedNetworks, *device.clockService);
    device.update = new UpdateService(device.nvs, *device.wifi, *device.savedNetworks, *device.storageService, device.bus, device.settings);
    device.fileOps = new FileOps(*device.storageService, filesInUse);
    device.update->enableDailyCheck();
    device.update->holdMemory = [](bool hold) { device.irc->holdForUpdate(hold); };  // see UpdateService::holdMemory
    device.update->ircConnected = ircConnected;  // see UpdateService::ircConnected
    memory::holdersNow = memoryHolders;  // what refusals name (memory_room.h)
    device.irc = new IrcService(device.nvs, "roro_" + identity::defaultShortName(), *device.wifi, *device.storageService, *device.clockService, device.bus);
    files::inUse().addRule(ircLogsInUse);
    device.statusLed = new StatusLed(*device.power);
    device.notifier = new Notifier(device.bus, device.settings, *device.statusLed);
    device.bus.subscribe(EventType::Notification, [](const Event& e) {
        device.notificationLog.add(e.text, static_cast<NotificationLevel>(e.a), static_cast<NotificationSource>(e.b), nowMs());
    });
    device.bus.subscribe(EventType::SettingChanged, [](const Event& e) {
        if (e.a == static_cast<int32_t>(Setting::Volume)) audio::setVolume(device.settings.getInt(Setting::Volume));
    });
    device.notifier->onShow = [](uint32_t now, uint32_t until) { device.power->onNotification(now, until); };
    device.services.add(*device.power);
    device.services.add(*device.clockService);
    device.services.add(*device.battery);
    device.services.add(*device.gnssService);
    device.services.add(*device.radioService);
    device.loraCapture = new LoraCaptureService(*device.radioService, *device.storageService, *device.clockService, device.bus);
    device.noiseTest = new NoiseTest(*device.radioService);
    device.services.add(*device.loraCapture);
    device.meshService = new MeshService(*device.radioService, *device.storageService, *device.clockService, device.settings, device.bus, *device.gnssService, *device.battery);
    device.services.add(*device.meshService);
    // Before Wi-Fi and the rest take memory: Bluetooth asks for one 30 KB block when it starts (ADR 0012).
    device.companionService = new CompanionService(*device.meshService, *device.clockService, *device.battery, *device.storageService, *device.gnssService, device.settings, device.nvs);
    device.services.add(*device.companionService);
    device.services.add(*device.storageService);
    device.player = new PlayerService(*device.storageService, device.nvs, device.bus);
    device.services.add(*device.player);
    device.services.add(*device.wifi);
    device.services.add(*device.irc);
    device.services.add(*device.update);
    device.debugConsole = new DebugConsole(*device.wifi, *device.storageService, device.settings);
    device.services.add(*device.debugConsole);
    device.vpnService = new VpnService(device.settings, *device.wifi, *device.clockService, device.bus);
    device.services.add(*device.vpnService);

    device.apps = new AppManager(device.launcher);
    device.launcher.setManager(*device.apps);
    device.launcher.setSettings(device.settings);
    device.sshService = new SshService(device.settings);
    device.sshService->ircConnected = ircConnected;  // SSH and SCP leave IRC's next record room (tls_room.h)
    device.sshApp = new SshApp(*device.sshService, device.settings, *device.storageService);
    device.scpService = new ScpService(device.settings, *device.storageService, *device.fileOps);
    device.scpService->ircConnected = ircConnected;
    device.shellApp = new ShellApp(std::bind_front(&ConsoleCommands::shellRun, &commands), std::bind_front(&ConsoleCommands::shellProbe, &commands),
                                   std::bind_front(&ConsoleCommands::shellList, &commands), std::bind_front(&ConsoleCommands::shellCount, &commands),
                                   debug::kCommandHelp, *device.apps);
    device.shellApp->asking = [] { return device.scpService->asking(); };
    device.shellApp->answer = [](const std::string& password) { device.scpService->answer(password); };
    device.shellApp->abort = [] { device.scpService->cancel(); };
    // Leaving the foreground App makes it save: a note being typed, when the device is powered off.
    device.power->beforePowerOff = []() { device.apps->home(); };
    device.netTools.ntpServer = []() { return device.settings.getString(Setting::Ntp1); };
    // A long note being rewritten (issue #47): the editor waits for the card, so it draws from there.
    NoteEditor::onProgress = [](const std::string& name, int percent) { device.screen.renderUpdate("Saving", name, percent); };
    // The Launcher's folders, and in each the App used most first (docs/milestones/U2.md, Q345, Q355, Q362, Q363).
    device.apps->registerFolder({"radio", "Radio", icons::folder_radio});
    device.apps->registerFolder({"network", "Network", icons::folder_network});
    device.apps->registerFolder({"local", "Local", icons::folder_local});
    device.apps->registerFolder({"system", "System", icons::folder_system});
    // Repeater Admin (M7 step 2, Q467): in the launcher, and from a repeater in the Mesh App.
    auto* repeaterAdmin = new RepeaterAdminApp(*device.meshService);
    AppManager* apps = device.apps;
    device.apps->registerApp({"mesh", "Mesh", false, new MeshApp(*device.meshService, device.settings, *device.clockService, *device.gnssService,
                                                                 [repeaterAdmin, apps](const meshcore::PublicKey& key) {
                                                                     repeaterAdmin->administer(key);
                                                                     apps->open("repeater-admin");
                                                                 }), icons::mesh, "radio"});
    device.apps->registerApp({"repeater-admin", "Repeater Admin", false, repeaterAdmin, icons::repeater_admin, "radio"});
    device.apps->registerApp({"lora", "LoRa Scanner", false, new LoraScannerApp(*device.radioService, *device.loraCapture, device.settings, *device.clockService), icons::lora, "radio"});
    device.apps->registerApp({"gnss", "GNSS", false, new GnssApp(*device.gnssService, device.settings, *device.storageService), icons::gnss, "radio"});
    device.apps->registerApp({"irc", "IRC", false, new IrcApp(*device.irc, *device.clockService, device.bus), icons::irc, "network"});
    device.apps->registerApp({"ssh", "SSH", false, device.sshApp, icons::ssh, "network"});
    device.geminiApp = new GeminiApp(*device.geminiService);
    device.apps->registerApp({"gemini", "Gemini", false, device.geminiApp, icons::gemini, "network"});
    device.apps->registerApp({"wifi-tools", "Wi-Fi Tools", false, new WifiToolsApp(*device.wifi, *device.storageService, *device.clockService), icons::wifi_tools, "network"});
    auto* notesApp = new NotesApp(*device.fileOps, *device.storageService, *device.clockService, *device.power);
    notesApp->openGemini = [](const std::string& url) {
        device.geminiApp->openUrl(url);
        device.apps->open("gemini");
    };
    device.apps->registerApp({"notes", "Notes", false, notesApp, icons::notes, "local"});
    device.apps->registerApp({"todo", "ToDo", false, new TodoApp(*device.storageService, *device.clockService, *device.power), icons::todo, "local"});
    device.reminderService = new ReminderService(*device.storageService, *device.clockService, device.bus);
    device.services.add(*device.reminderService);
    device.apps->registerApp({"reminders", "Reminders", false, new RemindersApp(*device.reminderService, *device.storageService), icons::reminders, "local"});
    auto* storageApp = new StorageApp(*device.fileOps, *device.storageService, *device.clockService, *device.update, *device.power, device.bus, *(device.webShare = new WebShare(*device.storageService, *device.fileOps, *device.wifi)));
    device.apps->registerApp({"storage", "Storage", false, storageApp, icons::storage, "local"});
    auto* playerApp = new PlayerApp(*device.player, *device.storageService);
    device.apps->registerApp({"player", "Player", false, playerApp, icons::player, "local"});
    storageApp->setOpenGemini(notesApp->openGemini);
    storageApp->openSound = [playerApp](const std::string& path) {
        std::string why = playerApp->openFile(path);
        if (why.empty()) device.apps->open("player");
        return why;
    };
    device.apps->registerApp({"games", "Games", false, new GamesApp(device.keyMapper, device.settings, device.nvs), icons::games, "local"});
    device.apps->registerApp({"led", "LED", false, new LedApp(*device.statusLed, device.nvs, device.bus), icons::led, "local"});
    device.apps->registerApp({"settings", "Settings", false,
                              new SettingsApp({device.settings, device.bus, *device.apps, *device.battery, *device.storageService, *device.clockService, *device.wifi, *device.savedNetworks, *device.update, *device.vpnService, *device.companionService}), icons::settings, "system"});
    device.apps->registerApp({"system", "System", false,
                              new SystemApp(*device.wifi, *device.battery, *device.storageService, *device.radioService, *device.gnssService, device.nvs), icons::system, "system"});
    device.apps->registerApp({"shell", "Shell", false, device.shellApp, icons::shell, "system"});
    auto* notificationsApp = new NotificationsApp(device.notificationLog, *device.clockService);
    notificationsApp->openApp = [](const char* id) { device.apps->open(id); };
    device.apps->registerApp({"notifications", "Notifications", false, notificationsApp, icons::notifications, "system"});
    device.apps->registerApp({"demo", "Widget demo", true, new DemoApp(device.bus)});
    device.apps->registerApp({"setup", "Setup", true, new SetupApp(device.settings, *device.apps)});

    device.bus.subscribe(EventType::Notification, [](const Event& e) { console.printf("notification: %s\n", e.text); });

    if (!device.screen.begin()) console.println("frame buffer allocation failed");
    device.debugConsole->setFrame(device.screen.canvas());  // for `screenshot`
    device.services.startAll(nowMs());
    device.apps->begin();
    if (!device.settings.getBool(Setting::SetupDone)) device.apps->openModal("setup");
    // No screen names its keys any more (issue #69): Setup teaches the help key to a new device, and
    // one that was set up before this firmware is told once, here.
    if (!device.settings.getBool(Setting::HelpTold)) {
        if (device.settings.getBool(Setting::SetupDone))
            device.bus.publish(Event::notification("Fn+h: the keys of any screen", NotificationLevel::Info, NotificationSource::None));
        device.settings.setBool(Setting::HelpTold, true);
    }
    console.printf("%s %s ready, free heap %u, last start: %s\n", kProductName, versionString(), (unsigned)sys::freeHeap(),
                   system_info::resetReason());
    if (system_info::resetWasCrash()) {
        crash_report::print(console, device.nvs);
        device.bus.publish(Event::notification(crash_report::headline().c_str(), NotificationLevel::Warning, NotificationSource::None));
    }
    // A main loop stuck for 5 s panics (and leaves a core dump) instead of hanging forever: the task
    // watchdog only watches the idle task on core 0 by itself, and the loop runs on core 1.
    enableLoopWatchdog();
}

// Safe Mode: Wi-Fi, the clock, Firmware Updates and (if it's switched on) the Debug Console. No Apps,
// no IRC, no SD card: whatever crashed three times in a row is most likely among them.
static void setupSafeMode(int crashes) {
    device.clockService = new ClockService(device.settings, device.bus);
    device.savedNetworks = new SavedNetworks(device.nvs);
    device.savedNetworks->load();
    device.wifi = new WifiService(device.settings, *device.savedNetworks, *device.clockService);
    device.storageService = new StorageService(device.bus);  // never started: no card access
    device.update = new UpdateService(device.nvs, *device.wifi, *device.savedNetworks, *device.storageService, device.bus, device.settings);
    device.services.add(*device.clockService);
    device.services.add(*device.wifi);
    device.services.add(*device.update);
    device.debugConsole = new DebugConsole(*device.wifi, *device.storageService, device.settings);
    device.services.add(*device.debugConsole);
    device.bus.subscribe(EventType::Notification, [](const Event& e) { console.printf("notification: %s\n", e.text); });
    device.screen.begin();
    device.debugConsole->setFrame(device.screen.canvas());
    device.services.startAll(nowMs());
    console.printf("%s %s in SAFE MODE: %d crash restarts in a row. Only Wi-Fi and Firmware Updates run.\n",
                   kProductName, versionString(), crashes);
    crash_report::print(console, device.nvs);
    enableLoopWatchdog();
}

// Fn+p (issue #83): the screen as it is, dialog, help panel or Toast included. Not the page that
// shows the Debug Console's token: a picture of it is a copy of the token in a file.
static void screenshotKey() {
    const char* why = nullptr;
    if (device.apps->foreground().showsSecret()) why = "No screenshot here: it shows the token";
    else if (!device.storageService || !device.storageService->state().present) why = "No SD card for the screenshot";
    if (why) {
        device.bus.publish(Event::notification(why, NotificationLevel::Warning, NotificationSource::None));
        return;
    }
    commands.screenshotNow(Console::Origin::System);
}

// Fn+- and Fn+= on any screen: the Volume a step down or up, shown for a moment and heard as a click
// at the new level. The screen off, it stays off: the bar isn't drawn, the click still says how loud.
static void volumeKey(int direction) {
    device.settings.setInt(Setting::Volume, sound::stepped(device.settings.getInt(Setting::Volume), direction));
    audio::setVolume(device.settings.getInt(Setting::Volume));  // now, not when the event is dispatched: the click follows
    audio::click();
    device.volumeShownUntil = nowMs() + kVolumeShownMs;
    if (!device.volumeShownUntil) device.volumeShownUntil = 1;
    device.autoRedraw = true;
}

static bool pocketKey(const KeyEvent& e) { return e.key == Key::VolumeDown || e.key == Key::VolumeUp || e.key == Key::PlayPause; }

// Every key goes through here, from the keyboard or from a console's `key`.
static void handleKey(const KeyEvent& e) {
    if (e.key == Key::Screenshot) return screenshotKey();
    if (e.key == Key::PlayPause) return device.player ? device.player->togglePause() : void();
    if (pocketKey(e)) return volumeKey(e.key == Key::VolumeUp ? 1 : -1);
    if (dialogs.onKey(e)) return;  // a question takes every key until it is answered
    if (e.key == Key::Notifications) return (void)device.apps->visit("notifications");  // or back where it was opened
    device.apps->handleKey(e);
}

// A console's `key`: as if pressed on the keyboard.
static void pressKey(const KeyEvent& ev) {
    if (pocketKey(ev) && device.power->screen() == ScreenState::Off) return handleKey(ev);  // as on the keyboard: it stays dark
    if (!device.power->onKey(nowMs()) || ev.key == Key::Notifications) handleKey(ev);  // Fn+n wakes the screen and opens
}

// After a minute up, the crash streak is over (SafeMode counts starts that crash in a row).
static void noteStableOnce(uint32_t now) {
    static bool noted = false;
    if (noted || now < SafeMode::kStableAfterMs) return;
    noted = true;
    crash_report::noteStable(device.nvs);
}

// A Firmware Update takes the screen while it arrives (true then), and the device restarts into it once it's
// installed and nobody is typing, or after UpdateService::kTypingGraceMs all the same: don't pull the rug out
// from under someone typing. Both loops, Safe Mode's and the normal one.
static bool updateTakeover(uint32_t now, bool typing) {
    static int shownPercent = -1;
    static uint32_t installedAt = 0;
    switch (device.update->phase()) {
        case UpdateService::Phase::Receiving:
            if (device.update->percent() != shownPercent) {
                shownPercent = device.update->percent();
                device.screen.renderUpdate("Firmware update", "Receiving " + device.update->incomingVersion(), shownPercent);
            }
            return true;
        case UpdateService::Phase::Installed:
            if (!installedAt) installedAt = now;
            if (!typing || now - installedAt >= UpdateService::kTypingGraceMs) {
                device.screen.renderUpdate("Restarting", "into " + device.update->incomingVersion(), -1);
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
    commands.serialCommands();
    commands.remoteCommands();
    commands.tasksStep();
    commands.helpStep();
    device.services.tick(now);
    device.bus.dispatch();
    noteStableOnce(now);
    static uint32_t lastDraw = 0;
    if (!updateTakeover(now, false) && (now - lastDraw > 2000 || !lastDraw)) {  // nobody types in Safe Mode
        lastDraw = now;
        bool up = device.wifi->state() == WifiController::State::Connected;
        device.screen.renderUpdate("Safe Mode", up ? "Updates: " + device.wifi->ip() + ":3232" : "Waiting for Wi-Fi", -1);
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
    device.loopPasses++;
    if (device.storageService) device.storageService->newPass();  // the pass's budget for waiting on the card
    if (device.safeMode) {
        loopSafeMode();
        delayMs(kLoopRestScreenOnMs);
        return;
    }
    loopPass();
    if (device.loopSpin) return;
    if (uploads.active()) return;  // a serial file transfer: every byte is read promptly
    delayMs(device.power->screen() == ScreenState::Off ? kLoopRestScreenOffMs : kLoopRestScreenOnMs);
}

static void loopPass() {
#ifdef RORO_TEST_CRASH
    // Test builds only (never in a release): crash during Probation to exercise Rollback.
    if (nowMs() > 5000) abort();
#endif
    static StatusInfo lastStatus;
    static uint32_t lastLog = 0;
    uint32_t now = nowMs();
    // Nothing transmits until the region is confirmed and is the one the radio started in (M5, region_plan.h).
    if (device.radioService) device.radioService->allowTransmit(device.settings.canTransmit());

    commands.serialCommands();
    commands.remoteCommands();
    commands.shellCommands();
    commands.tasksStep();
    commands.helpStep();
    commands.screenshotStep();
    commands.ipTrialStep();
    if (device.noiseTest) device.noiseTest->step(now);
    noteStableOnce(now);
    commands.updateStep();
    fileQueue.opsStep();
    fileQueue.queueStep();
    uploads.step();
    commands.printListingWhenReady();
    cardputer::update();
    if (cardputer::keyboard().isChange()) {
        device.lastKeyMs = now;
        device.keyMapper.setTextEntry(device.apps->foreground().textEntryActive());
        RawKeys raw = readKeys();
        auto events = device.keyMapper.update(raw);  // always, so held keys are tracked
        // The screen off, the Volume keys act and leave it dark, as in a pocket: Fn alone waits for the key
        // pressed with it. Any other key only wakes the screen.
        bool pocket = device.power->screen() == ScreenState::Off &&
                      (events.empty() ? raw.fn : std::all_of(events.begin(), events.end(), pocketKey));
        // Fn+n wakes the screen and opens the Notifications: what woke it is worth a look.
        bool opens = !events.empty() && std::all_of(events.begin(), events.end(), [](const KeyEvent& e) { return e.key == Key::Notifications; });
        bool swallow = !pocket && cardputer::keyboard().isPressed() && device.power->onKey(now) && !opens;  // only woke the screen
        if (!swallow)
            for (auto& e : events) handleKey(e);
    }

    // Issue #20: the GNSS receiver costs the LoRa radio 8 dB while it runs. If the user chose so,
    // it waits in standby while the radio listens or sweeps; never while a Track is recording.
    device.gnssService->holdForLora(lora::gnssHoldsForLora(device.settings.getBool(Setting::GnssQuietForLora), device.gnssService->tracking(),
                                                           device.radioService->listening() || device.radioService->sweeping()));
    device.services.tick(now);
    device.bus.dispatch();
    device.notifier->update(now);
    device.statusLed->update(now);
    device.apps->update(now);
    // An App in use with no key pressed (a Game being played): the screen stays lit, and it is
    // not the quiet moment an update waits for.
    static uint32_t keptOnMs = 0;
    if (device.apps->foreground().keepsScreenOn() && now - keptOnMs >= 1000) {
        keptOnMs = now;
        device.lastKeyMs = now;
        device.power->onKey(now);
    }
    dialogs.autoUpdateStep(now);
    dialogs.pinStep();
    dialogs.resetStep(now);

    if (now - lastLog > 10000) {
        lastLog = now;
        console.printf("status: heap %u min %u\n", (unsigned)sys::freeHeap(), (unsigned)sys::minFreeHeap());
    }

    // Firmware Update: its progress takes over the screen, then the device restarts when it's safe.
    static bool redrawAfterUpdate = false;
    if (updateTakeover(now, device.apps->foreground().textEntryActive())) {
        redrawAfterUpdate = true;
        return;
    }

    if (device.volumeShownUntil && static_cast<int32_t>(now - device.volumeShownUntil) >= 0) {
        device.volumeShownUntil = 0;
        device.autoRedraw = true;
    }
    if (device.power->screen() == ScreenState::Off) return;
    StatusInfo status = currentStatus();
    const Toast* toast = device.notifier->toasts().current(now);
    bool toastChanged = device.notifier->toasts().takeChanged();
    // The theme, when the Settings (or the `theme` command) changed it: every colour is drawn again.
    static int shownTheme = device.settings.getInt(Setting::Theme) * 2 + device.settings.getBool(Setting::ThemeLight);
    int wantedTheme = device.settings.getInt(Setting::Theme) * 2 + device.settings.getBool(Setting::ThemeLight);
    if (wantedTheme != shownTheme) {
        shownTheme = wantedTheme;
        theme::apply(ui::palette(wantedTheme / 2, wantedTheme % 2));
        device.screen.invalidate();
        redrawAfterUpdate = true;
    }
    if (device.apps->takeRedraw() || toastChanged || status != lastStatus || redrawAfterUpdate || device.autoRedraw) {
        lastStatus = status;
        redrawAfterUpdate = false;
        device.autoRedraw = false;
        int volumeShown = device.volumeShownUntil ? device.settings.getInt(Setting::Volume) : -1;
        std::optional<Screen::Question> question = dialogs.question(now);  // the PIN, the phone's reset, or the update's
        device.screen.render(*device.apps, status, toast, question ? &*question : nullptr, volumeShown);
        device.update->firstFrameDrawn();
    }
}
