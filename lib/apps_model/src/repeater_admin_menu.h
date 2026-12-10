#pragma once

#include <cstdint>
#include <deque>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "repeater_answers.h"
#include "repeater_catalog.h"

namespace roro {

// What the Repeater Admin App lists and sends (M7 step 2, Q467-Q477), as SettingsMenu is for Settings:
// the groups first, then, with one open, a row per catalogue command of that group, its value and state,
// its choices (the default, the presets, "Other..."), its RptAdmHelp and its Danger confirmation. Every
// index is into what is listed now. Drawing, keys, the login and the mesh are the App's.
//
// One command is outstanding at a time (Q470): opening a group queues its reads; next() gives what to send
// and holds it until its reply(), answer(), timeout() or refused(). A CLI command goes with a 2-character
// `xx|` prefix the menu allocates, which the repeater copies into its reply, so a reply is matched by it;
// a late reply to one that timed out still fills its row. Nothing is retried by itself (Q475). Values are
// kept for the session; reading again is asked for (reread).
class RepeaterAdminMenu {
   public:
    enum class State : uint8_t {
        Unknown,   // never read
        Reading,   // its read is queued or out
        Sending,   // a change or an action is queued or out
        Value,     // read, or the last reply
        NoAnswer,  // nothing came in time (Q475): Enter sends it again
        Error,     // the repeater's error, or why it couldn't go
        Sent,      // gone, with no reply to wait for (a restart)
    };
    // What the group's page asks with a binary request (Q468).
    enum class Request : uint8_t { None, Status, Telemetry, AccessList, Neighbours, Owner };

    // `ownKey`: this device's 32-byte public key, so that setperm never locks it out (Q472).
    // `firstPrefix`: where the prefixes start (random, so that a reply to an earlier session isn't taken).
    explicit RepeaterAdminMenu(const uint8_t* ownKey, uint16_t firstPrefix = 0);

    // Groups and rows, as SettingsMenu.
    bool open(int i);  // queues the group's request and the reads of its rows never read; false if no group
    bool close();      // the group's queued reads are dropped
    bool inGroup() const { return group_ >= 0; }
    std::string title() const;
    int groupIndex() const { return lastGroup_; }
    int count() const;
    std::string label(int i) const;
    const rpt::Command* command(int i) const;  // nullptr for a group
    std::string value(int i) const;            // a secret's as ****, "(empty)" when empty
    State state(int i) const;
    std::string error(int i) const;            // State Error: why

    // Enter on a row: an action runs (run); a row with a value lists choices. The first is "Default: x"
    // when it has one, then the presets, then "Other..." where a value may be typed.
    std::vector<std::string> choices(int i) const;
    int currentChoice(int i) const;      // -1 when the value is none of them
    std::string choiceValue(int i, int choice) const;
    bool isOther(int i, int choice) const;

    // What choose(), setText() and run() did. Nothing is queued unless `command` is given.
    struct Outcome {
        std::string why{};    // refused: the reason (the value isn't one the repeater takes, Q469)
        std::string confirm{};  // a Danger command (Q472): ask this, Cancel first, then call again confirmed
        std::string command{};  // queued: the command, as sent after its prefix
        bool typeIn = false;  // "Other...": ask for the value, then setText()
    };
    Outcome choose(int i, int choice, bool confirmed = false);
    Outcome setText(int i, std::string_view text, bool confirmed = false);  // "Other...", and the Console
    Outcome run(int i, bool confirmed = false);                              // an action row
    std::string read(int i);  // queues one row's read again; "" or why not
    void reread();            // the open group's request and every read, again

    std::string help(int i) const;                              // RptAdmHelp (Q471)
    std::string danger(int i, std::string_view value) const;    // the confirmation's text, or ""

    // Sending. One at a time: nullopt while one is out, or when nothing waits.
    struct Send {
        Request request = Request::None;  // None: a CLI command
        std::string text;                 // the command, prefix included
        std::string shown;                // as the history writes it: no prefix, secrets as **** (Q473)
        std::vector<uint8_t> bytes;       // AccessList, Neighbours, Owner: the request; Status and Telemetry
                                          // have MeshNode calls of their own
        bool expectsReply = true;         // false: nothing is out after it (a restart, a region line)
    };
    std::optional<Send> next(uint32_t random = 0);  // random: request 06's 4 bytes
    bool busy() const { return out_.has_value(); }

