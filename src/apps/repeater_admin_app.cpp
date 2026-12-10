#include "app_keys.h"
#include "apps/repeater_admin_app.h"

#include <esp_random.h>

#include <algorithm>
#include <cctype>
#include <deque>
#include <new>
#include <optional>

#include "input_history.h"
#include "line_editor.h"
#include "list_model.h"
#include "mesh_passwords.h"
#include "notice.h"
#include "platform/clock.h"
#include "platform/memory_holders.h"
#include "platform/sys.h"
#include "question.h"
#include "repeater_admin_menu.h"
#include "repeater_pages.h"
#include "text_wrap.h"
#include "ui/canvas.h"
#include "ui/fonts.h"
#include "ui/widgets.h"

namespace roro {

namespace {

using State = RepeaterAdminMenu::State;
using Request = RepeaterAdminMenu::Request;

constexpr int kRows = 7;  // list rows under the header line
constexpr int kGroups = static_cast<int>(rpt::Group::Count);
constexpr int kTraceGroup = kGroups;  // the Trace page, after the menu's groups (Q479)
constexpr int kConsoleGroup = static_cast<int>(rpt::Group::Console);
constexpr uint32_t kReplyMarginMs = 2000;  // after SENT's timeout, before "no answer" (Q475)
constexpr size_t kConsoleLines = 40;

constexpr uint8_t kRepeater = 2;  // ADV_TYPE_REPEATER

std::string capitalised(std::string s) {
    if (!s.empty()) s[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(s[0])));
    return s;
}

const char* pageName(Request r) {
    switch (r) {
        case Request::Status: return "Status";
        case Request::Neighbours: return "Neighbours";
        case Request::AccessList: return "Access list";
        case Request::Owner: return "Owner";
        case Request::Telemetry: return "Telemetry";
        case Request::None: break;
    }
    return "";
}

}  // namespace

struct RepeaterAdminApp::Session {
    enum class View { Repeaters, Password, LoggingIn, Groups, Rows, Choice, Value, Page, Trace, Console };
    enum class Ask { Send };
    enum class Act { Choose, Text, Run, Console };

    View view = View::Repeaters;
    std::vector<mesh::NodeRecord> repeaters;
    ListModel list{kRows};
    ListModel groups{kRows};
    ListModel rows{kRows};
    ListModel choices{kRows};
    Notice notice{6000};
    uint32_t revision = 0, drawnRevision = 0;  // moves with each answer: the screen is drawn again

    // The repeater administered.
    meshcore::PublicKey key;
    std::string name;
    bool loggedIn = false, admin = false;
    LineEditor password{mesh::NodePasswords::kMaxPassword};
    uint32_t loginDeadline = 0;

    std::optional<RepeaterAdminMenu> menu;  // once logged in
    int row = 0;  // the row Enter was pressed on (menu's index)
    LineEditor value{rpt::kMaxCommand};
    bool helpOpen = false;
    std::vector<std::string> helpLines;
    int helpTop = 0;
    int pageTop = 0;

    // A Danger command waiting for its answer (Q472).
    Question<Ask> ask;
    std::string confirm;
    struct Pending {
        Act act = Act::Run;
        int row = 0, choice = 0;
        std::string text;
    } pending;

    // What is out (Q470, Q475): its request's tag, and when it is late.
    uint32_t outTag = 0;
    uint32_t deadline = 0;

    // The trace page (Q479).
    uint32_t traceTag = 0, traceDeadline = 0;
    std::vector<std::string> traceLines;

    // The Console: what was sent and answered, and what was typed.
    LineEditor console{rpt::kMaxCommand};
    std::deque<std::string> log;
    InputHistory history{16};
    int consoleBack = 0;

    void say(const std::string& text) {
        notice.say(text, nowMs());
        ++revision;
    }
    void addLog(const std::string& line) {
        log.push_back(line);
        if (log.size() > kConsoleLines) log.pop_front();
        ++revision;
    }
    bool hasPage() const { return menu && menu->request() != Request::None; }
    int menuRow(int listed) const { return listed - (hasPage() ? 1 : 0); }  // -1: the page's row
};

RepeaterAdminApp::RepeaterAdminApp(MeshService& mesh) : mesh_(mesh) {}
RepeaterAdminApp::~RepeaterAdminApp() = default;

void RepeaterAdminApp::administer(const meshcore::PublicKey& key) {
    pending_ = true;
    pendingKey_ = key;
}

namespace {

// The repeaters of the node list, favourites first, then the most recently heard (Q467).
std::vector<mesh::NodeRecord> repeatersOf(const std::vector<mesh::NodeRecord>& nodes) {
    std::vector<mesh::NodeRecord> out;
    for (const mesh::NodeRecord& n : nodes)
        if (n.type == kRepeater) out.push_back(n);
    std::stable_partition(out.begin(), out.end(), [](const mesh::NodeRecord& n) { return n.favourite; });
    return out;
}

}  // namespace

