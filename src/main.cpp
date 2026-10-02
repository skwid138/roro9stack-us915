// roro9stack — boot stub: proves toolchain, display and keyboard.
#include <M5Cardputer.h>

#include "event_bus.h"
#include "service_manager.h"
#include "version.h"

static roro::EventBus bus;
static roro::ServiceManager services;

void setup() {
    auto cfg = M5.config();
    M5Cardputer.begin(cfg, true);  // true = enable keyboard

    auto& d = M5Cardputer.Display;
    d.setRotation(1);
    d.fillScreen(TFT_BLACK);
    d.setTextColor(TFT_GREEN);
    d.setTextSize(2);
    d.drawString(roro::kProductName, 8, 8);
    d.setTextSize(1);
    d.setTextColor(TFT_WHITE);
    d.drawString(roro::versionString(), 8, 32);
    d.drawString("Press keys...", 8, 56);

    Serial.begin(115200);
    services.startAll(millis());
}

static void printStatus() {
    Serial.printf("%s %s, free heap %u, min free heap %u, psram %u\n", roro::kProductName,
                  roro::versionString(), ESP.getFreeHeap(), ESP.getMinFreeHeap(),
                  ESP.getPsramSize());
}

void loop() {
    static uint32_t lastStatus = 0;
    if (millis() - lastStatus > 3000) {
        lastStatus = millis();
        printStatus();
    }

    services.tick(millis());
    bus.dispatch();

    M5Cardputer.update();
    if (M5Cardputer.Keyboard.isChange() && M5Cardputer.Keyboard.isPressed()) {
        auto state = M5Cardputer.Keyboard.keysState();
        String s;
        for (auto c : state.word) s += c;
        auto& d = M5Cardputer.Display;
        d.fillRect(0, 80, d.width(), 20, TFT_BLACK);
        d.drawString("key: " + s, 8, 80);
        Serial.printf("keys: word='%s' fn=%d opt=%d ctrl=%d alt=%d shift=%d enter=%d del=%d tab=%d\n",
                      s.c_str(), state.fn, state.opt, state.ctrl, state.alt, state.shift,
                      state.enter, state.del, state.tab);
    }
}
