#pragma once

#include <string>
#include <vector>

#include "settings.h"

namespace roro {

// What the Settings App lists: the groups first, then, with one open, a row per user-facing setting
// of that group (plus sub-pages), with readable values, choice lists and validation messages.
// Rendering and navigation live in the App. Every index is into what is listed now.
class SettingsMenu {
   public:
    enum class Row { LongName, ShortName, Region, Timezone, Brightness, DimTimeout, OffTimeout, Launcher, Theme, ThemeLight, Sound, Gnss, GnssQuiet, Mesh, MeshSound, MeshPosition, Coordinates, ProbeMacs, Wifi, Bluetooth, CheckUpdates, InstallUpdates, Firmware, Vpn, DebugConsole, About,
                     GroupDevice, GroupDisplay, GroupPosition, GroupNetwork, GroupSystem };
    enum class Kind { Text, Choice, Toggle, Slider, Page, Group };

    explicit SettingsMenu(Settings& settings) : settings_(settings) {}

    // The groups are listed until one is opened; close() lists them again.
    bool open(int i);                // false when row i isn't a group
    bool close();                    // false when the groups were listed already
    bool inGroup() const { return group_ >= 0; }
    std::string title() const;       // the open group's name, or ""
    int groupIndex() const { return lastGroup_; }  // where the group last opened is among the groups
    // Opens the group a row is in, and says where the row is in it. False for a row there isn't.
    bool reveal(Row r, int& index);

    int count() const;
    Row row(int i) const;
    Kind kind(int i) const;
    std::string label(int i) const;
    std::string value(int i) const;

    // Choice rows
    std::vector<std::string> choices(int i) const;
    int currentChoice(int i) const;  // -1 if the current value isn't one of the choices
    std::string choose(int i, int choice);  // empty on success, otherwise why it was refused

    // Toggle and Slider rows
    void toggle(int i);
    void adjust(int i, int direction);

    // Text rows
    int maxBytes(int i) const;
    std::string setText(int i, const std::string& text);  // empty on success, otherwise why

   private:
    Settings& settings_;
    int group_ = -1, lastGroup_ = 0;
};

}  // namespace roro