void RepeaterAdminApp::onEnter() {
    s_.reset();
    // Q467: allocated only while open, and only with room for it (memory_room.h).
    if (sys::freeHeap() >= kStartFloor) s_.reset(new (std::nothrow) Session);
    if (!s_) {
        pending_ = false;
        requestRedraw();
        return;
    }
    s_->repeaters = repeatersOf(mesh_.nodes());
    s_->list.setCount(static_cast<int>(s_->repeaters.size()));
    s_->list.select(s_->repeaters.empty() ? -1 : 0);
    if (pending_) {
        pending_ = false;
        for (size_t i = 0; i < s_->repeaters.size(); i++)
            if (s_->repeaters[i].key == pendingKey_) {
                s_->list.select(static_cast<int>(i));
                KeyEvent enter = KeyEvent::of(Key::Select);
                onKey(enter);  // as Enter on it: the kept password, or asked
            }
    }
    requestRedraw();
}

void RepeaterAdminApp::onExit() {
    mesh_.setAdmin(nullptr, nullptr);
    s_.reset();  // its memory back (Q467)
}

bool RepeaterAdminApp::showsSecret() const {
    if (!s_) return false;
    if (s_->view == Session::View::Password) return true;
    const rpt::Command* c = s_->menu ? s_->menu->command(s_->row) : nullptr;
    return s_->view == Session::View::Value && c && c->secret;
}

bool RepeaterAdminApp::textEntryActive() const {
    if (!s_ || s_->ask.open() || s_->helpOpen) return false;
    return s_->view == Session::View::Password || s_->view == Session::View::Value || s_->view == Session::View::Console;
}

// ---- Logging in (Q462-Q466)

namespace {

void startLogin(MeshService& mesh, RepeaterAdminApp::Session& s, MeshObserver* app, const std::string& typed) {
    using View = RepeaterAdminApp::Session::View;
    // Q465: without real time the repeater would drop the login as a replay: said here, not sent.
    if (std::string why = mesh.realTime(); !why.empty()) return s.say(why);
    if (typed.empty() && !mesh.roomPasswordKept(s.key)) {
        s.password.setText("");
        s.view = View::Password;
        return;
    }
    mesh.setAdmin(app, &s.key);
    std::string why = mesh.adminLogin(s.key, typed);
    if (!why.empty()) return s.say(capitalised(why));
    s.loginDeadline = (nowMs() + mesh.answerTimeoutMs(s.key) + kReplyMarginMs) | 1;
    s.view = View::LoggingIn;
}

}  // namespace

void RepeaterAdminApp::meshLogin(const mesh::LoginResult& r) {
    if (!s_ || r.key != s_->key || s_->view != Session::View::LoggingIn) return;
    s_->loginDeadline = 0;
    ++s_->revision;
    if (!r.ok) {
        s_->view = Session::View::Repeaters;
        return s_->say("The repeater said no");
    }
    s_->loggedIn = true;
    s_->admin = r.admin || (r.permissions & 3) == 3;
    if (!s_->menu) {
        meshcore::PublicKey own;
        meshcore::PublicKey::fromHex(mesh_.publicKey(), own);
        s_->menu.emplace(own.data(), static_cast<uint16_t>(esp_random()));
    }
    s_->view = Session::View::Groups;
    s_->groups.setCount(kGroups + 1);
    if (s_->groups.selected() < 0) s_->groups.select(0);
    // Q466: an admin login makes it a favourite (the mesh does it).
    s_->say(s_->admin ? "Logged in as admin" : "Logged in as a guest: commands need the admin password");
}

// ---- What is sent, one at a time (Q470, Q475)

namespace {

void pump(MeshService& mesh, RepeaterAdminApp::Session& s, uint32_t now) {
    if (!s.menu || !s.loggedIn) return;
    if (s.deadline && static_cast<int32_t>(now - s.deadline) >= 0) {
        s.deadline = 0;
        s.menu->timeout();  // "no answer": Enter sends it again (Q475)
        ++s.revision;
    }
    if (s.menu->busy()) return;
    std::optional<RepeaterAdminMenu::Send> out = s.menu->next(esp_random());
    if (!out) return;
    mesh::Sent sent;
    std::string why;
    if (out->request == Request::None) {
        why = mesh.adminCli(s.key, out->text, out->shown, sent);
    } else {
        MeshService::AdminAsk ask = out->request == Request::Status      ? MeshService::AdminAsk::Status
                                    : out->request == Request::Telemetry ? MeshService::AdminAsk::Telemetry
                                                                         : MeshService::AdminAsk::Binary;
        why = mesh.adminRequest(s.key, ask, out->bytes.data(), out->bytes.size(), sent);
        s.outTag = sent.tag;
    }
    ++s.revision;
    if (!why.empty()) {
        s.menu->refused(capitalised(why));
        if (s.view == RepeaterAdminApp::Session::View::Console) s.addLog("! " + capitalised(why));
        return;
    }
    if (out->request == Request::None && (s.view == RepeaterAdminApp::Session::View::Console || s.menu->loadingRegions()))
        s.addLog("$ " + out->shown);
    if (out->expectsReply) s.deadline = (now + sent.timeoutMs + kReplyMarginMs) | 1;
}

}  // namespace

