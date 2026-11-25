#pragma once
// Dev aid: commands to drive the device without the keyboard, from USB serial, the Debug Console or the
// Shell App. The command table (lib/debug/src/command_table.h) says which command a line is; each has its
// `case` in console_commands.cpp. Some answers come later, from the main loop: the step functions print them.

#include <atomic>
#include <cstdint>
#include <deque>
#include <string>
#include <vector>

#include "apps/shell_app.h"
#include "ipv4.h"
#include "key_event.h"
#include "platform/console.h"
#include "task_stats.h"

namespace roro {

struct Device;
class FileQueue;
class SystemDialogs;
class Uploads;

class ConsoleCommands {
   public:
    using PressKey = void (*)(const KeyEvent& e);  // `key`: as if pressed on the keyboard
    ConsoleCommands(Device& device, Uploads& uploads, FileQueue& files, const SystemDialogs& dialogs, PressKey pressKey)
        : d_(device), uploads_(uploads), files_(files), dialogs_(dialogs), pressKey_(pressKey) {}

    // Where the commands come from, each pass of the main loop.
    void serialCommands();
    void remoteCommands();
    void shellCommands();
    // The answers that print later.
    void tasksStep();
    void helpStep();
    void screenshotStep();
    void ipTrialStep();
    void updateStep();
    void printListingWhenReady();

    // Fn+p (issue #83) takes its screenshot here too, at once.
    void screenshotNow(Console::Origin from);

    // What the Shell App asks (issue #67).
    void shellRun(const std::string& line);
    ShellApp::Target shellProbe(const std::string& path);
    std::vector<std::string> shellList(const std::string& folder, const std::string& prefix, bool& more);
    int shellCount(const std::string& pattern, bool& more);

   private:
    void runCommand(std::string line, bool fromSerial = false);
    void printReleases(bool list);
    void updateCommand(const std::string& args);
    void saveScreenshot();
    void sshCommand(const std::string& arg);
    void scpCommand(const std::string& arg);
    void vpnCommand(const std::string& arg);
    void debugResumeStep();
    void debugCommand(const std::string& args, bool fromSerial);
    void startNoiseTest(const std::string& which);
    void playCommand(const std::string& args);
    void keyCommand(std::string k);
    void wifiStatusCommand();
    void wifiIpCommand(std::string rest);

    Device& d_;
    Uploads& uploads_;
    FileQueue& files_;
    const SystemDialogs& dialogs_;
    PressKey pressKey_;

    // Who asked for each reply that is printed later (Console::Origin): the Shell sees its own, only.
    Console::Origin listingFrom_{}, updateFrom_{}, tasksFrom_{}, helpFrom_{};
    bool listingWanted_ = false;  // `sd list`: printed when the Storage Service has it

    // `wifi ip ... try <seconds>`: a trial IP setting that reverts unless `wifi ip keep` arrives, so a
    // wrong address tried over Wi-Fi doesn't cut the device off for good.
    struct IpTrial {
        bool active = false;
        uint32_t untilMs = 0;
        std::string ssid;
        bool wasFixed = false;
        net::FixedIp was;
    };
    IpTrial ipTrial_;

    // `tasks`: the first sample, and when to take the second and print.
    std::vector<TaskSample> tasksBefore_;
    uint32_t tasksTotal_ = 0, tasksDueMs_ = 0;
    bool tasksPending_ = false;
    uint32_t tasksPasses_ = 0;
    // `mem mark`: free memory and the largest block then, and the smallest largest block since, sampled each pass of
    // the loop (TLS needs a 17 KB block, tls_room.h); the lowest free memory is the heap's own (local minimum).
    struct MemMark {
        bool on = false;
        uint32_t free = 0, largest = 0, smallestLargest = 0;
    };
    MemMark memMark_;

    // `update ...`: the project's releases on Gitea (R1, #6). The answers come from the Update Service's
    // task a moment later; updateStep() prints them.
    int updateWatch_ = 0;  // 1: a check, 2: a list, 3: a probe

    // `help` is about 6 KB, more than the console's ring (4 KB) the Debug Console reads from: printed at once,
    // it overwrote its own command's echo before the console's task sent it, and rdbg.py never saw it run. So
    // a whole line at a time, up to 1 KB, each main-loop pass.
    size_t helpAt_ = std::string::npos;

    // `screenshot [seconds]` (issue #67, Q209): the frame as it is composed, as a PNG on the card. The
    // pause is for getting to the screen you want: from the Shell, "now" is always the Shell.
    bool shotPending_ = false;
    Console::Origin shotFrom_{};
    uint32_t shotDueMs_ = 0;
    std::atomic<bool> shotSaved_{false};

    // `debug off <seconds>`: the console closes and comes back by itself. It can't open itself wider
    // that way (it was on, with the same token), and it's how its closing and reopening is tested from afar.
    bool debugResumes_ = false;
    uint32_t debugResumeMs_ = 0;

    // What the Shell App runs (issue #67): trusted like USB serial (Q205), and echoed into the console so
    // that a session reads the same from afar, except a token being set (Q210).
    //
    // The App only hands the line over: it is run from the main loop, like the consoles' commands, not
    // from inside the key handler. Run from there, `rm` on a folder overflowed the main loop's stack
    // (a key from the Debug Console, the App manager, the Shell, then runCommand a second time and
    // printf under all of it): the loop has under 2 KB of stack to spare.
    std::deque<std::string> shellLines_;

    // USB serial's line so far. A line ends at LF, CR or CR LF: most terminals send a bare CR for Enter.
    std::string serialLine_;
    bool afterCr_ = false;
};

}  // namespace roro
