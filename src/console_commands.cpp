#include "console_commands.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <esp_heap_caps.h>
#include <esp_log.h>

#include "apps/ssh_app.h"
#include "apps/todo_app.h"
#include "command_table.h"
#include "console_lines.h"
#include "device.h"
#include "file_names.h"
#include "file_queue.h"
#include "platform/card.h"
#include "platform/cardputer.h"
#include "platform/clock.h"
#include "platform/crash_report.h"
#include "platform/sys.h"
#include "platform/system_info.h"
#include "platform/text.h"
#include "platform/usb_serial.h"
#include "png_rgb332.h"
#include "scp_args.h"
#include "sd_card_id.h"
#include "services/companion_service.h"
#include "services/debug_console.h"
#include "services/file_ops.h"
#include "services/gemini_service.h"
#include "services/gnss_service.h"
#include "services/irc_service.h"
#include "services/lora_capture_service.h"
#include "services/mesh_service.h"
#include "services/noise_test.h"
#include "services/player_service.h"
#include "services/power_service.h"
#include "services/radio_service.h"
#include "services/reminder_service.h"
#include "services/scp_service.h"
#include "services/ssh_service.h"
#include "services/storage_service.h"
#include "services/update_service.h"
#include "services/vpn_service.h"
#include "services/wifi_service.h"
#include "storage_paths.h"
#include "system_dialogs.h"
#include "traffic.h"
#include "ui/notifier.h"
#include "ui/status_led.h"
#include "uploads.h"
#include "version.h"
#include "wg_config.h"