void RepeaterAdminApp::meshDirectMessage(const mesh::DirectMessage& m) {
    if (!s_ || !s_->menu || m.node != s_->key || m.txtType != 1) return;
    RepeaterAdminMenu::ReplyResult r = s_->menu->reply(m.text);
    if (r.matched && !r.late) s_->deadline = 0;
    // Q469: a change's reply shown at the foot (a read's fills its row); in the Console, listed.
    if (s_->view == Session::View::Console || r.entry < 0) s_->addLog(r.text);
    else if (r.error || rpt::parseReply(r.text).kind != rpt::Reply::Kind::Value) s_->say(r.text);
    ++s_->revision;
    // Q473: the new admin password, once the repeater said OK, for the next login.
    if (std::optional<std::string> pw = s_->menu->takeNewPassword()) {
        bool kept = mesh_.keepPassword(s_->key, *pw);
        s_->say(kept ? "The new password is kept for the next login" : "The new password couldn't be kept: 12 nodes have one");
    }
}

void RepeaterAdminApp::meshResponse(const meshcore::PublicKey& node, uint32_t tag, mesh::ResponseKind kind,
                                    const uint8_t* data, size_t len) {
    if (!s_ || !s_->menu || node != s_->key || kind == mesh::ResponseKind::Unmatched) return;
    if (tag != s_->outTag || !s_->menu->busy()) return;  // late: its page said "no answer" already
    s_->deadline = 0;
    if (!s_->menu->answer(data, len)) s_->say("An answer not understood");
    ++s_->revision;
}

void RepeaterAdminApp::meshTrace(const mesh::TraceResult& t) {
    if (!s_ || t.tag != s_->traceTag) return;
    s_->traceDeadline = 0;
    s_->traceLines = rpt::traceLines(t.hashes, t.hashLen, t.flags, t.snrs, t.snrCount, t.lastSnr);
    ++s_->revision;
}

// ---- Keys

namespace {

// What choose(), setText() and run() did (Q469, Q472).
void outcome(RepeaterAdminApp::Session& s, const RepeaterAdminMenu::Outcome& o, RepeaterAdminApp::Session::Pending p) {
    using View = RepeaterAdminApp::Session::View;
    if (!o.why.empty()) return s.say(o.why);
    if (!o.confirm.empty()) {
        s.pending = std::move(p);
        s.confirm = o.confirm;
        s.ask.ask(RepeaterAdminApp::Session::Ask::Send, {"Cancel", "Send"});
        return;
    }
    if (o.typeIn) {
        const rpt::Command* c = s.menu->command(p.row);
        s.row = p.row;
        s.value.setText(c && !c->secret && c->kind == rpt::Kind::Text ? s.menu->value(p.row) : "");
        s.view = View::Value;
        return;
    }
    if (!o.command.empty() && s.view != View::Console) s.view = View::Rows;
}

void act(RepeaterAdminApp::Session& s, const RepeaterAdminApp::Session::Pending& p, bool confirmed) {
    using Act = RepeaterAdminApp::Session::Act;
    RepeaterAdminMenu& m = *s.menu;
    switch (p.act) {
        case Act::Choose: return outcome(s, m.choose(p.row, p.choice, confirmed), p);
        case Act::Text:
        case Act::Console: return outcome(s, m.setText(p.row, p.text, confirmed), p);
        case Act::Run: return outcome(s, m.run(p.row, confirmed), p);
    }
}

void openHelp(RepeaterAdminApp::Session& s, int row) {
    std::string text = s.menu->help(row);
    if (text.empty()) return;
    s.helpLines.clear();
    s.helpLines.push_back(text);  // wrapped when drawn
    // The value read, whole: a row shows only what fits, or a count of lines.
    const rpt::Command* c = s.menu->command(row);
    std::vector<std::string> value = rpt::replyLines(s.menu->value(row));
    if (c && !c->secret && s.menu->state(row) == State::Value && !value.empty()) {
        s.helpLines.push_back("");
        s.helpLines.push_back("Read:");
        s.helpLines.insert(s.helpLines.end(), value.begin(), value.end());
    }
    s.helpTop = 0;
    s.helpOpen = true;
}

bool editKey(LineEditor& ed, const KeyEvent& e) {
    switch (e.key) {
        case Key::Char: ed.insert(e.ch); return true;
        case Key::Delete: ed.backspace(); return true;
        case Key::Left: ed.left(); return true;
        case Key::Right: ed.right(); return true;
        default: return false;
    }
}

}  // namespace

