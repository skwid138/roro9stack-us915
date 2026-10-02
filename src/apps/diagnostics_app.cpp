#include "diagnostics_app.h"

#include <Arduino.h>

#include "ui/fonts.h"
#include "ui/widgets.h"
#include "version.h"

namespace roro {

bool DiagnosticsApp::onKey(const KeyEvent& e) {
    requestRedraw();
    if (formatDialog_) {
        formatDialog_->onKey(e);
        if (formatDialog_->result() == 1) storage_.requestFormat();
        if (formatDialog_->result() != DialogModel::kPending) formatDialog_.reset();
        return true;
    }
    if (e.key != Key::Char) return false;
    int brightness = settings_.getInt(Setting::Brightness);
    switch (e.ch) {
        case '+':
        case '=': settings_.setInt(Setting::Brightness, brightness + 10); return true;
        case '-': settings_.setInt(Setting::Brightness, brightness - 10); return true;
        case 'd':
            settings_.setInt(Setting::DimTimeoutS, 5);
            settings_.setInt(Setting::OffTimeoutS, 10);
            return true;
        case 'r':  // restore default timeouts
            settings_.setInt(Setting::OffTimeoutS, 60);
            settings_.setInt(Setting::DimTimeoutS, 30);
            return true;
        case 'f':
            if (storage_.state().present) formatDialog_.reset(new DialogModel({"Cancel", "Erase"}));
            return true;
    }
    return false;
}

void DiagnosticsApp::update(uint32_t nowMs) {
    if (nowMs - lastRefreshMs_ >= 1000) {
        lastRefreshMs_ = nowMs;
        requestRedraw();
    }
}

void DiagnosticsApp::draw(Canvas& c) {
    const auto& area = theme::kContent;
    const auto& b = battery_.estimator();
    const auto s = storage_.state();
    std::vector<std::string> lines;
    char buf[64];
    snprintf(buf, sizeof(buf), "%s %s", kProductName, versionString());
    lines.push_back(buf);
    snprintf(buf, sizeof(buf), "Battery %d%%  %d mV (raw %d)", b.percent(), b.millivolts(), battery_.lastRawMillivolts());
    lines.push_back(buf);
    if (storage_.formatting())
        lines.push_back("SD: formatting...");
    else if (s.present) {
        snprintf(buf, sizeof(buf), "SD %d%% of %u MB  logs:%s capt:%s", s.usedPercent,
                 static_cast<unsigned>(s.totalBytes >> 20), s.logsAllowed ? "y" : "n", s.capturesAllowed ? "y" : "n");
        lines.push_back(buf);
    } else
        lines.push_back("SD: no card");
    snprintf(buf, sizeof(buf), "Uptime %lus  clock %s", millis() / 1000, clock_.displayTime().c_str());
    lines.push_back(buf);
    snprintf(buf, sizeof(buf), "Heap %u KB free, min %u KB", ESP.getFreeHeap() / 1024, ESP.getMinFreeHeap() / 1024);
    lines.push_back(buf);
    snprintf(buf, sizeof(buf), "Bright %d%%  dim %ds  off %ds", static_cast<int>(settings_.getInt(Setting::Brightness)),
             static_cast<int>(settings_.getInt(Setting::DimTimeoutS)),
             static_cast<int>(settings_.getInt(Setting::OffTimeoutS)));
    lines.push_back(buf);
    widgets::textLines(c, lines, 0, area);

    c.setFont(&fonts::small);
    c.setTextColor(theme::kMuted);
    c.drawString("+/- bright  d: 5s/10s  r: 30s/60s  f: erase SD", 4, area.y + area.h - 10);

    if (formatDialog_)
        widgets::dialog(c, "Erase SD card?", "Everything on the card is deleted. It becomes one FAT32 partition.",
                        *formatDialog_);
}

}  // namespace roro
