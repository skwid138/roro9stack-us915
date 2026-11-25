#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

// The console's commands, as one table (architecture review, finding #2): their names, the words they take
// after them, whether they run in Safe Mode, and what `help` prints. Over USB serial, the Debug Console and
// the Shell alike. src/console_commands.cpp runs them, one `case` for each Cmd: the compiler then says when
// one has none.
// site/tools/gen_dev_docs.py reads kCommandHelp and the Safe Mode flags from command_table.cpp.
namespace roro::debug {

enum class Cmd : uint8_t {
    Help, NetTool, Cancel, Uname, Scp, Ssh, Vpn, Debug, Screenshot, RdbgOnly,
    Info, LoopSpin, Tasks, MemMark, MemPeak, Net, Reboot, BootOther, LogLevel, Update, Install,
    FileOp, Ls, Cat, SdFill, SdPut, SdCard, SdList, Log,
    LoraProbe, LoraStatus, LoraRx, LoraPreset, LoraCustom, LoraSweep, LoraCapture, LoraInject, LoraTx,
    LoraNoiseTest, LoraNoiseReport,
    BleStatus, BleOn, BleOff, BleForget,
    MeshStatus, MeshNodes, MeshChannels, MeshRx, MeshOnOff, MeshSendMode, MeshSend, MeshDm, MeshDms, MeshLogin,
    MeshAdvert, MeshKey, MeshKeyExport, MeshKeyImport, MeshChannelAdd, MeshChannelRemove,
    GnssStatus, GnssRestart, GnssTrack, GnssNmea, GnssSend, GnssQuiet, Imu,
    Crash, CrashAbort, CrashWdt, CoredumpErase,
    Led, Burst, Key, Theme, Sound, Volume, Play, Notifications, Todo, Reminders, Remind, Short, Normal,
    WifiStatus, WifiAdd, WifiIp, WifiServers, WifiDnsAlways,
    GeminiGet, GeminiTrust,
    IrcStart, IrcStop, IrcDump, IrcSay,
};

// What may follow a command's name: nothing, words if you like, or words it can't do without.
enum class Args : uint8_t { None, Optional, Required };

struct CommandSpec {
    const char* name;  // one or more words: "mesh send on"
    Cmd cmd;
    Args args;
    bool safeMode;  // runs in Safe Mode too (ADR 0005)
};

extern const CommandSpec kCommands[];
extern const size_t kCommandCount;
extern const char* const kCommandHelp;  // what `help` prints

struct ParsedCommand {
    enum class Result : uint8_t { Ok, Unknown, NoArgsWanted, ArgsNeeded };
    Result result = Result::Unknown;
    const CommandSpec* spec = nullptr;  // Ok: the command; NoArgsWanted, ArgsNeeded: the one meant
    std::string args;                   // Ok: what follows the name, spaces around it gone
};

// The command a line is: the longest name that the line is, or starts with and then a space, and whose
// Args the rest suits. "mesh send on" is that command; "mesh send 0 hello" is `mesh send` with "0 hello";
// so is "mesh send on hello", `mesh send on` taking nothing after it. The line is taken trimmed.
ParsedCommand parseCommand(const std::string& line);

// What to answer a line that isn't Ok: "unknown command `x`: `help` lists them", and so on. "" when Ok.
std::string commandProblem(const ParsedCommand& parsed, const std::string& line);

}  // namespace roro::debug