bool RepeaterAdminApp::onKey(const KeyEvent& e) {
    requestRedraw();
    if (!s_) return false;  // too little memory: Back leaves
    Session& s = *s_;
    using View = Session::View;
    if (s.ask.onKey(e)) {
        if (auto a = s.ask.answer(); a && a->confirmed()) act(s, s.pending, true);
        return true;
    }
    if (s.helpOpen) {  // RptAdmHelp (Q471)
        if (e.key == Key::Up) s.helpTop = std::max(0, s.helpTop - 1);
        else if (e.key == Key::Down) s.helpTop++;
        else if (e.key == Key::Back || e.key == Key::Select || (e.key == Key::Char && e.ch == 'i')) s.helpOpen = false;
        else return e.key != Key::Home;
        return true;
    }
    switch (s.view) {
        case View::Repeaters: {
            if (e.key == Key::Up) s.list.up();
            else if (e.key == Key::Down) s.list.down();
            else if (e.key == Key::Select || (e.key == Key::Char && (e.ch == 'p' || e.ch == 'P'))) {
                int i = s.list.selected();
                if (i < 0 || i >= static_cast<int>(s.repeaters.size())) return true;
                if (s.key != s.repeaters[i].key) {  // another repeater: what was read is the other's
                    s.menu.reset();
                    s.log.clear();
                    s.traceLines.clear();
                    s.loggedIn = false;
                }
                s.key = s.repeaters[i].key;
                s.name = s.repeaters[i].name;
                if (e.key == Key::Char) {
                    s.password.setText("");
                    s.view = View::Password;
                } else {
                    startLogin(mesh_, s, this, "");
                }
            } else return false;  // Back leaves the App
            return true;
        }
        case View::Password:
            if (editKey(s.password, e)) return true;
            if (e.key == Key::Back) s.view = s.loggedIn ? View::Groups : View::Repeaters;
            else if (e.key == Key::Select && !s.password.text().empty()) {
                std::string typed = s.password.text();
                s.password.setText("");  // kept by the Mesh Service once the repeater says yes (Q463)
                s.view = s.loggedIn ? View::Groups : View::Repeaters;
                startLogin(mesh_, s, this, typed);
            }
            return true;
        case View::LoggingIn:
            if (e.key == Key::Back) {
                s.loginDeadline = 0;
                s.view = View::Repeaters;
                return true;
            }
            return e.key != Key::Home;
        case View::Groups:
            if (e.key == Key::Up) s.groups.up();
            else if (e.key == Key::Down) s.groups.down();
            else if (e.key == Key::Back) {
                mesh_.setAdmin(nullptr, nullptr);
                s.view = View::Repeaters;
            } else if (e.key == Key::Char && (e.ch == 'l' || e.ch == 'L')) {
                s.password.setText("");
                s.view = View::Password;
            } else if (e.key == Key::Select) {
                int g = s.groups.selected();
                if (g == kTraceGroup) {
                    s.view = View::Trace;
                } else if (s.menu->open(g)) {
                    if (g == kConsoleGroup) {
                        s.view = View::Console;
                        s.consoleBack = 0;
                    } else {
                        s.view = View::Rows;
                        s.rows.setCount(s.menu->count() + (s.hasPage() ? 1 : 0));
                        s.rows.select(0);
                    }
                }
            } else return e.key != Key::Home;
            return true;
        case View::Rows: {
            int i = s.menuRow(s.rows.selected());
            if (e.key == Key::Up) s.rows.up();
            else if (e.key == Key::Down) s.rows.down();
            else if (e.key == Key::Back) {
                s.menu->close();
                s.view = View::Groups;
            } else if (e.key == Key::Char && (e.ch == 'r' || e.ch == 'R')) {
                s.menu->reread();  // Q470: read again on request
                s.say("Reading the group again");
            } else if (e.key == Key::Char && e.ch == 'i') {
                if (i >= 0) openHelp(s, i);
            } else if (e.key == Key::Select) {
                if (i < 0) {
                    s.pageTop = 0;
                    s.view = View::Page;
                    return true;
                }
                s.row = i;
                std::vector<std::string> list = s.menu->choices(i);
                if (!list.empty()) {
                    s.choices.setCount(static_cast<int>(list.size()));
                    s.choices.select(std::max(0, s.menu->currentChoice(i)));
                    s.view = View::Choice;
                } else {
                    act(s, {Session::Act::Run, i, 0, {}}, false);
                }
            } else return e.key != Key::Home;
            return true;
        }
        case View::Choice:
            if (e.key == Key::Up) s.choices.up();
            else if (e.key == Key::Down) s.choices.down();
            else if (e.key == Key::Back) s.view = View::Rows;
            else if (e.key == Key::Char && e.ch == 'i') openHelp(s, s.row);
            else if (e.key == Key::Select) act(s, {Session::Act::Choose, s.row, s.choices.selected(), {}}, false);
            else return e.key != Key::Home;
            return true;
        case View::Value:
            if (editKey(s.value, e)) return true;
            if (e.key == Key::Back) s.view = View::Rows;
            else if (e.key == Key::Select) act(s, {Session::Act::Text, s.row, 0, s.value.text()}, false);
            return true;
        case View::Page:
            if (e.key == Key::Up) s.pageTop = std::max(0, s.pageTop - 1);
            else if (e.key == Key::Down) s.pageTop++;
            else if (e.key == Key::Back) s.view = View::Rows;
            else if (e.key == Key::Char && (e.ch == 'r' || e.ch == 'R')) s.menu->reread();
            else if (e.key == Key::Char && (e.ch == 'm' || e.ch == 'M') && s.menu->request() == Request::Neighbours)
                s.menu->moreNeighbours();
            else return e.key != Key::Home;
            return true;
        case View::Trace:
            if (e.key == Key::Back) s.view = View::Groups;
            else if (e.key == Key::Select) {
                // Q479: out by the route known to it and back; with none, as a neighbour.
                mesh::Route route;
                if (!mesh_.route(s.key, route)) route.len = 0xFF;
                std::vector<uint8_t> hashes;
                uint8_t flags = 0;
                if (!rpt::traceRoute(route.path, route.len, s.key.data(), hashes, flags)) {
                    s.say("Its route is too long for a trace");
                    return true;
                }
                mesh::Sent sent;
                std::string why = mesh_.adminTrace(flags, hashes.data(), hashes.size(), sent);
                if (!why.empty()) return s.say(capitalised(why)), true;
                s.traceTag = sent.tag;
                s.traceDeadline = (nowMs() + sent.timeoutMs + kReplyMarginMs) | 1;
                s.traceLines = {"Sent along " + std::to_string(hashes.size() >> flags) + " hops: waiting"};
            } else return e.key != Key::Home;
            return true;
        case View::Console: {
            if (e.key == Key::Char && e.alt && (e.ch == ';' || e.ch == '.')) {
                s.consoleBack = e.ch == ';' ? s.consoleBack + 1 : std::max(0, s.consoleBack - 1);
                return true;
            }
            std::string line;
            if (e.key == Key::Up && s.history.up(s.console.text(), line)) s.console.setText(line);
            else if (e.key == Key::Down && s.history.down(line)) s.console.setText(line);
            else if (editKey(s.console, e)) return true;
            else if (e.key == Key::Back) {
                s.menu->close();
                s.view = View::Groups;
            } else if (e.key == Key::Select) {
                std::string text = s.console.text();
                if (text.empty() && !s.menu->loadingRegions()) return true;
                s.history.add(rpt::maskCommand(text));  // Q473: no password kept, here either
                RepeaterAdminMenu::Outcome o = s.menu->setText(0, text);
                if (o.why.empty()) s.console.setText("");
                s.consoleBack = 0;
                outcome(s, o, {Session::Act::Console, 0, 0, text});
                if (!o.confirm.empty()) s.console.setText("");
            }
            return true;
        }
    }
    return false;
}

