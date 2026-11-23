#include "setup_wizard.h"

#include "choices.h"

namespace roro {

SetupWizard::SetupWizard(Settings& settings, std::string defaultLongName)
    : settings_(settings), longName_(std::move(defaultLongName)) {}

int SetupWizard::choiceCount() const {
    if (step_ == Step::Region) return sizeof(kRegions) / sizeof(kRegions[0]);
    if (step_ == Step::Timezone) return sizeof(kTimezones) / sizeof(kTimezones[0]);
    return 0;
}

std::string SetupWizard::choiceLabel(int i) const {
    return step_ == Step::Region ? kRegions[i].label : kTimezones[i].label;
}

int SetupWizard::selectedChoice() const { return step_ == Step::Region ? region_ : timezone_; }

void SetupWizard::selectChoice(int i) {
    if (i < 0 || i >= choiceCount()) return;
    (step_ == Step::Region ? region_ : timezone_) = i;
}

void SetupWizard::enter(Step step) {
    step_ = step;
    error_.clear();
    if (step == Step::LongName) {
        editor_ = LineEditor(39);
        editor_.setText(longName_);
    }
}

bool SetupWizard::next() {
    switch (step_) {
        case Step::Welcome: enter(Step::LongName); return true;
        case Step::LongName:
            if (editor_.text().empty()) {
                error_ = "Please enter a name";
                return false;
            }
            longName_ = editor_.text();
            enter(Step::Region);
            return true;
        case Step::Region: enter(Step::Timezone); return true;
        case Step::Timezone: enter(Step::Done); return true;
        case Step::Done:
            save();
            finished_ = true;
            return true;
    }
    return false;
}

void SetupWizard::back() {
    switch (step_) {
        case Step::LongName: longName_ = editor_.text(); enter(Step::Welcome); break;
        case Step::Region: enter(Step::LongName); break;
        case Step::Timezone: enter(Step::Region); break;
        case Step::Done: enter(Step::Timezone); break;
        case Step::Welcome: break;
    }
}

void SetupWizard::save() {
    settings_.setString(Setting::LongName, longName_);
    settings_.setString(Setting::Region, kRegions[region_].value);
    settings_.setString(Setting::Timezone, kTimezones[timezone_].value);
    settings_.setBool(Setting::RegionConfirmed, true);
    settings_.setBool(Setting::SetupDone, true);
}

}  // namespace roro
