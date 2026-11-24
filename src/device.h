#pragma once
// What the firmware is made of: the Services, the Apps and the little state the main loop's parts share.
// main.cpp owns the one Device and hands it to each part (the console's commands, the uploads, the file
// queue, the system's questions), so that each says what it reaches instead of reaching every global
// (the review of 2026-11-24, S9).

#include <cstdint>

#include "app_manager.h"
#include "apps/launcher_app.h"
#include "event_bus.h"
#include "key_mapper.h"
#include "platform/nvs_store.h"
#include "notification_log.h"
#include "service_manager.h"
#include "services/net_tools.h"
#include "settings.h"
#include "ui/screen.h"

namespace roro {

class BatteryService;
class ClockService;
class CompanionService;
class DebugConsole;
class FileOps;
class GeminiApp;
class GeminiService;
class GnssService;
class IrcService;
class LoraCaptureService;
class MeshService;
class NoiseTest;
class Notifier;
class PlayerService;
class PowerService;
class RadioService;
class ReminderService;
class SavedNetworks;
class ScpService;
class ShellApp;
class SshApp;
class SshService;
class StatusLed;
class StorageService;
class UpdateService;
class VpnService;
class WebShare;
class WifiService;

// In the order the globals had in main.cpp, so that what is built before setup() is built in the same order.
struct Device {
    EventBus bus;
    NvsStore nvs;
    Settings settings{nvs, bus};
    ServiceManager services;
    KeyMapper keyMapper;
    Screen screen;

    // Constructed in setup(), after the hardware and Settings are ready. In Safe Mode only some are
    // (setupSafeMode()): the others stay null.
    BatteryService* battery = nullptr;
    StorageService* storageService = nullptr;
    FileOps* fileOps = nullptr;
    WebShare* webShare = nullptr;
    uint32_t lastKeyMs = 0;          // the last key pressed, for the quiet moment an update waits for
    bool autoRedraw = false;         // what is drawn over the App changed: the next pass draws again
    uint32_t volumeShownUntil = 0;   // the Volume bar is over the screen until then; 0: it isn't
    PowerService* power = nullptr;
    ClockService* clockService = nullptr;
    GnssService* gnssService = nullptr;
    RadioService* radioService = nullptr;
    LoraCaptureService* loraCapture = nullptr;
    MeshService* meshService = nullptr;
    CompanionService* companionService = nullptr;  // the MeshCore app over Bluetooth (M6)
    NoiseTest* noiseTest = nullptr;
    PlayerService* player = nullptr;  // not in Safe Mode
    GeminiService* geminiService = nullptr;
    GeminiApp* geminiApp = nullptr;
    SavedNetworks* savedNetworks = nullptr;
    WifiService* wifi = nullptr;
    IrcService* irc = nullptr;
    UpdateService* update = nullptr;
    DebugConsole* debugConsole = nullptr;
    VpnService* vpnService = nullptr;  // not in Safe Mode
    NetTools netTools;                 // ping, nslookup and the rest (issue #90)
    SshService* sshService = nullptr;  // not in Safe Mode (issue #2)
    SshApp* sshApp = nullptr;
    ShellApp* shellApp = nullptr;
    ScpService* scpService = nullptr;  // not in Safe Mode
    Notifier* notifier = nullptr;
    ReminderService* reminderService = nullptr;
    NotificationLog notificationLog;  // this session's Notifications, for the Notifications App
    StatusLed* statusLed = nullptr;
    LauncherApp launcher;
    AppManager* apps = nullptr;
    bool safeMode = false;  // see SafeMode: only what it takes to be fixed over the air

    uint32_t loopPasses = 0;  // counted in loop(), for `tasks` (issue #40)
    bool loopSpin = false;    // `loop spin on`: no rest between passes, to compare load and radio noise
};

}  // namespace roro