void RepeaterAdminApp::update(uint32_t now) {
    if (!s_) return;
    Session& s = *s_;
    if (s.loginDeadline && static_cast<int32_t>(now - s.loginDeadline) >= 0) {
        s.loginDeadline = 0;
        s.view = Session::View::Repeaters;
        s.say("No answer: a wrong password gets none. p types another");
    }
    if (s.traceDeadline && static_cast<int32_t>(now - s.traceDeadline) >= 0) {
        s.traceDeadline = 0;
        s.traceLines = {"No answer: Enter sends it again"};
        ++s.revision;
    }
    pump(mesh_, s, now);
    if (s.revision != s.drawnRevision || s.notice.expired(now)) {
        s.drawnRevision = s.revision;
        requestRedraw();
    }
}

// ---- Help panel (Fn+h)

void RepeaterAdminApp::help(std::vector<KeyHelp>& out) const {
    if (!s_) return;
    if (s_->ask.open()) return keys::add(out, keys::kDialog);
    if (s_->helpOpen) return keys::add(out, keys::kRptAdmHelp);
    switch (s_->view) {
        case Session::View::LoggingIn: break;
        case Session::View::Repeaters: keys::add(out, keys::kRptAdm); break;
        case Session::View::Password: keys::add(out, keys::kRptAdmPassword); break;
        case Session::View::Groups: keys::add(out, keys::kRptAdmGroups); break;
        case Session::View::Rows: keys::add(out, keys::kRptAdmRows); break;
        case Session::View::Choice: keys::add(out, keys::kRptAdmChoice); break;
        case Session::View::Value: keys::add(out, keys::kRptAdmValue); keys::add(out, keys::kText); break;
        case Session::View::Page: keys::add(out, keys::kRptAdmPage); break;
        case Session::View::Trace: keys::add(out, keys::kRptAdmTrace); break;
        case Session::View::Console: keys::add(out, keys::kRptAdmConsole); break;
    }
}