namespace roro {

void ConsoleCommands::printListingWhenReady() {
    if (!listingWanted_ || !d_.storageService->listingReady()) return;
    listingWanted_ = false;
    Console::As as(listingFrom_);
    auto listing = d_.storageService->listing();
    for (size_t i = 0; i < listing.size(); i++) {
        uint64_t bytes = 0;
        for (auto& f : listing[i]) bytes += f.bytes;
        console.printf("sd list: %-20s %u files, %s\n", kCleanupCategories[i].label, (unsigned)listing[i].size(),
                       formatBytes(bytes).c_str());
        for (auto& f : listing[i]) console.printf("  %s (%u B)\n", f.path.c_str(), (unsigned)f.bytes);
    }
}

void ConsoleCommands::ipTrialStep() {
    if (!ipTrial_.active || static_cast<int32_t>(nowMs() - ipTrial_.untilMs) < 0) return;
    ipTrial_.active = false;
    d_.savedNetworks->setIp(ipTrial_.ssid, ipTrial_.wasFixed ? &ipTrial_.was : nullptr);
    console.printf("wifi ip: trial over, %s is back to %s\n", ipTrial_.ssid.c_str(),
                   ipTrial_.wasFixed ? net::formatFixed(ipTrial_.was).c_str() : "Automatic (DHCP)");
    d_.wifi->ipSettingChanged(ipTrial_.ssid);
}

void ConsoleCommands::printReleases(bool list) {
    GiteaReleases& g = d_.update->gitea();
    if (g.status() == GiteaReleases::Status::Failed) return (void)console.printf("update: %s\n", g.error().c_str());
    std::string running = d_.update->runningVersion();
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

void ConsoleCommands::updateStep() {
    if (!updateWatch_ || d_.update->giteaBusy()) return;
    Console::As as(updateFrom_);
    if (updateWatch_ == 3) {
        console.printf("update: probe: %s\n", d_.update->probeResult().c_str());
        updateWatch_ = 0;
        return;
    }
    printReleases(updateWatch_ == 2);
    updateWatch_ = 0;
}

void ConsoleCommands::updateCommand(const std::string& args) {
    if (args == "check" || args == "list") {
        if (d_.update->giteaBusy()) return (void)console.println("update: busy");
        args == "check" ? d_.update->requestCheck() : d_.update->requestList();
        updateWatch_ = args == "check" ? 1 : 2;
        updateFrom_ = console.origin();
    } else if (args == "status") {
        GiteaReleases& g = d_.update->gitea();
        console.printf("update: running %s, failed here before: %s, daily check %s, heap %u\n", d_.update->runningVersion().c_str(),
                       d_.update->failedVersion().empty() ? "none" : d_.update->failedVersion().c_str(),
                       d_.settings.getBool(Setting::CheckUpdates) ? "on" : "off", (unsigned)sys::freeHeap());
        console.printf("update: installing by itself %s%s%s\n", d_.settings.getBool(Setting::InstallUpdates) ? "on" : "off",
                       dialogs_.autoUpdate().waiting() ? ", waiting for a quiet moment to offer " : dialogs_.autoUpdate().asking() ? ", asking about " : "",
                       dialogs_.autoUpdate().waiting() || dialogs_.autoUpdate().asking() ? dialogs_.autoUpdate().tag().c_str() : "");
        std::string found = d_.update->foundByDailyCheck();
        console.printf("update: the daily check found %s\n", found.empty() ? "nothing newer" : (found + ", said again after a restart until installed").c_str());
        console.printf("update: the last download was carried on %d time(s) after a break\n", d_.update->lastResumes());
        console.printf("update: gitea %s %s\n", g.status() == GiteaReleases::Status::Done ? "done" : g.status() == GiteaReleases::Status::Failed ? "failed" : g.status() == GiteaReleases::Status::Busy ? "busy" : "never asked", g.error().c_str());
        printReleases(false);
    } else if (args.starts_with("install ")) {
        std::string rest = text::sub(args, 8);
        std::string why = d_.update->requestInstall(rest.c_str());
        console.printf("update: %s\n", why.empty() ? "installing" : why.c_str());
    } else if (args.starts_with("probe ")) {  // update probe <host> [path]: is that server's certificate accepted?
        std::string rest = text::sub(args, 6);
        int space = text::indexOf(rest, ' ');
        d_.update->requestProbe((space < 0 ? rest : text::sub(rest, 0, space)).c_str(), space < 0 ? "/" : text::sub(rest, space + 1).c_str());
        updateWatch_ = 3;
        updateFrom_ = console.origin();
    } else if (args.starts_with("damage ")) {  // update damage cut <bytes> | flip <offset>: for the next download
        long n = text::toInt(text::sub(args, text::lastIndexOf(args, ' ') + 1));
        args.starts_with("damage cut") ? d_.update->damageNextDownload(n, -1) : d_.update->damageNextDownload(-1, n);
        if (args.starts_with("damage cut")) console.printf("update: each connection of the next download will break after %ld bytes\n", n);
        else console.printf("update: the next download will be damaged at byte %ld\n", n);

    } else if (args == "daily") {  // forget today's check: the daily one runs again at once, if it may
        d_.update->forgetToday();
        console.println("update: the daily check will run at the next tick if Wi-Fi, the clock and memory allow");
    } else if (args.starts_with("pretend ")) {  // update pretend v0.9.0 | off: what the comparisons take as running
        d_.update->pretendVersion(text::sub(args, 8) == "off" ? "" : text::sub(args, 8).c_str());
        console.printf("update: running %s\n", d_.update->runningVersion().c_str());
    } else {
        console.println("update: check | list | status | install <tag>");
    }
}

void ConsoleCommands::helpStep() {
    if (helpAt_ == std::string::npos) return;
    Console::As as(helpFrom_);
    const std::string_view all(debug::kCommandHelp);
    size_t end = helpAt_ + 1024 >= all.size() ? all.size() : all.rfind('\n', helpAt_ + 1024) + 1;
    if (end <= helpAt_) end = std::min(all.size(), helpAt_ + 1024);
    console.print(std::string(all.substr(helpAt_, end - helpAt_)).c_str());
    helpAt_ = end >= all.size() ? std::string::npos : end;
}

void ConsoleCommands::tasksStep() {
    if (memMark_.on) memMark_.smallestLargest = std::min(memMark_.smallestLargest, sys::largestBlock());
    if (!tasksPending_ || static_cast<int32_t>(nowMs() - tasksDueMs_) < 0) return;
    tasksPending_ = false;
    Console::As as(tasksFrom_);
    system_info::printTasks(console, tasksBefore_, tasksTotal_);
    console.printf("loop: %lu passes in the last second, chip %.1f C\n", (unsigned long)(d_.loopPasses - tasksPasses_), sys::chipCelsius());
    std::vector<TaskSample>().swap(tasksBefore_);
}

void ConsoleCommands::saveScreenshot() {
    if (!d_.storageService || !d_.storageService->state().present) return (void)console.println("screenshot: error no SD card");
    char name[96];  // what six %d can write as far as GCC knows: 11 characters each
    int64_t now = d_.clockService ? d_.clockService->utcNow() : -1;
    if (now >= 0) {
        time_t t = static_cast<time_t>(now);
        struct tm local;
        localtime_r(&t, &local);
        snprintf(name, sizeof name, "/screenshots/%04d%02d%02d-%02d%02d%02d.png", local.tm_year + 1900, local.tm_mon + 1, local.tm_mday,
                 local.tm_hour, local.tm_min, local.tm_sec);
    } else snprintf(name, sizeof name, "/screenshots/shot-%lu.png", (unsigned long)(nowMs() / 1000));  // no clock yet
    std::string path = name;
    Console::Origin from = shotFrom_;
    d_.storageService->runJob([this, path, from]() {
        Console::As as(from);
        Canvas& frame = d_.screen.canvas();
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
        shotSaved_ = true;  // the main loop says so on the screen, after the picture is taken
    });
}

// `ssh ...` (issue #2, Q265): the session is the SSH App's; this opens it there.
void ConsoleCommands::sshCommand(const std::string& arg) {
    if (!d_.sshService) return (void)console.println("ssh: not available in Safe Mode");
    SshService& s = *d_.sshService;
    if (arg == "status") {
        bool live = s.state() != SshService::State::Idle && s.state() != SshService::State::Ended;
        if (s.state() == SshService::State::Idle) console.println("ssh: no session");
        else console.printf("ssh: %s%s%s\n", s.target().text().c_str(), live ? ", " : ": ", s.state() == SshService::State::Open ? "open" : s.status().c_str());
        console.printf("ssh: this device's key: %s\n", s.hasKey() ? s.publicKey().c_str() : "none (the SSH App makes one)");
    } else if (arg == "stop") {
        s.disconnect();
        console.println("ssh: stopped");
    } else if (text::indexOf(arg, '@') > 0) {
        std::string why = d_.sshApp->connectTo(arg.c_str());
        if (!why.empty()) return (void)console.printf("ssh: error %s\n", why.c_str());
        if (!d_.apps->open("ssh")) return (void)console.println("ssh: connecting, but Setup is running");
        console.printf("ssh: connecting to %s, in the SSH App\n", s.target().text().c_str());
    } else {
        console.println("ssh: user@host[:port] | status | stop");
    }
}

// `scp ...`: see ScpService. It needs the key and the trusted server the SSH App sets up.
void ConsoleCommands::scpCommand(const std::string& arg) {
    if (!d_.scpService) return (void)console.println("scp: not available in Safe Mode");
    term::ScpArgs args;
    std::string why = term::parseScp(arg.c_str(), args);
    if (!why.empty()) return (void)console.printf("scp: %s\n", why.c_str());
    why = d_.scpService->start(args, d_.sshService && d_.sshService->state() != SshService::State::Idle && d_.sshService->state() != SshService::State::Ended);
    if (!why.empty()) console.printf("scp: error %s\n", why.c_str());
}

// `vpn ...` (issue #8). Nothing here prints a key.
void ConsoleCommands::vpnCommand(const std::string& arg) {
    if (!d_.vpnService) return (void)console.println("vpn: not available in Safe Mode");
    VpnService& v = *d_.vpnService;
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
        std::string why = v.importFile(*d_.storageService, path);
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
        int64_t now = d_.clockService->utcNow(), last = v.lastHandshake();
        if (last > 0 && now >= last) console.printf("vpn: last handshake %ld s ago\n", (long)(now - last));
        if (!v.lastError().empty()) console.printf("vpn: %s\n", v.lastError().c_str());
        console.printf("vpn: start with Wi-Fi %s\n", d_.settings.getBool(Setting::VpnAuto) ? "on" : "off");
    } else if (arg == "auto on" || arg == "auto off") {
        d_.settings.setBool(Setting::VpnAuto, arg == "auto on");
        console.printf("vpn: start with Wi-Fi %s\n", arg == "auto on" ? "on" : "off");
    } else {
        console.println("vpn: status | up [seconds] | down | import [path] | forget | auto on|off");
    }
}

void ConsoleCommands::screenshotNow(Console::Origin from) {
    shotFrom_ = from;
    saveScreenshot();
}

void ConsoleCommands::screenshotStep() {
    if (shotPending_ && static_cast<int32_t>(nowMs() - shotDueMs_) >= 0) {
        shotPending_ = false;
        saveScreenshot();
    }
    if (shotSaved_.exchange(false))
        d_.bus.publish(Event::notification("Screenshot saved in /screenshots", NotificationLevel::Info, NotificationSource::Storage));
}

// Commands that only touch what Safe Mode starts.
void ConsoleCommands::debugResumeStep() {
    if (!debugResumes_ || static_cast<int32_t>(nowMs() - debugResumeMs_) < 0) return;
    debugResumes_ = false;
    d_.settings.setBool(Setting::DebugConsole, true);
}

// `debug ...`: the Debug Console's switch and token (ADR 0010). Switching it on and setting its token
// are for USB serial only (Q192): whoever holds the cable holds the device anyway, and the console
// can't be used to open itself wider. The token is never printed.
void ConsoleCommands::debugCommand(const std::string& args, bool fromSerial) {
    if (args == "status") {
        console.printf("debug: %s, token %s, client %s\n", d_.settings.getBool(Setting::DebugConsole) ? "on" : "off",
                       d_.settings.getString(Setting::DebugToken).empty() ? "not set" : "set", d_.debugConsole->clientConnected() ? "connected" : "none");
    } else if (args == "off") {
        d_.settings.setBool(Setting::DebugConsole, false);
        console.println("debug: off");
    } else if (args.starts_with("off ")) {  // debug off <seconds>: a pause, then on again as it was
        uint32_t seconds = text::clamp(text::toInt(text::sub(args, 4)), 1, 600);
        if (!d_.settings.getBool(Setting::DebugConsole)) return (void)console.println("debug: it is off");
        d_.settings.setBool(Setting::DebugConsole, false);
        debugResumeMs_ = nowMs() + seconds * 1000;
        debugResumes_ = true;
        console.printf("debug: off for %lu s\n", (unsigned long)seconds);
    } else if (!fromSerial) {
        console.println("debug: over USB serial only (or Settings > System > Debug Console)");
    } else if (args == "on") {
        DebugConsole::switchOn(d_.settings);
        console.println("debug: on (the token is in Settings > System > Debug Console)");
    } else if (args == "token new") {
        d_.settings.setString(Setting::DebugToken, DebugConsole::freshToken());
        console.println("debug: a new token (it is in Settings > System > Debug Console)");
    } else if (args.starts_with("token ")) {
        std::string token = debug::tidyToken(text::sub(args, 6).c_str());
        bool ok = debug::validToken(token) && d_.settings.setString(Setting::DebugToken, token);
        console.println(ok ? "debug: token set" : "debug: a token is 16 to 64 characters");
    } else console.println("debug: status | off [seconds] | on | token <16 to 64 characters> | token new");
}

// `lora noise test [gnss|quiet]` (issue #20): the Sweep under one changed condition at a time.
void ConsoleCommands::startNoiseTest(const std::string& which) {
    using C = NoiseTest::Condition;
    if (which.empty()) {
        // One thing changed at a time, each put back before the next (issue #20). Wi-Fi off cuts the
        // Debug Console: the report prints when it's over, and `lora noise report` shows it again.
        auto radioOptions = [this](bool ldo, bool boosted) { return [=, this]() { d_.radioService->debugOptions(ldo, boosted); }; };
        std::vector<C> conditions = {
            {"as it is", nullptr, nullptr},
            {"loop spinning", [this]() { d_.loopSpin = true; }, [this]() { d_.loopSpin = false; }},
            {"GNSS in standby", [this]() { d_.gnssService->send("PCAS12,30"); }, [this]() { d_.gnssService->restart(nowMs()); }, 2500},
            {"CPU at 160 MHz", []() { sys::setCpuMhz(160); }, []() { sys::setCpuMhz(240); }},
            {"CPU at 80 MHz", []() { sys::setCpuMhz(80); }, []() { sys::setCpuMhz(240); }},
            {"radio regulator: LDO", radioOptions(true, true), radioOptions(false, true)},
            {"radio gain not boosted", radioOptions(false, false), radioOptions(false, true)},
            {"as it is, again", nullptr, nullptr},
            {"Wi-Fi off", [this]() { d_.wifi->debugPause(true); }, [this]() { d_.wifi->debugPause(false); }, 4000},
            {"screen on", [this]() { d_.power->onKey(nowMs()); }, nullptr, 1000},
            {"as it is, at the end", nullptr, nullptr, 8000},
        };
        d_.noiseTest->start(std::move(conditions));
    } else if (which == "quiet") {
        // The same conditions as the first test, with the GNSS receiver in standby throughout: with
        // the loudest source out of the way, what else shows?
        auto radioOptions = [this](bool ldo, bool boosted) { return [=, this]() { d_.radioService->debugOptions(ldo, boosted); }; };
        std::vector<C> conditions = {
            {"GNSS on (reference)", nullptr, nullptr},
            {"GNSS in standby", [this]() { d_.gnssService->send("PCAS12,300"); }, nullptr, 2500},
            {"+ loop spinning", [this]() { d_.loopSpin = true; }, [this]() { d_.loopSpin = false; }},
            {"+ CPU at 160 MHz", []() { sys::setCpuMhz(160); }, []() { sys::setCpuMhz(240); }},
            {"+ CPU at 80 MHz", []() { sys::setCpuMhz(80); }, []() { sys::setCpuMhz(240); }},
            {"+ radio regulator: LDO", radioOptions(true, true), radioOptions(false, true)},
            {"+ radio gain not boosted", radioOptions(false, false), radioOptions(false, true)},
            {"GNSS in standby, again", nullptr, nullptr},
            {"+ Wi-Fi off", [this]() { d_.wifi->debugPause(true); }, [this]() { d_.wifi->debugPause(false); }, 4000},
            {"+ screen on", [this]() { d_.power->onKey(nowMs()); }, nullptr, 1000},
            {"+ antenna switched off", [this]() { d_.radioService->debugAntenna(false); }, [this]() { d_.radioService->debugAntenna(true); }},
            {"+ antenna off, gain not boosted", [this]() { d_.radioService->debugAntenna(false); d_.radioService->debugOptions(false, false); },
             [this]() { d_.radioService->debugAntenna(true); d_.radioService->debugOptions(false, true); }},
            {"GNSS in standby, at the end", nullptr, [this]() { d_.gnssService->restart(nowMs()); }, 8000},
        };
        d_.noiseTest->start(std::move(conditions));
    } else {
        // The first test pointed at the GNSS receiver. Is it the receiver working, or its serial
        // line (about 20 sentences a second, next to the antenna)? Standby stops both; one sentence
        // a second quietens the line and leaves the receiver tracking. PCAS03 picks the sentences:
        // GGA, GLL, GSA, GSV, RMC, VTG, ZDA, ANT; all eight are on by default.
        auto standby = [this]() { d_.gnssService->send("PCAS12,30"); };
        auto wake = [this]() { d_.gnssService->restart(nowMs()); };
        std::vector<C> conditions = {
            {"as it is", nullptr, nullptr},
            {"GNSS in standby", standby, wake, 2500},
            {"GNSS on again", nullptr, nullptr, 5000},
            {"GNSS: RMC only", [this]() { d_.gnssService->send("PCAS03,0,0,0,0,1,0,0,0,0,0,,,0,0"); },
             [this]() { d_.gnssService->send("PCAS03,1,1,1,1,1,1,1,1,0,0,,,0,0"); }, 2500},
            {"GNSS: all sentences again", nullptr, nullptr, 3000},
            {"GNSS in standby, again", standby, wake, 2500},
            {"GNSS on again", nullptr, nullptr, 5000},
        };
        d_.noiseTest->start(std::move(conditions));
    }
}

// `play`: the Player Service from the console (play <path>, pause, stop, next, prev, resume, seek <+-s>, status).
void ConsoleCommands::playCommand(const std::string& args) {
    if (!d_.player) return (void)console.println("play: error not in Safe Mode");
    std::string why;
    if (args == "pause") d_.player->togglePause();
    else if (args == "stop") d_.player->stopPlaying();
    else if (args == "next") d_.player->next();
    else if (args == "prev") d_.player->previous();
    else if (args == "resume") why = d_.player->resume();
    else if (args.rfind("seek ", 0) == 0) d_.player->seekBy(std::atoi(args.c_str() + 5) * 1000);
    else if (!args.empty() && args != "status") why = d_.player->playFile(args[0] == '/' ? args : "/" + args);
    if (!why.empty()) return (void)console.printf("play: error %s\n", why.c_str());
    if (!args.empty() && args != "status") return (void)console.println("play: ok");
    auto st = d_.player->status();
    const char* mode = st.mode == PlayerService::Mode::Playing ? "playing" : st.mode == PlayerService::Mode::Paused ? "paused" : "stopped";
    if (st.mode == PlayerService::Mode::Stopped) {
        console.printf("play: stopped%s%s\n", d_.player->canResume() ? ", resume " : "", d_.player->canResume() ? (d_.player->resumePath() + " at " + sound::lengthText(d_.player->resumeMs())).c_str() : "");
        return;
    }
    console.printf("play: %s %s (%d/%d) %s / %s | %s %lu Hz %u ch %u bit %lu kbit/s | holds %u KB, stack left %u, underruns %lu%s%s\n", mode,
                   st.path.c_str(), st.place, st.count, sound::lengthText(st.positionMs).c_str(), sound::lengthText(st.durationMs).c_str(),
                   sound::formatName(st.format), (unsigned long)st.sampleRate, st.channels, st.bits, (unsigned long)(st.bitrate / 1000),
                   (unsigned)(st.memory / 1024), (unsigned)st.stackLeft, (unsigned long)st.underruns, st.shuffle ? " | shuffle" : "", st.repeat ? " | repeat" : "");
    if (!st.title.empty()) console.printf("play: %s%s%s\n", st.title.c_str(), st.artist.empty() ? "" : " - ", st.artist.c_str());
}

// `key <name|char>`: a key as if pressed (key up|down|left|right|select|back|home|del|tab|space|help|shot|voldown|volup).
void ConsoleCommands::keyCommand(std::string k) {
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
    pressKey_(ev);
}

void ConsoleCommands::wifiStatusCommand() {
    console.printf("wifi: state %d ssid '%s' rssi %d ip %s clock %s heap %u min %u | fw %s%s\n",
                   (int)d_.wifi->state(), d_.wifi->ssid().c_str(), d_.wifi->rssi(), d_.wifi->ip().c_str(),
                   d_.clockService->displayTime().c_str(), (unsigned)sys::freeHeap(), (unsigned)sys::minFreeHeap(), versionString(),
                   d_.update->onProbation() ? " (on probation)" : "");
    WifiService::Connection c = d_.wifi->connection();  // S1, Q115: what's in use and where it came from
    if (c.connected) {
        console.printf("wifi: address %s/%d (%s), gateway %s\n", c.address.c_str(), c.prefix, c.fixed ? "fixed" : "DHCP",
                       c.gateway.empty() ? "none" : c.gateway.c_str());
        console.printf("wifi: dns %s %s (%s)\n", c.dns[0].empty() ? "none" : c.dns[0].c_str(), c.dns[1].c_str(),
                       d_.vpnService && d_.vpnService->dnsThroughIt() ? "VPN" : c.dnsFromSettings ? "Settings" : "DHCP");
        console.print("wifi: ntp");
        for (int i = 0; i < c.ntpCount; i++) console.printf(" %s (%s%s)", c.ntp[i].server.c_str(), c.ntp[i].fromDhcp ? "DHCP" : "Settings", c.ntp[i].answered ? ", answered" : "");
        console.println(c.ntpCount ? "" : " none");
    }
}

// `wifi ip <ssid> dhcp | <address>/<prefix> [gateway] [try <seconds>] | keep` (the SSID may hold spaces).
void ConsoleCommands::wifiIpCommand(std::string rest) {
    if (rest == "keep") {  // the trial setting stays
        console.println(ipTrial_.active ? "wifi ip: kept" : "wifi ip: no trial running");
        ipTrial_.active = false;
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
    const SavedNetwork* before = why.empty() ? d_.savedNetworks->find(ssid) : nullptr;
    if (before && trialS) ipTrial_ = {true, nowMs() + trialS * 1000, ssid, before->fixed, before->ip};
    if (why.empty()) why = d_.savedNetworks->setIp(ssid, dhcp ? nullptr : &fixed);
    if (!why.empty()) return (void)console.printf("wifi ip: %s\n", why.c_str());
    console.printf("wifi ip: %s is now %s\n", ssid.c_str(), dhcp ? "Automatic (DHCP)" : net::formatFixed(fixed).c_str());
    d_.wifi->ipSettingChanged(ssid);
}

// The console's commands (lib/debug/src/command_table.h): the table says which command a line is and what
// follows its name; each has its `case` here, and a command without one doesn't build.
#pragma GCC diagnostic push
#pragma GCC diagnostic error "-Wswitch"
void ConsoleCommands::runCommand(std::string line, bool fromSerial) {
    using debug::Cmd;
    text::trim(line);
    if (line.empty()) return;
    if (line[0] >= 'A' && line[0] <= 'Z') {  // an App, by its name with a capital
        if (d_.safeMode) return (void)console.println("not available in Safe Mode");
        const AppInfo* app = d_.apps ? d_.apps->byCommand(line.c_str()) : nullptr;
        if (!app) {
            console.printf("No App called %s:", line.c_str());
            if (d_.apps)
                for (auto* a : d_.apps->visibleApps()) console.printf(" %s", AppManager::commandFor(a->id).c_str());
            console.println();
        } else if (d_.apps->open(app->id)) console.printf("%s\n", app->title);
        else console.println("Not now: Setup is running");
        return;
    }
    debug::ParsedCommand parsed = debug::parseCommand(line);
    if (parsed.result != debug::ParsedCommand::Result::Ok) return (void)console.println(debug::commandProblem(parsed, line).c_str());
    if (d_.safeMode && !parsed.spec->safeMode) return (void)console.println("not available in Safe Mode");
    const std::string& args = parsed.args;
    const std::string name = parsed.spec->name;
    const bool on = name.ends_with(" on") || name.ends_with(" start");  // the on|off and start|stop pairs
    switch (parsed.spec->cmd) {
        case Cmd::Help:  // printed a part at a time by helpStep()
            helpAt_ = 0;
            helpFrom_ = console.origin();
            break;
        case Cmd::NetTool: d_.netTools.command(line.c_str()); break;
        case Cmd::Cancel:  // whichever is running: a network tool, a copy, a file operation
            d_.netTools.cancel();
            if (d_.scpService) d_.scpService->cancel();
            files_.run(line);
            break;
        case Cmd::Uname: console.println(unameString().c_str()); break;
        case Cmd::Scp: scpCommand(args); break;
        case Cmd::Ssh: sshCommand(args.empty() ? std::string("status") : args); break;
        case Cmd::Vpn: vpnCommand(args.empty() ? std::string("status") : args); break;
        case Cmd::Debug: debugCommand(args, fromSerial); break;
        case Cmd::Screenshot: {
            uint32_t seconds = text::clamp(text::toInt(args), 0, 60);
            shotPending_ = true;
            shotFrom_ = console.origin();
            shotDueMs_ = nowMs() + seconds * 1000;
            if (seconds) console.printf("screenshot: in %lu s\n", (unsigned long)seconds);
            break;
        }
        // Over the Debug Console these never get here: its own task answers them.
        case Cmd::RdbgOnly: console.println("Debug Console only: scripts/rdbg.py speaks it"); break;
        case Cmd::Info:
            system_info::printSystem(console);
            console.printf("wifi: %s, ip %s, rssi %d | sd: %s, %u write faults\n", d_.wifi->ssid().c_str(), d_.wifi->ip().c_str(),
                           d_.wifi->rssi(), d_.storageService->state().present ? "present" : "none", (unsigned)card::faults().count);
            if (d_.apps) console.printf("app: %s%s\n", d_.apps->foregroundTitle() ? d_.apps->foregroundTitle() : "Launcher", d_.apps->help().isOpen() ? " (the help panel is open)" : "");
            console.printf("update: %s | debug console: %s\n", d_.update->onProbation() ? "on probation" : "confirmed",
                           !d_.debugConsole->on() ? "off" : d_.debugConsole->clientConnected() ? "on, a client connected" : "on");
            system_info::printSlots(console, d_.nvs);
            break;
        case Cmd::LoopSpin:
            d_.loopSpin = on;
            console.printf("loop: %s\n", d_.loopSpin ? "spinning, no rest" : "resting between passes");
            break;
        case Cmd::MemMark:  // what a feature costs (ADR 0006, 0012): mark, use it, then `mem peak`
            heap_caps_monitor_local_minimum_free_size_stop();  // a mark before: from now instead
            heap_caps_monitor_local_minimum_free_size_start();
            memMark_ = {true, sys::freeHeap(), sys::largestBlock(), sys::largestBlock()};
            console.printf("mem: marked, %u B free, largest block %u B\n", (unsigned)memMark_.free, (unsigned)memMark_.largest);
            break;
        case Cmd::MemPeak: {
            if (!memMark_.on) return (void)console.println("mem: `mem mark` first");
            uint32_t low = sys::minFreeHeap();
            console.printf("mem: %u B free now, lowest %u B since the mark: it cost %u B; smallest largest block %u B (%u at the mark)\n",
                           (unsigned)sys::freeHeap(), (unsigned)low, (unsigned)(memMark_.free > low ? memMark_.free - low : 0),
                           (unsigned)memMark_.smallestLargest, (unsigned)memMark_.largest);
            break;
        }
        case Cmd::Tasks:  // sampled now, printed a second later by tasksStep(): the loop must run in between
            tasksTotal_ = system_info::sampleTasks(tasksBefore_);
            tasksDueMs_ = nowMs() + 1000;
            tasksPasses_ = d_.loopPasses;
            tasksPending_ = true;
            tasksFrom_ = console.origin();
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
        case Cmd::Install: d_.update->installFromSd(args.c_str()); break;  // Update from SD
        case Cmd::FileOp: files_.run(line); break;
        case Cmd::Ls: {
            if (!d_.storageService->state().present) return (void)console.println("sd: no card");
            std::string path = args.empty() ? "/" : args, pattern;
            const std::string asked = path;
            if (files::hasGlob(path) && !files::splitGlob(asked, path, pattern))  // /notes/*.txt: the folder, and what to show of it
                return (void)console.println("ls: error a pattern goes in the last part of a path: /notes/*.txt");
            Console::Origin from = console.origin();
            d_.storageService->runJob([path, pattern, asked, from]() {  // card access stays on the storage task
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
            if (!d_.storageService->state().present) return (void)console.println("cat: no SD card");
            constexpr size_t kShown = 1200;
            std::string text;
            size_t size = 0;
            bool opened = false;
            bool ran = d_.storageService->runAndWait([&]() {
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
            d_.storageService->runJob([folder, count, from]() {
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
        case Cmd::SdPut: uploads_.start(args); break;  // then raw bytes: see Uploads::step()
        case Cmd::SdCard: {  // what the card says it is, from its CID register
            if (!d_.storageService->state().present) return (void)console.println("sd card: no card");
            Console::Origin from = console.origin();
            d_.storageService->runJob([from]() {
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
            d_.storageService->requestListing();
            listingWanted_ = true;
            listingFrom_ = console.origin();
            break;
        case Cmd::Log: {  // appends to a test IRC Log
            std::string path = storage::dailyLogPath({"irc", "dev", "#test"}, d_.clockService->localDate());
            d_.storageService->appendLine(path, d_.clockService->displayTime() + " " + args);
            console.printf("log: queued to %s\n", path.c_str());
            break;
        }
        case Cmd::LoraProbe: d_.radioService->probe(console); break;
        case Cmd::LoraStatus: d_.radioService->printStatus(console); break;
        case Cmd::LoraRx: d_.radioService->setEcho(on); break;
        case Cmd::LoraPreset: {
            lora::ScanPreset p;
            bool found = lora::findScanPreset(args.c_str(), p);
            if (found) d_.radioService->setPreset(p);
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
                d_.radioService->setConfig({static_cast<uint32_t>(mhz * 1e6 + 0.5), static_cast<float>(bw), static_cast<uint8_t>(sf),
                                         static_cast<uint8_t>(cr), static_cast<uint8_t>(sync), static_cast<uint16_t>(preamble), "Custom"});
                console.printf("lora custom: %.3f MHz, BW %.1f kHz, SF %u, CR 4/%u, sync 0x%02X, preamble %u\n", mhz, bw, sf, cr, sync, preamble);
            }
            break;
        }
        case Cmd::LoraSweep:  // on [from MHz] [to MHz] [step kHz] | off | dump
            if (name == "lora sweep dump") d_.radioService->printSweep(console);
            else if (name == "lora sweep off") {
                d_.radioService->setSweepEcho(false);
                d_.radioService->sweep(RadioService::ConsoleSweep, false);  // the console's own: not the App's
            } else {
                double from = 863, to = 870, step = 100;
                sscanf(args.c_str(), "%lf %lf %lf", &from, &to, &step);
                d_.radioService->setSweepEcho(true);
                d_.radioService->sweep(RadioService::ConsoleSweep, true, from * 1e6 + 0.5, to * 1e6 + 0.5, step * 1e3 + 0.5);
            }
            break;
        case Cmd::LoraCapture:
            if (!on) d_.loraCapture->stop();
            else {
                std::string why = d_.loraCapture->begin(nowMs());
                console.printf("lora capture: %s\n", why.empty() ? d_.loraCapture->path().c_str() : why.c_str());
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
            d_.radioService->inject(data, n, rssi, snr);
            break;
        }
        case Cmd::LoraTx: {  // <hex>: a packet on the mesh, as it is (M5 step 1)
            uint8_t data[255];
            size_t n = 0;
            // Nothing goes out unless Mesh is Sending (Q316), and a typo is not a packet: `lora tx hello`
            // once sent two zero bytes on the public setting.
            if (!d_.meshService || !d_.meshService->sending())
                return (void)console.println("lora tx: Mesh is not Sending (Settings > GNSS and radio > Mesh)");
            if (!roro::debug::parseHexBytes(args.c_str(), data, sizeof data, n))
                return (void)console.println("lora tx: usage: lora tx <hex>, two digits a byte, 255 bytes at most");
            uint32_t wait = 0;
            RadioService::TxResult r = d_.radioService->transmit(data, n, &wait);
            console.printf("lora tx: %u B, %s", (unsigned)n, RadioService::txResultText(r));
            if (r == RadioService::TxResult::OverBudget)
                wait == 0xFFFFFFFFu ? console.print(": longer than the whole hour allows") : console.printf(", %lu s to wait", (unsigned long)(wait / 1000));
            console.println();
            break;
        }
        case Cmd::LoraNoiseReport: d_.noiseTest->printReport(console); break;
        case Cmd::LoraNoiseTest:
            if (d_.noiseTest->running()) return (void)console.println("lora noise test: one is running");
            if (args.empty() || args == "gnss" || args == "quiet") startNoiseTest(args);
            else console.println("lora noise test [gnss|quiet]");
            break;
        // Bluetooth (M6, Q328): on and off is Settings > Bluetooth, which takes a restart to switch on.
        case Cmd::BleStatus: d_.companionService->printStatus(console); break;
        case Cmd::BleOn:
            if (d_.companionService->on()) return (void)console.println("ble: it is on");
            d_.settings.setBool(Setting::Bluetooth, true);  // as Settings does: on from a restart
            console.println("ble: on; restarting");
            delayMs(300);
            sys::restart();
            break;
        case Cmd::BleOff:
            d_.settings.setBool(Setting::Bluetooth, false);
            console.println("ble: off");
            break;
        case Cmd::BleForget: console.println(d_.companionService->forgetPhone() ? "ble: the phone is forgotten: it must pair again" : "ble: it couldn't be forgotten"); break;
        // The mesh (M4, Q302): on and off is Settings > Mesh.
        case Cmd::MeshStatus: d_.meshService->printStatus(console); break;
        case Cmd::MeshNodes: d_.meshService->printNodes(console); break;
        case Cmd::MeshChannels: d_.meshService->printChannels(console); break;
        case Cmd::MeshRx: d_.meshService->setEcho(on); break;
        case Cmd::MeshOnOff: d_.settings.setBool(Setting::MeshEnabled, on); break;
        case Cmd::MeshSendMode:  // Settings > Mesh: Sending, or back to Listening (Q316)
            if (on && !d_.settings.canTransmit())
                console.println(d_.settings.regionConfirmed() && !d_.settings.regionActive()
                                    ? "mesh: restart to use the new Region: nothing transmits before"
                                    : "mesh: confirm the Region in Settings first: nothing transmits before");
            else {
                if (on) d_.settings.setBool(Setting::MeshEnabled, true);
                d_.settings.setBool(Setting::MeshSend, on);
                console.printf("mesh: %s\n", on ? "Sending" : "Listening");
            }
            break;
        case Cmd::MeshSend: {  // Q312: `mesh send <channel number> <text>`
            int space = text::indexOf(args, ' ');
            std::string why = space < 1 ? "usage: mesh send <channel number> <text>"
                                        : d_.meshService->sendChannel(text::toInt(text::sub(args, 0, space)), text::sub(args, space + 1).c_str());
            console.printf("mesh: %s\n", why.empty() ? "sent" : why.c_str());
            break;
        }
        case Cmd::MeshDm: {  // `mesh dm <key's start or name> <text>`
            int space = text::indexOf(args, ' ');
            std::string who = space < 1 ? "" : text::sub(args, 0, space), why = "usage: mesh dm <key's start or name> <text>";
            for (const roro::mesh::NodeRecord& n : d_.meshService->nodes())
                if (!who.empty() && (n.keyHex().rfind(who, 0) == 0 || n.name == who)) {
                    why = d_.meshService->sendDirect(n.key, text::sub(args, space + 1).c_str());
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
            for (const roro::mesh::NodeRecord& n : d_.meshService->nodes())
                if (!who.empty() && (n.keyHex().rfind(who, 0) == 0 || n.name == who)) {
                    why = d_.meshService->login(n.key, password);
                    if (why.empty()) why = "logging in to " + n.name;
                    break;
                }
            console.printf("mesh: %s\n", why.c_str());
            break;
        }
        case Cmd::MeshDms:
            for (const auto& t : d_.meshService->direct().threads()) {
                console.printf("%s %s, %u messages, %d unread\n", t.node.hex(4).c_str(), t.name.c_str(), (unsigned)t.messages.size(), t.unread);
                for (const auto& m : t.messages)
                    console.printf("  %s %s%s%s\n", m.own ? ">" : "<", m.text.c_str(), m.own ? "  " : "", m.own ? roro::mesh::messageStateText(m.state) : "");
            }
            break;
        case Cmd::MeshAdvert: {  // Q312
            if (!args.empty() && args != "flood") return (void)console.println("mesh advert [flood]");
            std::string why = d_.meshService->advertise(args == "flood");
            if (!why.empty()) console.printf("mesh: no advert: %s\n", why.c_str());
            break;
        }
        case Cmd::MeshKey: {
            std::string key = d_.meshService->publicKey();
            console.printf("mesh: %s\n", key.empty() ? "no key yet: it is made when Mesh is first Sending" : ("this device's public key " + key).c_str());
            break;
        }
        // The private key: USB serial (or the device's own Shell) only, as `debug token` (Q306, ADR 0010).
        case Cmd::MeshKeyExport:
        case Cmd::MeshKeyImport:
            if (!fromSerial) console.println("mesh: the key goes in and out over USB only");
            // While the Debug Console is on, its client can drive the Shell with `key` and read the
            // screen with `screenshot`: the key would leave over Wi-Fi after all.
            else if (d_.debugConsole && d_.debugConsole->on()) console.println("mesh: the key goes in and out over USB only: `debug off` first");
            else if (parsed.spec->cmd == Cmd::MeshKeyExport) {
                std::string key = d_.meshService->exportKey();
                if (key.empty()) console.println("mesh: no key yet");
                else  // never into the Debug Console's ring, even while it is on (Q306, ADR 0004)
                    console.printPrivate(("mesh: this device's key, private then public; whoever has it can be this device:\n" + key + "\n").c_str());
            } else {
                std::string why = d_.meshService->importKey(args.c_str());
                console.printf("mesh: %s\n", why.empty() ? "key taken" : why.c_str());
            }
            break;
        case Cmd::MeshChannelAdd: {  // #name, or <name><TAB><32 hex digits>
            int tab = text::indexOf(args, '\t');
            std::string channel = tab < 0 ? args : text::sub(args, 0, tab);
            std::string secret = tab < 0 ? "" : text::sub(args, tab + 1);
            std::string why = d_.meshService->addChannel(channel, secret);
            console.printf("mesh: %s\n", why.empty() ? ("channel " + channel + " added").c_str() : why.c_str());
            break;
        }
        case Cmd::MeshChannelRemove: {
            std::string why = d_.meshService->removeChannel(args);
            console.printf("mesh: %s\n", why.empty() ? ("channel " + args + " removed").c_str() : why.c_str());
            break;
        }
        case Cmd::GnssStatus: d_.gnssService->printStatus(console, nowMs()); break;
        case Cmd::GnssRestart: d_.gnssService->restart(nowMs()); break;
        case Cmd::GnssTrack:
            if (!on) d_.gnssService->stopTrack();
            else {
                std::string why = d_.gnssService->startTrack(nowMs());
                console.printf("gnss track: %s\n", why.empty() ? "recording" : why.c_str());
            }
            break;
        case Cmd::GnssNmea: d_.gnssService->setEcho(on); break;
        case Cmd::GnssSend: console.println(d_.gnssService->send(args.c_str()) ? "gnss: sent" : "gnss: off"); break;  // the checksum is added
        case Cmd::GnssQuiet:  // Settings > GNSS and radio > Pause GNSS for LoRa (issue #20)
            d_.settings.setBool(Setting::GnssQuietForLora, on);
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
        case Cmd::Crash: crash_report::print(console, d_.nvs); break;
        case Cmd::CrashAbort: abort();
        case Cmd::CrashWdt:
            for (;;) {}  // the main loop never yields: the task watchdog fires
        case Cmd::CoredumpErase: console.println(crash_report::erase() ? "coredump: erased" : "coredump: nothing to erase"); break;
        case Cmd::Led: {  // led <r> <g> <b> | led off: held until changed (the LED's test)
            int r = 0, g = 0, b = 0;
            if (args == "off") {
                d_.statusLed->release();
                console.println("led: off");
            } else if (std::sscanf(args.c_str(), "%d %d %d", &r, &g, &b) == 3) {
                d_.statusLed->hold(static_cast<uint8_t>(r), static_cast<uint8_t>(g), static_cast<uint8_t>(b), 100);
                console.printf("led: %s %d %d %d, the backlight at 100%% while lit\n", M5.Led.isEnabled() ? "lit" : "none on this board", r, g, b);
            } else {
                console.println("led <red> <green> <blue> (0-255) | led off");
            }
            break;
        }
        case Cmd::Burst:
            for (int i = 1; i <= 5; i++)
                d_.bus.publish(Event::notification(("Burst " + std::to_string(i)).c_str(), NotificationLevel::Info, NotificationSource::None));
            break;
        case Cmd::Key: keyCommand(args); break;
        case Cmd::Theme:  // theme [0-6] [light|dark]
            if (!args.empty() && isdigit(static_cast<unsigned char>(args[0]))) d_.settings.setInt(Setting::Theme, args[0] - '0');
            if (args.find("light") != std::string::npos) d_.settings.setBool(Setting::ThemeLight, true);
            if (args.find("dark") != std::string::npos) d_.settings.setBool(Setting::ThemeLight, false);
            for (int t = 0; t < ui::kThemeCount; ++t)
                console.printf("theme: %d %s%s\n", t, ui::themeName(t), t == d_.settings.getInt(Setting::Theme) ? (d_.settings.getBool(Setting::ThemeLight) ? " (light)" : " (dark)") : "");
            break;
        case Cmd::Sound: d_.settings.setBool(Setting::Sound, on); break;
        case Cmd::Play: playCommand(args); break;
        case Cmd::Reminders: {
            int64_t now = d_.reminderService->now();
            for (const reminders::Reminder* r : d_.reminderService->book().sorted())
                console.printf("reminders: %s | %s | %s%s%s\n", r->done ? "done" : "to come", now >= 0 ? reminders::whenText(r->at, now).c_str() : "?",
                               r->name.c_str(), r->repeat == reminders::Repeat::Once ? "" : " | ", r->repeat == reminders::Repeat::Once ? "" : reminders::repeatName(r->repeat));
            console.printf("reminders: %u, %u to come%s\n", (unsigned)d_.reminderService->book().all().size(), (unsigned)d_.reminderService->book().pending(),
                           d_.reminderService->clockSet() ? "" : "; the clock isn't set");
            break;
        }
        case Cmd::Remind: {  // remind <minutes> <name>
            size_t space = args.find(' ');
            int minutes = std::atoi(args.c_str());
            std::string name = space == std::string::npos ? "" : args.substr(space + 1);
            if (minutes <= 0 || name.empty()) return (void)console.println("remind: error remind <minutes> <name>");
            if (!d_.reminderService->clockSet()) return (void)console.println("remind: error the clock isn't set");
            reminders::Reminder r;
            r.name = name;
            r.at = d_.reminderService->now() + minutes * 60;
            console.println(d_.reminderService->add(r) ? "remind: ok" : "remind: error a hundred already");
            break;
        }
        case Cmd::Todo: {
            std::vector<TodoApp::Summary> lists;
            if (!d_.storageService->runAndWait([&]() { lists = TodoApp::readLists(); })) return (void)console.println("todo: no SD card");
            for (const auto& l : lists) console.printf("todo: %s | %d/%d | %s\n", l.name.c_str(), l.done, l.total, l.title.c_str());
            console.printf("todo: %u lists\n", (unsigned)lists.size());
            break;
        }
        case Cmd::Notifications: {  // notifications [clear]
            if (args == "clear") {
                d_.notificationLog.clear();
                return (void)console.println("notifications: cleared");
            }
            if (d_.notificationLog.entries().empty()) return (void)console.println("notifications: none");
            uint32_t now = nowMs();
            for (const auto& n : d_.notificationLog.entries()) {
                const char* app = notificationApp(n.source);
                const char* level = n.level == NotificationLevel::Warning ? "warning" : n.level == NotificationLevel::Info ? "info" : "message";
                console.printf("notifications: %s | %s | %s%s%s\n", notificationWhen(n.ms, now, d_.clockService->utcNow()).c_str(), level, n.text.c_str(),
                               app ? " | " : "", app ? app : "");
            }
            console.printf("notifications: %u, %d not seen\n", (unsigned)d_.notificationLog.entries().size(), d_.notificationLog.unseen());
            break;
        }
        case Cmd::Volume:  // volume [0-10]
            if (!args.empty() && !d_.settings.setInt(Setting::Volume, std::atoi(args.c_str())))
                return (void)console.println("volume: error 0 to 10");
            console.printf("volume: %d/10\n", (int)d_.settings.getInt(Setting::Volume));
            break;
        case Cmd::Short:
            d_.settings.setInt(Setting::DimTimeoutS, 5);
            d_.settings.setInt(Setting::OffTimeoutS, 10);
            break;
        case Cmd::Normal:  // one at a time, each below or above the other: this order reaches 30/60 from any pair (test_settings)
            d_.settings.setInt(Setting::DimTimeoutS, 30);
            d_.settings.setInt(Setting::OffTimeoutS, 60);
            d_.settings.setInt(Setting::DimTimeoutS, 30);
            break;
        case Cmd::WifiStatus: wifiStatusCommand(); break;
        case Cmd::WifiAdd: {  // wifi add <ssid>\t<password>: credentials never touch the repo
            int tab = text::indexOf(args, '\t');
            std::string ssid = tab > 0 ? text::sub(args, 0, tab) : args;
            std::string pass = tab > 0 ? text::sub(args, tab + 1) : "";
            std::string error = d_.savedNetworks->add(ssid, pass);
            console.printf("wifi add: %s\n", error.empty() ? "ok" : error.c_str());
            d_.wifi->savedNetworksChanged();
            break;
        }
        case Cmd::WifiIp: wifiIpCommand(args); break;
        case Cmd::WifiServers: {  // wifi dns|ntp <a> [b]
            bool dns = name == "wifi dns";
            size_t space = args.find(' ');
            std::string first = args.substr(0, space), second = space == std::string::npos ? "" : args.substr(space + 1);
            Setting a = dns ? Setting::Dns1 : Setting::Ntp1, b = dns ? Setting::Dns2 : Setting::Ntp2;
            bool ok = d_.settings.setStrings({{a, first}, {b, second}});  // both or neither
            if (!ok) console.printf("wifi %s: %s\n", dns ? "dns" : "ntp", dns ? "an IPv4 address, then a second one if you like" : "a host name or an IPv4 address, then a second one if you like");
            else {
                console.printf("wifi %s: %s %s\n", dns ? "dns" : "ntp", first.c_str(), second.c_str());
                d_.wifi->serversChanged();
            }
            break;
        }
        case Cmd::WifiDnsAlways:
            d_.settings.setBool(Setting::DnsAlways, on);
            d_.wifi->serversChanged();
            break;
        case Cmd::GeminiGet:
            if (!d_.geminiService || !d_.geminiService->fetchToConsole(args.c_str())) console.println("gemini: busy, or unavailable in Safe Mode");
            break;
        case Cmd::GeminiTrust: {  // gemini trust <host> <port> <sha256>: accept a changed certificate
            char host[96] = "", fp[80] = "";
            int port = 1965;
            if (sscanf(args.c_str(), "%95s %d %79s", host, &port, fp) == 3) d_.geminiService->trust(host, port, fp);
            else console.println("gemini trust <host> <port> <sha256>");
            break;
        }
        case Cmd::IrcStart: d_.irc->connect(); break;
        case Cmd::IrcStop: d_.irc->disconnect(); break;
        case Cmd::IrcSay: {  // irc say <buffer index> <text>
            int space = text::indexOf(args, ' ');
            int b = text::toInt(text::sub(args, 0, space));
            std::string said = text::sub(args, space + 1);
            d_.irc->withSession([&](IrcSession& s) { s.input(b, said, d_.clockService->utcNow()); });
            break;
        }
        case Cmd::IrcDump:
            console.printf("irc: status %d, unread %d, heap %u min %u\n", (int)d_.irc->status(), d_.irc->totalUnread(),
                           (unsigned)sys::freeHeap(), (unsigned)sys::minFreeHeap());
            {
                IrcConfig c = d_.irc->draftConfig();  // which login is configured, never the secrets
                console.printf("irc: nick %s, sasl %s, nickserv %s, autojoin %u channels\n", c.nick.c_str(),
                               c.saslUser.empty() || c.saslPassword.empty() ? "off" : "on",
                               c.nickservPassword.empty() ? "off" : "on", (unsigned)c.autojoin.size());
            }
            d_.irc->withSession([](IrcSession& s) {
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

// A line that carries a secret (a console token, the mesh's private key, a password) is never echoed
// into the console, whose backlog a later client reads (Q210, M5 Q306): roro::debug::carriesSecret.

void ConsoleCommands::shellRun(const std::string& line) {
    if (shellLines_.size() < 8) shellLines_.push_back(line);
}

void ConsoleCommands::shellCommands() {
    while (!shellLines_.empty()) {
        std::string line = std::move(shellLines_.front());
        shellLines_.pop_front();
        Console::As as(Console::Origin::Shell);  // what it prints, and what answers it later, is the Shell's
        if (!roro::debug::carriesSecret(line)) console.printf("> %s\n", line.c_str());  // the Shell shows its own, masked
        runCommand(line.c_str(), true);
    }
}

// What a path is, for the Shell to know whether `rm` deserves a question (Q209). With no card
// `rm` says so itself; a card that doesn't answer in time leaves it a file, which is asked about.
ShellApp::Target ConsoleCommands::shellProbe(const std::string& path) {
    if (!d_.storageService->state().present) return ShellApp::Target::Missing;
    ShellApp::Target target = ShellApp::Target::File;
    d_.storageService->runAndWait([&]() {
        card::File f = card::open(path.c_str());
        if (!f) target = ShellApp::Target::Missing;
        else if (f.isDirectory()) target = f.openNextFile() ? ShellApp::Target::FullFolder : ShellApp::Target::EmptyFolder;
    });
    return target;
}

// The entries of a folder that Tab could complete to, for the Shell (issue #67). Read on the storage
// task while the main loop waits, so it is held to what a crowded folder allows: 400 entries looked
// at, 24 given back.
std::vector<std::string> ConsoleCommands::shellList(const std::string& folder, const std::string& prefix, bool& more) {
    std::vector<std::string> names;
    more = false;
    if (!d_.storageService->state().present) return names;
    d_.storageService->runAndWait([&]() {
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

int ConsoleCommands::shellCount(const std::string& pattern, bool& more) { return static_cast<int>(files_.expandGlob(pattern, more).size()); }

void ConsoleCommands::serialCommands() {
    if (uploads_.active()) return uploads_.readBytes();  // raw file bytes, not commands
    while (usb::available() && !uploads_.active()) {  // once `sd put` has started, what follows is the file
        char c = usb::read();
        bool lfOfCrLf = c == '\n' && afterCr_;
        afterCr_ = c == '\r';
        if (lfOfCrLf) continue;
        if (c != '\r' && c != '\n') {
            serialLine_ += c;
            continue;
        }
        runCommand(serialLine_, true);
        serialLine_ = "";
    }
}

void ConsoleCommands::remoteCommands() {
    for (std::string remote; d_.debugConsole->takeCommand(remote);) {
        // So the transcript reads the same on both ends; a secret stays out of it. Some lines with one
        // run from here (wifi add, mesh login, mesh channel add), so the mask matters: the backlog
        // goes to later clients.
        console.printf("> %s\n", roro::debug::withoutSecret(remote).c_str());
        runCommand(remote.c_str());
    }
    debugResumeStep();
    for (std::string alert; d_.debugConsole->takeAlert(alert);)
        d_.bus.publish(Event::notification(alert.c_str(), NotificationLevel::Warning, NotificationSource::Settings));
}

}  // namespace roro
