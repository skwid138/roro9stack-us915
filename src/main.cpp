// roro9stack — boot stub: proves toolchain, display and keyboard.
#include <M5Cardputer.h>

#include "version.h"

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
    Serial.printf("%s %s, free heap %u, psram %u\n", roro::kProductName,
                  roro::versionString(), ESP.getFreeHeap(), ESP.getPsramSize());
}

void loop() {
    M5Cardputer.update();
    if (M5Cardputer.Keyboard.isChange() && M5Cardputer.Keyboard.isPressed()) {
        auto state = M5Cardputer.Keyboard.keysState();
        String s;
        for (auto c : state.word) s += c;
        auto& d = M5Cardputer.Display;
        d.fillRect(0, 80, d.width(), 20, TFT_BLACK);
        d.drawString("key: " + s, 8, 80);
    }
}