const char* RepeaterAdminApp::helpTitle() const {
    if (!s_) return nullptr;
    if (s_->helpOpen) return "Repeater Admin: RptAdmHelp";
    switch (s_->view) {
        case Session::View::Password: return "Repeater Admin: the password";
        case Session::View::Groups: return "Repeater Admin: the groups";
        case Session::View::Rows: return "Repeater Admin: a group";
        case Session::View::Choice: return "Repeater Admin: a value";
        case Session::View::Value: return "Repeater Admin: a value typed";
        case Session::View::Page: return "Repeater Admin: a page";
        case Session::View::Trace: return "Repeater Admin: Trace";
        case Session::View::Console: return "Repeater Admin: the Console";
        default: return nullptr;
    }
}

// ---- Drawing

namespace {

void header(Canvas& c, const std::string& title, const std::string& right = {}, uint16_t color = theme::kMuted) {
    const auto& area = theme::kContent;
    c.setFont(&fonts::small);
    c.setTextDatum(top_left);
    c.setTextColor(color);
    c.drawString(title.c_str(), 4, area.y + 2);
    if (!right.empty()) {
        c.setTextDatum(top_right);
        c.setTextColor(theme::kAccent);
        c.drawString(right.c_str(), area.w - 3, area.y + 2);
        c.setTextDatum(top_left);
    }
}

void paragraph(Canvas& c, const std::string& text, int y, uint16_t color = theme::kMuted) {
    const auto& area = theme::kContent;
    c.setFont(&fonts::body);
    c.setTextColor(color);
    for (const std::string& line : wrapText(text, area.w - 8, widgets::bodyMeasure(c))) {
        c.drawString(line.c_str(), 4, y);
        y += theme::kLineHeight;
    }
}

std::string rowValue(const RepeaterAdminMenu& m, int i) {
    switch (m.state(i)) {
        case State::Reading: return "...";
        case State::Sending: return "sending";
        case State::NoAnswer: return "no answer";
        case State::Error: return "! " + m.error(i);
        case State::Sent: return "sent";
        case State::Value:
        case State::Unknown: break;
    }
    return rpt::rowSummary(m.value(i));  // several lines (`neighbors`): counted, `i` shows them
}

std::string pageValue(const RepeaterAdminMenu& m) {
    switch (m.requestState()) {
        case State::Reading: return "...";
        case State::NoAnswer: return "no answer";
        case State::Error: return "! " + m.requestError();
        case State::Value: return ">";
        default: return "";
    }
}

// The page of the open group (Q468), as lines.
std::vector<std::string> pageLines(const RepeaterAdminMenu& m, const std::string& ownKeyHex) {
    switch (m.requestState()) {
        case State::Reading: return {"Asking the repeater..."};
        case State::NoAnswer: return {"No answer: r asks again"};
        case State::Error: return {m.requestError()};
        case State::Value: break;
        default: return {"Not read yet: r asks"};
    }
    switch (m.request()) {
        case Request::Status:
            if (const rpt::Stats* st = m.stats()) {
                std::vector<std::string> out;
                for (auto& [label, value] : st->lines()) out.push_back(label + ": " + value);
                return out;
            }
            break;
        case Request::Neighbours:
            if (const rpt::Neighbours* n = m.neighbours()) return rpt::neighbourLines(*n);
            break;
        case Request::AccessList:
            if (auto* a = m.accessList()) return rpt::accessLines(*a, ownKeyHex);
            break;
        case Request::Owner:
            if (const rpt::OwnerInfo* o = m.owner()) return rpt::ownerLines(*o);
            break;
        case Request::Telemetry:
            if (auto* t = m.telemetry()) return rpt::telemetryLines(t->data(), t->size());
            break;
        case Request::None: break;
    }
    return {};
}

std::vector<std::string> wrapAll(Canvas& c, const std::vector<std::string>& lines, int width) {
    std::vector<std::string> out;
    auto measure = widgets::bodyMeasure(c);
    for (const std::string& l : lines)
        for (std::string& w : wrapText(l, width, measure)) out.push_back(std::move(w));
    return out;
}

}  // namespace

