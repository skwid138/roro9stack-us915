#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "app.h"
#include "app_manager.h"
#include "dialog_model.h"
#include "input_history.h"
#include "line_editor.h"
#include "shell_log.h"

namespace roro {

// The Shell (issue #67): the console's commands on the device's own screen and keyboard. A third
// place to type them, after USB serial and the Debug Console, and trusted like the first: whoever
// holds the device can do all of it in Settings anyway (Q205).
//
// It shows what the console prints while it is open, read from a ring of the console's that exists
// only meanwhile; nothing is kept once the App is left.
class ShellApp : public App {
   public:
    using Run = std::function<void(const std::string& line)>;

    ShellApp(Run run, const char* helpText, AppManager& apps) : run_(std::move(run)), helpText_(helpText), apps_(apps) {}

    void onEnter() override;
    void onExit() override;
    bool onKey(const KeyEvent& e) override;
    bool textEntryActive() const override { return !confirm_; }
    void update(uint32_t nowMs) override;
    void draw(Canvas& c) override;
    void help(std::vector<KeyHelp>& out) const override;

   private:
    void enter(const std::string& line);
    void runNow(const std::string& line);

    Run run_;
    const char* helpText_;
    AppManager& apps_;
    ShellLog log_;
    std::vector<std::string> words_;  // the commands Tab completes: built on entering, from `help`
    LineEditor input_{240};
    InputHistory history_{16};
    std::unique_ptr<DialogModel> confirm_;
    std::string pending_;  // the `rm` being asked about
    uint32_t ringPos_ = 0, seenRevision_ = 0;
    int scroll_ = 0;  // wrapped lines scrolled back from the bottom
    bool open_ = false;
};

}  // namespace roro