    // What a reply did.
    struct ReplyResult {
        bool matched = false;  // false: no prefix of ours (stray), shown as it came, nothing changed
        int entry = -1;        // the catalogue's index of the row it filled, -1 for the Console
        bool error = false;
        bool late = false;     // to a command that had timed out
        std::string text;      // without the prefix, masked as the history shows it (Q473)
    };
    ReplyResult reply(std::string_view text);
    // The answer to the outstanding request (the App matches its tag). False when none was out or it
    // couldn't be read (the page then says so).
    bool answer(const uint8_t* data, size_t len);
    void timeout();                 // the outstanding command: "no answer" (Q475)
    void refused(std::string why);  // it couldn't be sent: the mesh's reason (Q465: no real time)

    // The group's page (Q468, Q474): its request's state and what it answered.
    Request request() const;  // the open group's, None without
    State requestState() const;
    std::string requestError() const;  // State Error: why
    const rpt::Stats* stats() const { return stats_ ? &*stats_ : nullptr; }
    const rpt::Neighbours* neighbours() const { return neighbours_ ? &*neighbours_ : nullptr; }
    const std::vector<rpt::AccessEntry>* accessList() const { return acl_ ? &*acl_ : nullptr; }
    const rpt::OwnerInfo* owner() const { return owner_ ? &*owner_ : nullptr; }
    const std::vector<uint8_t>* telemetry() const { return telemetry_ ? &*telemetry_ : nullptr; }  // CayenneLPP
    void moreNeighbours();  // the next page of neighbours, added to the list

    // Q473: the admin password, once the repeater confirmed the change; given once, for the saved login.
    std::optional<std::string> takeNewPassword();
    // `region load` sent: every line typed is a region until a blank one (Q472). Nothing else goes.
    bool loadingRegions() const { return loadingRegions_; }

   private:
    enum class Op : uint8_t { Read, Write, Request };
    struct Pending {
        Op op = Op::Read;
        int entry = -1;  // catalogue index; -1: the Console, or a request
        Request request = Request::None;
        std::string command{};  // without prefix
        std::string value{};    // Write: what the row holds once done
        std::string prefix{};   // once sent
        uint16_t offset = 0;  // Neighbours: the page
        bool regionLine = false;  // sent bare while loading regions
    };
    // Only the rows touched this session are kept, so the menu costs little before groups open.
    struct Row {
        uint8_t entry = 0;
        State state = State::Unknown;
        std::string value{}, error{};
    };

    int entryOf(int i) const;  // the catalogue index of row i of the open group, -1 for none
    Row& row(int entry);
    const Row* findRow(int entry) const;
    Row* findRow(int entry);
    Outcome queue(int entry, std::string_view value, bool confirmed);
    void queueRead(int entry);
    void queueRequest(Request r, uint16_t offset = 0);
    void finish(const Pending& p, std::string_view rest, ReplyResult& r);
    void setRequestState(Request r, State s, std::string why = {});
    std::string nextPrefix();
    // The values a row offers: (shown, sent), Other... last with an empty value.
    std::vector<std::pair<std::string, std::string>> offers(const rpt::Command& c) const;

    std::string ownKeyHex_;
    uint16_t prefixCounter_;
    int group_ = -1, lastGroup_ = 0;
    std::vector<Row> rows_;
    std::deque<Pending> queue_;
    std::optional<Pending> out_;
    std::deque<Pending> late_;  // timed out, a reply may still come (the last few)
    State requestStates_[6] = {};
    std::string requestErrors_[6];
    std::optional<rpt::Stats> stats_;
    std::optional<rpt::Neighbours> neighbours_;
    std::optional<std::vector<rpt::AccessEntry>> acl_;
    std::optional<rpt::OwnerInfo> owner_;
    std::optional<std::vector<uint8_t>> telemetry_;
    std::optional<std::string> newPassword_;
    bool loadingRegions_ = false;
};

}  // namespace roro