void RepeaterAdminApp::draw(Canvas& c) {
    const auto& area = theme::kContent;
    c.setTextDatum(top_left);
    if (!s_) {  // too little memory (memory_room.h)
        c.setFont(&fonts::bold);
        c.setTextColor(theme::kWarning);
        c.drawString("Not enough memory", 4, area.y + 4);
        std::string why = memory::advice(memory::holders());
        why = why.empty() ? "Try again in a moment." : capitalised(why) + ", then open Repeater Admin again.";
        paragraph(c, why, area.y + 22);
        return;
    }
    Session& s = *s_;
    using View = Session::View;
    theme::Rect listArea{area.x, area.y + 12, area.w, kRows * theme::kLineHeight};
    std::string who = s.name.empty() ? "a repeater" : s.name;
    std::string role = s.loggedIn ? (s.admin ? "admin" : "guest") : "";
    switch (s.view) {
        case View::Repeaters:
        case View::Password:
        case View::LoggingIn: {
            s.repeaters = repeatersOf(mesh_.nodes());
            s.list.setCount(static_cast<int>(s.repeaters.size()));
            if (s.list.selected() < 0 && !s.repeaters.empty()) s.list.select(0);
            header(c, std::to_string(s.repeaters.size()) + (s.repeaters.size() == 1 ? " repeater" : " repeaters"));
            if (s.repeaters.empty()) {
                paragraph(c, "No repeater heard yet. One shows here once its advert is heard (the Mesh App's nodes).",
                          area.y + 16);
            } else {
                widgets::list(
                    c, s.list, listArea, [&](int i) { return (s.repeaters[i].favourite ? "* " : "  ") + s.repeaters[i].name; },
                    [&](int i) {
                        std::string v = s.repeaters[i].hops ? std::to_string(s.repeaters[i].hops) + " hops" : "direct";
                        return mesh_.roomPasswordKept(s.repeaters[i].key) ? v + ", saved" : v;
                    });
            }
            if (s.view == View::Password) {
                theme::Rect box{8, 40, theme::kWidth - 16, 60};
                c.fillRect(box.x, box.y, box.w, box.h, theme::kBackground);
                c.drawRect(box.x, box.y, box.w, box.h, theme::kAccent);
                c.setFont(&fonts::bold);
                c.setTextColor(theme::kText);
                c.drawString(("The password of " + who).c_str(), box.x + 6, box.y + 4);
                c.setFont(&fonts::small);
                c.setTextColor(theme::kMuted);
                c.drawString("Kept on the device once it works", box.x + 6, box.y + 18);
                LineEditor shown(mesh::NodePasswords::kMaxPassword);  // never shown: a star a character
                shown.setText(std::string(s.password.text().size(), '*'));
                widgets::lineEditor(c, shown, {box.x + 6, box.y + 32, box.w - 12, theme::kLineHeight + 4});
            } else if (s.view == View::LoggingIn) {
                theme::Rect box{8, 50, theme::kWidth - 16, 30};
                c.fillRect(box.x, box.y, box.w, box.h, theme::kBackground);
                c.drawRect(box.x, box.y, box.w, box.h, theme::kAccent);
                c.setFont(&fonts::body);
                c.setTextColor(theme::kText);
                c.drawString(("Logging in to " + who + "...").c_str(), box.x + 6, box.y + 8);
            }
            break;
        }
        case View::Groups:
            header(c, who, role);
            widgets::list(c, s.groups, listArea, [&](int i) {
                return i == kTraceGroup ? std::string("Trace") : s.menu->label(i);
            }, [](int) { return std::string(">"); });
            break;
        case View::Rows:
        case View::Choice:
        case View::Value: {
            header(c, s.menu->title() + (s.menu->loadingRegions() ? ": loading regions" : ""), role);
            bool page = s.hasPage();
            s.rows.setCount(s.menu->count() + (page ? 1 : 0));
            widgets::list(
                c, s.rows, listArea,
                [&](int i) { return page && i == 0 ? std::string(pageName(s.menu->request())) : s.menu->label(s.menuRow(i)); },
                [&](int i) { return page && i == 0 ? pageValue(*s.menu) : rowValue(*s.menu, s.menuRow(i)); });
            if (s.view == View::Choice) {
                std::vector<std::string> options = s.menu->choices(s.row);
                int current = s.menu->currentChoice(s.row);
                theme::Rect box{20, area.y + 14, theme::kWidth - 40, std::min<int>(kRows, static_cast<int>(options.size())) * theme::kLineHeight + 4};
                c.fillRect(box.x, box.y, box.w, box.h, theme::kBackground);
                c.drawRect(box.x, box.y, box.w, box.h, theme::kAccent);
                widgets::list(c, s.choices, {box.x + 2, box.y + 2, box.w - 4, box.h - 4},
                              [&](int i) { return (i == current ? "* " : "  ") + options[i]; });
            } else if (s.view == View::Value) {
                const rpt::Command* cmd = s.menu->command(s.row);
                theme::Rect box{8, 40, theme::kWidth - 16, 60};
                c.fillRect(box.x, box.y, box.w, box.h, theme::kBackground);
                c.drawRect(box.x, box.y, box.w, box.h, theme::kAccent);
                c.setFont(&fonts::bold);
                c.setTextColor(theme::kText);
                c.drawString(s.menu->label(s.row).c_str(), box.x + 6, box.y + 4);
                c.setFont(&fonts::small);
                c.setTextColor(theme::kMuted);
                c.drawString("Checked before it is sent. i: what it takes", box.x + 6, box.y + 18);
                if (cmd && cmd->secret) {
                    LineEditor shown(s.value.maxBytes());
                    shown.setText(std::string(s.value.text().size(), '*'));
                    widgets::lineEditor(c, shown, {box.x + 6, box.y + 32, box.w - 12, theme::kLineHeight + 4});
                } else {
                    widgets::lineEditor(c, s.value, {box.x + 6, box.y + 32, box.w - 12, theme::kLineHeight + 4});
                }
            }
            break;
        }
        case View::Page: {
            header(c, std::string(pageName(s.menu->request())) + ": " + who, role);
            std::vector<std::string> lines = wrapAll(c, pageLines(*s.menu, mesh_.publicKey()), area.w - 10);
            int rows = (area.h - 14) / theme::kLineHeight;
            s.pageTop = std::min(s.pageTop, std::max(0, static_cast<int>(lines.size()) - rows));
            widgets::textLines(c, lines, s.pageTop, {area.x + 2, area.y + 13, area.w - 2, area.h - 14});
            break;
        }
        case View::Trace: {
            header(c, "Trace: " + who, role);
            std::vector<std::string> lines =
                s.traceLines.empty() ? std::vector<std::string>{"Enter sends a trace to the repeater by its route, and back.",
                                                                "Each hop adds the SNR it heard it at."}
                                     : s.traceLines;
            widgets::textLines(c, wrapAll(c, lines, area.w - 10), 0, {area.x + 2, area.y + 13, area.w - 2, area.h - 14});
            break;
        }
        case View::Console: {
            header(c, "Console: " + who + (s.menu->loadingRegions() ? ", loading regions" : ""), role);
            int composeH = theme::kLineHeight + 4;
            theme::Rect box{area.x + 2, area.y + 12, area.w - 4, area.h - 12 - composeH - 2};
            std::vector<std::string> lines = wrapAll(c, {s.log.begin(), s.log.end()}, box.w - 6);
            if (lines.empty()) {
                paragraph(c, "Any command, as the repeater takes it: ver, get radio... Its reply shows here.", box.y + 2);
            } else {
                int rows = box.h / theme::kLineHeight;
                int maxBack = std::max(0, static_cast<int>(lines.size()) - rows);
                s.consoleBack = std::min(s.consoleBack, maxBack);
                widgets::textLines(c, lines, std::max(0, static_cast<int>(lines.size()) - rows - s.consoleBack), box);
            }
            widgets::lineEditor(c, s.console, {area.x + 2, area.y + area.h - composeH, area.w - 4, composeH});
            break;
        }
    }
    if (s.helpOpen) {  // RptAdmHelp (Q471)
        theme::Rect box{6, area.y + 4, theme::kWidth - 12, area.h - 8};
        c.fillRect(box.x, box.y, box.w, box.h, theme::kBackground);
        c.drawRect(box.x, box.y, box.w, box.h, theme::kAccent);
        std::vector<std::string> lines = wrapAll(c, s.helpLines, box.w - 12);
        int rows = (box.h - 4) / theme::kLineHeight;
        s.helpTop = std::min(s.helpTop, std::max(0, static_cast<int>(lines.size()) - rows));
        widgets::textLines(c, lines, s.helpTop, {box.x + 4, box.y + 2, box.w - 8, box.h - 4});
    }
    theme::Rect foot = area;
    if (s.view == View::Console) foot.h -= theme::kLineHeight + 4 + 1;
    widgets::notice(c, s.notice, foot);
    if (s.ask.open()) widgets::dialog(c, "Are you sure?", s.confirm, s.ask.dialog());
}

}  // namespace roro
