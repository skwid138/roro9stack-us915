#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "app.h"
#include "app_manager.h"
#include "question.h"
#include "input_history.h"
#include "line_editor.h"
#include "shell_log.h"

namespace roro {

// The Shell (issue #67): the console's commands on the device's own screen and keyboard. A third
// place to type them, after USB serial and the Debug Console, and trusted like the first: whoever
// holds the device can do all of it in Settings anyway (Q205).
//
// It shows the replies to its own commands, and only those unless asked otherwise (Q206): the
// console knows who each line was printed for (Console::Origin) and fills a ring that exists only
// while the App is open. Nothing is kept once it is left.
class ShellApp : public App {
   public:
    using Run = std::function<void(const std::string& line)>;
    // What `rm` is pointed at: it decides whether the Shell asks first.
    enum class Target { Missing, File, EmptyFolder, FullFolder };
    using Probe = std::function<Target(const std::string& path)>;
    // A folder's entries that start with `prefix`, whatever their case, a folder's with a slash at its
    // end: what Tab completes a path from. `more` when there were too many to give them all.
    using List = std::function<std::vector<std::string>(const std::string& folder, const std::string& prefix, bool& more)>;
    // How many names a pattern matches (/notes/*.txt), for the question `rm` asks; `more` past the limit.
    using Count = std::function<int(const std::string& pattern, bool& more)>;

    ShellApp(Run run, Probe probe, List list, Count count, const char* helpText, AppManager& apps)
        : run_(std::move(run)), probe_(std::move(probe)), list_(std::move(list)), count_(std::move(count)), helpText_(helpText), apps_(apps) {}

    // `scp` asking for a password: while asking() is true, the next line typed is masked and goes to
    // answer() instead of the console; leaving the Shell calls abort().
    std::function<bool()> asking;
    std::function<void(const std::string&)> answer;
    std::function<void()> abort;

    void onEnter() override;
    void onExit() override;
    bool onKey(const KeyEvent& e) override;
    bool textEntryActive() const override { return !confirm_.open(); }
    void update(uint32_t nowMs) override;
    void draw(Canvas& c) override;
    void help(std::vector<KeyHelp>& out) const override;

   private:
    void enter(const std::string& line);
    void runNow(const std::string& line);

    Run run_;
    Probe probe_;
    List list_;
    Count count_;
    const char* helpText_;
    AppManager& apps_;
    ShellLog log_;
    std::string ownHelp_;  // the Shell's own commands and the keys `key` takes, in the form of `help`'s text
    LineEditor input_{240};
    InputHistory history_{16};
    Question<> confirm_;  // run the `rm` in pending_?
    std::string pending_, question_;  // the `rm` being asked about, and what's asked
    uint32_t ringPos_ = 0, seenRevision_ = 0;
    int scroll_ = 0;  // wrapped lines scrolled back from the bottom
    bool open_ = false;
    bool password_ = false;  // the line being typed is a password
};

}  // namespace roro
