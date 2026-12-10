#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>

// The catalogue of a repeater's remote CLI (M7 step 2, Q477): every command a repeater-v1.19.0 runs for
// an admin (lib/companion/PROTOCOL.md, "The repeater's remote CLI, command by command", Q476), with its
// group in the Repeater Admin App (Q468), how its value is checked before it is sent (Q469), its default
// and presets, what it changes, its Danger handling (Q472) and its RptAdmHelp (Q471). A constant table in
// flash: nothing is built at run time. RepeaterAdminMenu (repeater_admin_menu.h) lists it; the App draws.
namespace roro::rpt {

// The App's groups, in the order it lists them (Q468).
enum class Group : uint8_t { Status, Neighbours, AccessList, Owner, Telemetry, Radio, Forwarding, Adverts, Names, Clock, Gps,
                             Regions, Power, Console, Count };

// What a command's value is, as the repeater parses it (so a value it would refuse is never sent, Q469).
enum class Kind : uint8_t {
    None,        // an action, or a read: nothing to type
    Int,         // a whole number, min..max (or 0 when zeroOk)
    Float,       // a decimal number, min..max
    OnOff,       // on or off
    Word,        // one of `words`
    Text,        // at most max bytes (at least min), none of `words`
    Duration,    // N, Ns, Nm, Nh or Nd, at most max seconds
    Radio,       // MHz,kHz,SF,CR
    TempRadio,   // MHz,kHz,SF,CR,minutes
    Permission,  // <hex key> <permissions>
    Hex,         // min..max hex digits, an even number of them
    Epoch,       // Unix time, seconds
    Region,      // min..max region names, separated by spaces
    Line,        // the Console: any command
};

// What a command changes on the repeater (shown by RptAdmHelp, Q471).
enum class Effect : uint8_t {
    None,         // a read, or nothing kept
    Saved,        // saved on its flash, applies at once
    SavedReboot,  // saved, applies after its next restart
    NotSaved,     // in its RAM only: lost at its next restart (regions: until `region save`)
    Temporary,    // applied for a while, then undone
    Restart,      // it restarts or switches off: no reply comes back
};

// Q472: what the App does before sending.
enum class Danger : uint8_t {
    None,
    Privacy,      // reveals or advertises a position: said in RptAdmHelp, not asked
    Confirm,      // a confirmation that says the consequence, Cancel first
    ConsoleOnly,  // not offered by the App: typed in the Console, with the same confirmation
};

// One row of the App: a command, or a get/set pair. nullptr is "none" for the optional texts, so that an
// empty default (the guest password's) differs from no default at all.
struct Command {
    Group group;
    const char* label;            // the row's name
    const char* get = nullptr;    // the read, sent when the group opens (autoRead) or on request
    const char* set = nullptr;    // the command, `{}` where the value goes (no `{}`: an action)
    Kind kind = Kind::None;
    double min = 0, max = 0;      // Int, Float: the range; Text, Hex: bytes; Duration: seconds; Region: names
    bool zeroOk = false;          // Int: 0 (off) is also taken, below min
    const char* words = nullptr;  // Word: the choices, '|' between; Text: characters refused
    const char* unit = nullptr;   // for RptAdmHelp: "dBm", "hours"...
    const char* def = nullptr;    // upstream's new-install value (Q469); nullptr when a build sets it
    const char* presets = nullptr;  // '|' between
    Effect effect = Effect::None;
    Danger danger = Danger::None;
    const char* consequence = nullptr;  // Danger: the confirmation's sentence
    const char* dangerIf = nullptr;     // Confirm only for this value (`set repeat off`), not for any
    const char* help = nullptr;   // RptAdmHelp's sentence (Q471)
    bool autoRead = false;        // read when its group opens (Q470)
    bool secret = false;          // its value is written **** in the history (Q473)
    bool noReply = false;         // the repeater restarts or swallows it: no reply to wait for
};

// Every command of the catalogue, groups in order.
std::span<const Command> catalog();
// A group's name, as the App lists it.
const char* groupName(Group g);

// The bytes a command may have on air: upstream's companion sends at most 160 (MAX_TEXT_LEN), the
// `xx|` prefix included; a reply over 162 isn't sent at all.
constexpr size_t kMaxCommand = 157;
constexpr size_t kMaxReply = 162;
constexpr size_t kPrefixLength = 3;  // "xx|"

// Checks a value as the repeater would parse it: "" when it may be sent, otherwise why not. `ownKeyHex`,
// this device's public key in hex, refuses a setperm that would lock the device out (Q472).
std::string check(const Command& c, std::string_view value, std::string_view ownKeyHex = {});
// The exact text sent for a value (without the `xx|` prefix): the set template filled, or the action.
std::string build(const Command& c, std::string_view value);
// The choices of the value's list: the words of a Word or OnOff, otherwise the presets.
int presetCount(const Command& c);
std::string_view preset(const Command& c, int i);
// Whether a value may be typed ("Other..."): not for actions, nor where the list is complete.
bool typed(const Command& c);
// The confirmation's sentence when sending `value` needs one (Q472), otherwise "".
std::string danger(const Command& c, std::string_view value);
// RptAdmHelp (Q471): the command, its range and default, the help sentence and what it changes; lines
// separated by '\n'.
std::string help(const Command& c);

// A command typed in the Console: the entry it would run on the repeater, as the repeater matches it
// (leading spaces skipped, keys by prefix), and the value given. `command`: matched by its command (set,
// or an action), not by its read. nullptr when no entry is it.
const Command* match(std::string_view typed, std::string_view* value = nullptr, bool* command = nullptr);

// A reply, without its prefix: what it says.
struct Reply {
    enum class Kind : uint8_t { Value, Done, Error } kind = Kind::Done;
    std::string text;  // Value: what follows "> "; otherwise the reply as it came
};
Reply parseReply(std::string_view text);
// Splits a reply's `xx|` prefix off; false when it has none.
bool splitPrefix(std::string_view reply, std::string_view& prefix, std::string_view& rest);

// Q473: passwords in the history. The command with its secret written ****; and a reply to it (a
// prefix kept), "password now: …" and "> …" masked. A reply alone is masked when it is "password now:".
std::string maskCommand(std::string_view command);
std::string maskReply(std::string_view command, std::string_view reply);

}  // namespace roro::rpt
