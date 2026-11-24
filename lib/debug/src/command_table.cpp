#include "command_table.h"

#include <cstring>

namespace roro::debug {

// One line each: site/tools/gen_dev_docs.py reads the Safe Mode ones from here.
const CommandSpec kCommands[] = {
    {"help", Cmd::Help, Args::None, true},
    {"ping", Cmd::NetTool, Args::Optional, false},
    {"nslookup", Cmd::NetTool, Args::Optional, false},
    {"port", Cmd::NetTool, Args::Optional, false},
    {"traceroute", Cmd::NetTool, Args::Optional, false},
    {"tls", Cmd::NetTool, Args::Optional, false},
    {"ntp", Cmd::NetTool, Args::Optional, false},
    {"ifconfig", Cmd::NetTool, Args::None, false},
    {"arp", Cmd::NetTool, Args::None, false},
    {"netstat", Cmd::NetTool, Args::None, false},
    {"cancel", Cmd::Cancel, Args::None, false},
    {"uname", Cmd::Uname, Args::Optional, true},
    {"scp", Cmd::Scp, Args::Required, false},
    {"ssh", Cmd::Ssh, Args::Optional, false},
    {"vpn", Cmd::Vpn, Args::Optional, false},
    {"debug", Cmd::Debug, Args::Required, true},
    {"screenshot", Cmd::Screenshot, Args::Optional, false},
    {"coredump get", Cmd::RdbgOnly, Args::None, true},
    {"reset", Cmd::RdbgOnly, Args::None, false},
    {"get", Cmd::RdbgOnly, Args::Required, false},
    {"put", Cmd::RdbgOnly, Args::Required, false},
    {"quit", Cmd::RdbgOnly, Args::None, false},
    {"info", Cmd::Info, Args::None, true},
    {"loop spin on", Cmd::LoopSpin, Args::None, false},
    {"loop spin off", Cmd::LoopSpin, Args::None, false},
    {"tasks", Cmd::Tasks, Args::None, true},
    {"mem mark", Cmd::MemMark, Args::None, false},
    {"mem peak", Cmd::MemPeak, Args::None, false},
    {"net", Cmd::Net, Args::None, true},
    {"reboot", Cmd::Reboot, Args::None, true},
    {"boot other", Cmd::BootOther, Args::None, true},
    {"log level", Cmd::LogLevel, Args::Required, true},
    {"update", Cmd::Update, Args::Required, false},
    {"install", Cmd::Install, Args::Required, false},
    {"cp", Cmd::FileOp, Args::Required, false},
    {"mv", Cmd::FileOp, Args::Required, false},
    {"rm", Cmd::FileOp, Args::Required, false},
    {"mkdir", Cmd::FileOp, Args::Required, false},
    {"du", Cmd::FileOp, Args::Required, false},
    {"ls", Cmd::Ls, Args::Optional, false},
    {"cat", Cmd::Cat, Args::Required, false},
    {"sd fill", Cmd::SdFill, Args::Required, false},
    {"sd put", Cmd::SdPut, Args::Required, false},
    {"sd card", Cmd::SdCard, Args::None, false},
    {"sd list", Cmd::SdList, Args::None, false},
    {"log", Cmd::Log, Args::Required, false},
    {"lora probe", Cmd::LoraProbe, Args::None, false},
    {"lora status", Cmd::LoraStatus, Args::None, false},
    {"lora rx on", Cmd::LoraRx, Args::None, false},
    {"lora rx off", Cmd::LoraRx, Args::None, false},
    {"lora preset", Cmd::LoraPreset, Args::Required, false},
    {"lora custom", Cmd::LoraCustom, Args::Required, false},
    {"lora sweep on", Cmd::LoraSweep, Args::Optional, false},
    {"lora sweep off", Cmd::LoraSweep, Args::None, false},
    {"lora sweep dump", Cmd::LoraSweep, Args::None, false},
    {"lora capture start", Cmd::LoraCapture, Args::None, false},
    {"lora capture stop", Cmd::LoraCapture, Args::None, false},
    {"lora inject", Cmd::LoraInject, Args::Required, false},
    {"lora tx", Cmd::LoraTx, Args::Required, false},
    {"lora noise test", Cmd::LoraNoiseTest, Args::Optional, false},
    {"lora noise report", Cmd::LoraNoiseReport, Args::None, false},
    {"ble status", Cmd::BleStatus, Args::None, false},
    {"ble on", Cmd::BleOn, Args::None, false},
    {"ble off", Cmd::BleOff, Args::None, false},
    {"ble forget", Cmd::BleForget, Args::None, false},
    {"mesh status", Cmd::MeshStatus, Args::None, false},
    {"mesh nodes", Cmd::MeshNodes, Args::None, false},
    {"mesh channels", Cmd::MeshChannels, Args::None, false},
    {"mesh rx on", Cmd::MeshRx, Args::None, false},
    {"mesh rx off", Cmd::MeshRx, Args::None, false},
    {"mesh on", Cmd::MeshOnOff, Args::None, false},
    {"mesh off", Cmd::MeshOnOff, Args::None, false},
    {"mesh send on", Cmd::MeshSendMode, Args::None, false},
    {"mesh send off", Cmd::MeshSendMode, Args::None, false},
    {"mesh send", Cmd::MeshSend, Args::Required, false},
    {"mesh dm", Cmd::MeshDm, Args::Required, false},
    {"mesh dms", Cmd::MeshDms, Args::None, false},
    {"mesh login", Cmd::MeshLogin, Args::Required, false},
    {"mesh advert", Cmd::MeshAdvert, Args::Optional, false},
    {"mesh key", Cmd::MeshKey, Args::None, false},
    {"mesh key export", Cmd::MeshKeyExport, Args::None, false},
    {"mesh key import", Cmd::MeshKeyImport, Args::Required, false},
    {"mesh channel add", Cmd::MeshChannelAdd, Args::Required, false},
    {"mesh channel remove", Cmd::MeshChannelRemove, Args::Required, false},
    {"gnss status", Cmd::GnssStatus, Args::None, false},
    {"gnss restart", Cmd::GnssRestart, Args::None, false},
    {"gnss track start", Cmd::GnssTrack, Args::None, false},
    {"gnss track stop", Cmd::GnssTrack, Args::None, false},
    {"gnss nmea on", Cmd::GnssNmea, Args::None, false},
    {"gnss nmea off", Cmd::GnssNmea, Args::None, false},
    {"gnss send", Cmd::GnssSend, Args::Required, false},
    {"gnss quiet on", Cmd::GnssQuiet, Args::None, false},
    {"gnss quiet off", Cmd::GnssQuiet, Args::None, false},
    {"imu", Cmd::Imu, Args::None, false},
    {"crash", Cmd::Crash, Args::None, true},
    {"crash abort", Cmd::CrashAbort, Args::None, true},
    {"crash wdt", Cmd::CrashWdt, Args::None, true},
    {"coredump erase", Cmd::CoredumpErase, Args::None, true},
    {"led", Cmd::Led, Args::Required, false},
    {"burst", Cmd::Burst, Args::None, false},
    {"key", Cmd::Key, Args::Required, false},
    {"theme", Cmd::Theme, Args::Optional, false},
    {"sound on", Cmd::Sound, Args::None, false},
    {"sound off", Cmd::Sound, Args::None, false},
    {"volume", Cmd::Volume, Args::Optional, false},
    {"notifications", Cmd::Notifications, Args::Optional, false},
    {"todo", Cmd::Todo, Args::None, false},
    {"reminders", Cmd::Reminders, Args::None, false},
    {"remind", Cmd::Remind, Args::Required, false},
    {"play", Cmd::Play, Args::Optional, false},
    {"short", Cmd::Short, Args::None, false},
    {"normal", Cmd::Normal, Args::None, false},
    {"wifi status", Cmd::WifiStatus, Args::None, true},
    {"wifi add", Cmd::WifiAdd, Args::Required, true},
    {"wifi ip", Cmd::WifiIp, Args::Required, false},
    {"wifi dns", Cmd::WifiServers, Args::Required, false},
    {"wifi ntp", Cmd::WifiServers, Args::Required, false},
    {"wifi dns always on", Cmd::WifiDnsAlways, Args::None, false},
    {"wifi dns always off", Cmd::WifiDnsAlways, Args::None, false},
    {"gemini get", Cmd::GeminiGet, Args::Required, false},
    {"gemini trust", Cmd::GeminiTrust, Args::Required, false},
    {"irc start", Cmd::IrcStart, Args::None, false},
    {"irc stop", Cmd::IrcStop, Args::None, false},
    {"irc dump", Cmd::IrcDump, Args::None, false},
    {"irc say", Cmd::IrcSay, Args::Required, false},
};
const size_t kCommandCount = sizeof(kCommands) / sizeof(kCommands[0]);

const char* const kCommandHelp =
    "info              firmware, uptime, memory, Wi-Fi, app slots\n"
    "tasks             FreeRTOS tasks over the next second: state, priority, free stack, CPU share\n"
    "mem mark          from now on, the lowest free memory and the smallest largest block\n"
    "mem peak          since `mem mark`: the lowest free memory, what it cost, the smallest largest block\n"    "net               bytes each network service has read and written since boot\n"
    "reboot            restart\n"
    "boot other        restart into the other app slot (manual Rollback)\n"
    "log level <0-5>   ESP-IDF log level (0 none ... 5 verbose)\n"
    "ls [folder] | du <path> | mkdir <path> | rm [-r] [-f] <path> | cp [-f] <from> <to> | mv [-f] <from> <to> | cancel   the SD card, with the Storage App's rules (rm -r for a folder; -f: the Shell doesn't ask; * and ? in a name: /notes/*.txt)\n"
    "screenshot [seconds]   the screen as a PNG in /screenshots on the card, now or after a pause\n"
    "lora probe | lora status | lora rx on|off | lora preset <name>   the LoRa radio, receive only; a Meshtastic preset (LongFast...) or MeshCore\n"
    "mesh status | mesh nodes | mesh channels | mesh rx on|off | mesh on|off   the MeshCore mesh, receive only\n"
    "mesh channel add #name | mesh channel add <name><TAB><32 hex digits> | mesh channel remove <name>\n"
    "mesh send on|off    Settings > Mesh: Sending (the region confirmed), or Listening\n"
    "mesh advert [flood]   this device's advert: zero-hop (direct neighbours), or flood (every repeater passes it on)\n"
    "mesh send <channel number> <text> | mesh dm <key's start or name> <text> | mesh dms   messages, sent and kept\n"
    "mesh login <key's start or name> [password]   a room (the password kept when none is given)\n"
    "mesh key | mesh key export | mesh key import <hex>   the device's MeshCore key (export and import: USB only)\n"
    "ble status | ble on|off | ble forget   Bluetooth and the MeshCore app: the link, the phone, the frames; forget the bonded phone\n"
    "lora capture start|stop   a LoRa Capture to /captures/lora (pcap, LoRaTap)\n"
    "lora sweep on [from MHz] [to MHz] [step kHz] | lora sweep off | lora sweep dump   RSSI across a band (863 870 100)\n"
    "lora custom <MHz> <BW kHz> <SF> <CR 5-8> <sync hex> [preamble]   e.g. 868.1 125 7 5 34 8 (LoRaWAN)\n"
    "gnss quiet on|off   pause the GNSS receiver while the LoRa radio listens (it costs the radio 8 dB)\n"
    "imu                 what the motion sensor reads: g on its three axes, then degrees a second\n"
    "led <r> <g> <b> | led off   light the LED in a colour (0-255 each), the backlight at 100% while it is lit\n"
    "gnss status | gnss restart | gnss track start|stop | gnss nmea on|off | gnss send <sentence without $ and checksum>\n"
    "crash             the last crash: firmware, reason, task, backtrace\n"
    "coredump erase    forget the core dump in flash\n"
    "key <name|char>   press a key: up down left right select back home del tab space help shot voldown volup playpause, or one character; ctrl- alt- shift- before it (key ctrl-down)\n"
    "wifi status | wifi add <ssid><TAB><password>\n"
    "wifi ip <ssid> dhcp | wifi ip <ssid> <address>/<prefix> [gateway]   a Saved Network's IP setting\n"
    "wifi dns <a> [b] | wifi dns always on|off | wifi ntp <a> [b]   DNS and NTP servers\n"
    "gemini get <url>  fetch a Gemini page and report header, size, certificate, heap\n"
    "gemini trust <host> <port> <sha256>   accept a capsule's changed certificate\n"
    "irc start | irc stop | irc dump | irc say <buffer> <text>\n"
    "install <path.ota>   Update from SD\n"
    "update check | update list | update status | update install <tag>   the project's releases on Gitea\n"
    "sd put <card path> <size> <sha256>   (USB serial) a file onto the card, its bytes following: scripts/sd_put.sh speaks it\n"
    "sd card | sd list | cat <path> | log <text> | burst | sound on|off | volume [0-10] | theme [0-6] [light|dark] | short | normal\n"
    "play <path> | play [status] | play pause | play stop | play next | play prev | play resume | play seek <+-seconds>   the Player\n"
    "notifications | notifications clear   this session's Notifications, newest first, or none\n"
    "todo   the ToDo lists, with how many items of each are checked\n"
    "reminders | remind <minutes> <name>   the Reminders, or a new one that many minutes from now\n"
    "Irc | Wifi | Gnss | Gemini | Lora | Storage | Notes | Shell | System | Settings   open that App: a capital letter is an App, not a command\n"
    "ping <host> [count] [size] | nslookup <name> [server] | port <host> <port> | traceroute <host> | cancel   is it there, does its name resolve, is its port open, which way; one at a time\n"
    "tls <host> [port] | ntp [server]   a TLS handshake: who the certificate is for, by whom, until when, and whether this device trusts it; a time server's clock against this one\n"
    "ifconfig | arp | netstat   the interfaces (Wi-Fi and the VPN), their addresses, the default route and the DNS servers; the neighbours heard; what listens and what is connected\n"
    "uname   the firmware, its version and the chip it is built for\n"
    "scp [-f] [-P port] <file on the card> user@host:path | scp [-f] [-P port] user@host:path <file on the card>   one file over SSH, with this device's key or, in the Shell, a password, to a server the SSH App already trusts; -f replaces a file on the card; `cancel` stops it\n"
    "ssh user@host[:port] | ssh status | ssh stop   a terminal on another machine, in the SSH App; the password is asked there, never here\n"
    "vpn status | vpn up [seconds] | vpn down | vpn import [path] | vpn forget | vpn auto on|off   the WireGuard tunnel (Settings > Network > VPN); import reads /vpn/wg0.conf; with seconds, it goes down by itself\n"
    "debug status | debug off [seconds]   the Debug Console over Wi-Fi (Settings > System > Debug Console); with seconds, it comes back\n"
    "debug on | debug token <16 to 64 characters> | debug token new   (USB serial only) switch it on, set its token\n"
    "crash abort | crash wdt   crash on purpose: abort(), or a main loop that never yields (to test crash reports and Safe Mode)\n"
    "wifi ip ... try <seconds> | wifi ip keep   a trial IP setting: back to the previous one unless kept\n"
    "loop spin on|off  make the main loop spin without resting, to compare load and radio noise\n"
    "lora noise test [gnss|quiet] | lora noise report   Sweep under one changed condition at a time (Wi-Fi goes off for a moment)\n"
    "lora inject <hex> [rssi] [snr]   a packet into the LoRa Scanner as if received (nothing is sent)\n"
    "lora tx <hex>       sends a packet on the mesh, as it is: Mesh Sending, MeshCore's setting, within the hour's airtime\n"
    "sd fill <folder> <count>   makes that many small files there, to test a crowded folder\n"
    "coredump get      (Debug Console only) send the raw core dump: use scripts/rdbg.py coredump\n"
    "reset             (Debug Console only) restart at once, even if the main loop is stuck\n"
    "get <path> | put <path> <size> <sha256> | screenshot   (Debug Console only) binary, see rdbg.py: there, a bare `screenshot` sends the screen instead of saving it\n"
    "quit              close the Debug Console connection\n"
    ;

namespace {
std::string trimmed(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}
}  // namespace

ParsedCommand parseCommand(const std::string& raw) {
    std::string line = trimmed(raw);
    ParsedCommand best, near;
    size_t bestLength = 0, nearLength = 0;
    for (size_t i = 0; i < kCommandCount; i++) {
        const CommandSpec& c = kCommands[i];
        size_t n = std::strlen(c.name);
        bool exact = line.size() == n && line.compare(0, n, c.name) == 0;
        bool withWords = line.size() > n && line.compare(0, n, c.name) == 0 && (line[n] == ' ' || line[n] == '\t');
        if (!exact && !withWords) continue;
        std::string args = exact ? "" : trimmed(line.substr(n));
        ParsedCommand::Result r = ParsedCommand::Result::Ok;
        if (c.args == Args::None && !args.empty()) r = ParsedCommand::Result::NoArgsWanted;
        if (c.args == Args::Required && args.empty()) r = ParsedCommand::Result::ArgsNeeded;
        if (r == ParsedCommand::Result::Ok) {
            if (n > bestLength) best = {r, &c, args}, bestLength = n;
        } else if (n > nearLength) {
            near = {r, &c, ""}, nearLength = n;
        }
    }
    return best.spec ? best : near;
}

std::string commandProblem(const ParsedCommand& p, const std::string& line) {
    switch (p.result) {
        case ParsedCommand::Result::Ok: return "";
        case ParsedCommand::Result::NoArgsWanted: return std::string(p.spec->name) + ": nothing goes after it (`help` shows each command's form)";
        case ParsedCommand::Result::ArgsNeeded: return std::string(p.spec->name) + ": what? (`help` shows each command's form)";
        case ParsedCommand::Result::Unknown: break;
    }
    std::string word = trimmed(line);
    word = word.substr(0, word.find(' '));
    return "unknown command `" + word + "`: `help` lists them";
}

}  // namespace roro::debug
