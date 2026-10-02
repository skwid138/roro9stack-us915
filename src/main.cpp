// roro9stack firmware entry point: wires Services, Apps and the UI loop together.
#include <M5Cardputer.h>
#include <NetworkClientSecure.h>
#include <WiFi.h>

#include "app_manager.h"
#include "apps/demo_app.h"
#include "apps/launcher_app.h"
#include "apps/settings_app.h"
#include "apps/setup_app.h"
#include "event_bus.h"
#include "key_mapper.h"
#include "platform/nvs_store.h"
#include "service_manager.h"
#include "services/battery_service.h"
#include "services/clock_service.h"
#include "services/power_service.h"
#include "services/storage_service.h"
#include "settings.h"
#include "ui/notifier.h"
#include "ui/screen.h"
#include "version.h"

using namespace roro;

static EventBus bus;
static NvsStore nvs;
static Settings settings(nvs, bus);
static ServiceManager services;
static KeyMapper keyMapper;
static Screen screen;

// Constructed in setup(), after the hardware and Settings are ready.
static BatteryService* battery;
static StorageService* storage;
static PowerService* power;
static ClockService* clockService;
static Notifier* notifier;
static LauncherApp launcher;
static AppManager* apps;

static RawKeys readKeys() {
    auto state = M5Cardputer.Keyboard.keysState();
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
    auto storageState = storage->state();
    s.sdPresent = storageState.present;
    s.sdLevel = storageState.level;
    s.compose = keyMapper.pendingCompose();
    return s;
}

void setup() {
    auto cfg = M5.config();
    M5Cardputer.begin(cfg, true);
    M5Cardputer.Display.setRotation(1);
    Serial.begin(115200);

    nvs.begin();
    settings.load();

    battery = new BatteryService(bus);
    storage = new StorageService(bus);
    power = new PowerService(settings);
    clockService = new ClockService(settings, bus);
    notifier = new Notifier(bus, settings);
    notifier->onShow = [](uint32_t now, uint32_t until) { power->onNotification(now, until); };
    services.add(*power);
    services.add(*clockService);
    services.add(*battery);
    services.add(*storage);

    apps = new AppManager(launcher);
    launcher.setManager(*apps);
    apps->registerApp({"settings", "Settings", false,
                       new SettingsApp({settings, bus, *apps, *battery, *storage, *clockService})});
    apps->registerApp({"demo", "Widget demo", true, new DemoApp(bus)});
    apps->registerApp({"setup", "Setup", true, new SetupApp(settings, *apps)});

    bus.subscribe(EventType::Notification, [](const Event& e) { Serial.printf("notification: %s\n", e.text); });

    if (!screen.begin()) Serial.println("frame buffer allocation failed");
    services.startAll(millis());
    apps->begin();
    if (!settings.getBool(Setting::SetupDone)) apps->openModal("setup");
    Serial.printf("%s %s ready, free heap %u\n", kProductName, versionString(), ESP.getFreeHeap());
}

// Dev aid (M1 step 1): heap cost of Wi-Fi and one TLS connection. Credentials come over serial only.
static void memoryProbe(const String& ssid, const String& pass) {
    auto heap = [](const char* stage) {
        Serial.printf("probe %-18s heap %6u  min %6u  largest block %6u\n", stage, ESP.getFreeHeap(),
                      ESP.getMinFreeHeap(), heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));
    };
    heap("before wifi");
    WiFi.mode(WIFI_STA);
    WiFi.begin(ssid.c_str(), pass.c_str());
    uint32_t start = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - start < 20000) delay(100);
    if (WiFi.status() != WL_CONNECTED) {
        Serial.printf("probe wifi failed, status %d\n", WiFi.status());
        heap("wifi failed");
        WiFi.disconnect(true);
        return;
    }
    Serial.printf("probe wifi connected, rssi %d, ip %s\n", WiFi.RSSI(), WiFi.localIP().toString().c_str());
    heap("wifi connected");
    {
        NetworkClientSecure tls;
        tls.setInsecure();  // measurement only; M1 verifies certificates
        if (tls.connect("irc.libera.chat", 6697)) {
            heap("tls connected");
            tls.stop();
        } else {
            Serial.println("probe tls connect failed");
        }
    }
    heap("tls closed");
    WiFi.disconnect(true);
    WiFi.mode(WIFI_OFF);
    heap("wifi off");
}

// Dev aid: serial commands to drive the UI without the keyboard.
static void serialCommands() {
    static String line;
    while (Serial.available()) {
        char c = Serial.read();
        if (c != '\n') {
            line += c;
            continue;
        }
        line.trim();
        if (line == "burst")
            for (int i = 1; i <= 5; i++)
                bus.publish(Event::withText(EventType::Notification, ("Burst " + String(i)).c_str(), 0));
        if (line.startsWith("key ")) {  // key up|down|left|right|select|back|home
            String k = line.substring(4);
            Key key = k == "up" ? Key::Up : k == "down" ? Key::Down : k == "left" ? Key::Left
                    : k == "right" ? Key::Right : k == "back" ? Key::Back : k == "home" ? Key::Home : Key::Select;
            if (!power->onKey(millis())) apps->handleKey(KeyEvent::of(key));
        }
        if (line.startsWith("probe ")) {  // probe <ssid>\t<password>
            int tab = line.indexOf('\t');
            if (tab > 0) memoryProbe(line.substring(6, tab), line.substring(tab + 1));
        }
        if (line == "sound off") settings.setBool(Setting::Sound, false);
        if (line == "sound on") settings.setBool(Setting::Sound, true);
        if (line == "short") {
            settings.setInt(Setting::DimTimeoutS, 5);
            settings.setInt(Setting::OffTimeoutS, 10);
        }
        if (line == "normal") {
            settings.setInt(Setting::OffTimeoutS, 60);
            settings.setInt(Setting::DimTimeoutS, 30);
        }
        line = "";
    }
}

void loop() {
    static StatusInfo lastStatus;
    static uint32_t lastLog = 0;
    uint32_t now = millis();

    serialCommands();
    M5Cardputer.update();
    if (M5Cardputer.Keyboard.isChange()) {
        bool swallow = M5Cardputer.Keyboard.isPressed() && power->onKey(now);  // only woke the screen
        keyMapper.setTextEntry(apps->foreground().textEntryActive());
        auto events = keyMapper.update(readKeys());  // always, so held keys are tracked
        if (!swallow)
            for (auto& e : events) apps->handleKey(e);
    }

    services.tick(now);
    bus.dispatch();
    notifier->update(now);
    apps->update(now);

    if (now - lastLog > 10000) {
        lastLog = now;
        Serial.printf("status: heap %u min %u\n", ESP.getFreeHeap(), ESP.getMinFreeHeap());
    }

    if (power->screen() == ScreenState::Off) return;
    StatusInfo status = currentStatus();
    const Toast* toast = notifier->toasts().current(now);
    bool toastChanged = notifier->toasts().takeChanged();
    if (apps->takeRedraw() || toastChanged || status != lastStatus) {
        lastStatus = status;
        screen.render(*apps, status, toast);
    }
}
