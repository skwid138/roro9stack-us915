#include "repeater_admin_menu.h"

#include <cstdlib>

namespace roro {

namespace {

using rpt::Command;
using rpt::Group;
using rpt::Kind;
using Request = RepeaterAdminMenu::Request;
using State = RepeaterAdminMenu::State;

constexpr int kGroupCount = static_cast<int>(Group::Count);
constexpr size_t kLateKept = 4;  // timed-out commands whose reply may still come

// The binary request that fills a group's page (Q468).
Request requestOf(int group) {
    switch (static_cast<Group>(group)) {
        case Group::Status: return Request::Status;
        case Group::Neighbours: return Request::Neighbours;
        case Group::AccessList: return Request::AccessList;
        case Group::Owner: return Request::Owner;
        case Group::Telemetry: return Request::Telemetry;
        default: return Request::None;
    }
}

// A row of the group: every catalogue command but those only the Console sends (Q472).
bool listed(const Command& c, int group) {
    return static_cast<int>(c.group) == group && c.danger != rpt::Danger::ConsoleOnly;
}

bool takesValue(const Command& c) { return c.set && std::string_view(c.set).find("{}") != std::string_view::npos; }

std::string_view trim(std::string_view s) {
    while (!s.empty() && s.front() == ' ') s.remove_prefix(1);
    while (!s.empty() && s.back() == ' ') s.remove_suffix(1);
    return s;
}

// A value's seconds, a preset's "5m" or a reply's "300" alike; -1 when it isn't one.
double seconds(std::string_view s) {
    char* end;
    std::string text(s);
    double n = std::strtod(text.c_str(), &end);
    if (end == text.c_str()) return -1;
    switch (*end) {
        case 'm': return n * 60;
        case 'h': return n * 3600;
        case 'd': return n * 86400;
        default: return n;
    }
}

// The first word of a reply: "on" of the GPS's "on, active, …".
std::string_view firstWord(std::string_view s) { return s.substr(0, s.find_first_of(", ")); }

int indexOf(Request r) { return static_cast<int>(r); }

const Command& at(int entry) { return rpt::catalog()[static_cast<size_t>(entry)]; }

int indexOf(const Command* c) { return c ? static_cast<int>(c - rpt::catalog().data()) : -1; }

bool isConsole(int entry) { return entry >= 0 && at(entry).kind == Kind::Line; }

}  // namespace

RepeaterAdminMenu::RepeaterAdminMenu(const uint8_t* ownKey, uint16_t firstPrefix)
    : ownKeyHex_(rpt::toHex(ownKey, 32)), prefixCounter_(firstPrefix) {}

bool RepeaterAdminMenu::open(int i) {
    if (group_ >= 0 || i < 0 || i >= kGroupCount) return false;
    group_ = lastGroup_ = i;
    // Q470: read when the group opens, the values already read kept for the session.
    Request r = requestOf(i);
    if (r != Request::None && requestStates_[indexOf(r)] == State::Unknown) queueRequest(r);
    for (const Command& c : rpt::catalog()) {
        int e = indexOf(&c);
        const Row* known = findRow(e);
        if (listed(c, i) && c.autoRead && c.get && (!known || known->state == State::Unknown)) queueRead(e);
    }
    return true;
}

bool RepeaterAdminMenu::close() {
    if (group_ < 0) return false;
    // The reads not yet sent would cost airtime for a page no longer shown; a change asked for still goes.
    for (auto it = queue_.begin(); it != queue_.end();) {
        if (it->op == Op::Write) {
            ++it;
            continue;
        }
        if (it->op == Op::Request) setRequestState(it->request, State::Unknown);
        else if (Row* r = findRow(it->entry); r && r->state == State::Reading)
            r->state = r->value.empty() ? State::Unknown : State::Value;
        it = queue_.erase(it);
    }
    group_ = -1;
    return true;
}

std::string RepeaterAdminMenu::title() const { return group_ < 0 ? "" : rpt::groupName(static_cast<Group>(group_)); }

int RepeaterAdminMenu::count() const {
    if (group_ < 0) return kGroupCount;
    int n = 0;
    for (const Command& c : rpt::catalog()) n += listed(c, group_);
    return n;
}

int RepeaterAdminMenu::entryOf(int i) const {
    if (group_ < 0 || i < 0) return -1;
    for (const Command& c : rpt::catalog())
        if (listed(c, group_) && i-- == 0) return indexOf(&c);
    return -1;
}

const Command* RepeaterAdminMenu::command(int i) const {
    int e = entryOf(i);
    return e < 0 ? nullptr : &at(e);
}

std::string RepeaterAdminMenu::label(int i) const {
    if (group_ < 0) return i >= 0 && i < kGroupCount ? rpt::groupName(static_cast<Group>(i)) : "";
    const Command* c = command(i);
    return c ? c->label : "";
}

RepeaterAdminMenu::Row& RepeaterAdminMenu::row(int entry) {
    for (Row& r : rows_)
        if (r.entry == entry) return r;
    rows_.push_back(Row{.entry = static_cast<uint8_t>(entry)});
    return rows_.back();
}

const RepeaterAdminMenu::Row* RepeaterAdminMenu::findRow(int entry) const {
    for (const Row& r : rows_)
        if (r.entry == entry) return &r;
    return nullptr;
}

RepeaterAdminMenu::Row* RepeaterAdminMenu::findRow(int entry) {
    return const_cast<Row*>(static_cast<const RepeaterAdminMenu*>(this)->findRow(entry));
}

std::string RepeaterAdminMenu::value(int i) const {
    int e = entryOf(i);
    const Row* r = e < 0 ? nullptr : findRow(e);
    if (!r || (r->state == State::Unknown && r->value.empty())) return "";
    // Q473: a password is never kept, only whether there is one (an empty guest password lets anyone in).
    if (at(e).secret && at(e).get && r->state == State::Value && r->value.empty()) return "(empty)";
    return r->value;
}

State RepeaterAdminMenu::state(int i) const {
    int e = entryOf(i);
    const Row* r = e < 0 ? nullptr : findRow(e);
    return r ? r->state : State::Unknown;
}

std::string RepeaterAdminMenu::error(int i) const {
    int e = entryOf(i);
    const Row* r = e < 0 ? nullptr : findRow(e);
    return r && r->state == State::Error ? r->error : "";
}

std::vector<std::pair<std::string, std::string>> RepeaterAdminMenu::offers(const Command& c) const {
    std::vector<std::pair<std::string, std::string>> out;
    if (!takesValue(c)) return out;
    // Q469: the default first, then the presets, then a value typed.
    if (c.def) out.emplace_back(std::string("Default: ") + (*c.def ? c.def : "(empty)"), c.def);
    for (int k = 0; k < rpt::presetCount(c); k++) {
        std::string_view p = rpt::preset(c, k);
        if (!c.def || p != c.def) out.emplace_back(std::string(p), std::string(p));
    }
    if (rpt::typed(c)) out.emplace_back("Other...", "");
    return out;
}

std::vector<std::string> RepeaterAdminMenu::choices(int i) const {
    std::vector<std::string> out;
    if (const Command* c = command(i))
        for (auto& o : offers(*c)) out.push_back(o.first);
    return out;
}

std::string RepeaterAdminMenu::choiceValue(int i, int choice) const {
    const Command* c = command(i);
    if (!c) return "";
    auto o = offers(*c);
    return choice >= 0 && choice < static_cast<int>(o.size()) ? o[static_cast<size_t>(choice)].second : "";
}

bool RepeaterAdminMenu::isOther(int i, int choice) const {
    const Command* c = command(i);
    if (!c) return false;
    auto o = offers(*c);
    return rpt::typed(*c) && choice == static_cast<int>(o.size()) - 1;
}

int RepeaterAdminMenu::currentChoice(int i) const {
    int e = entryOf(i);
    const Row* r = e < 0 ? nullptr : findRow(e);
    if (!r || r->state != State::Value) return -1;
    const Command& c = at(e);
    auto o = offers(c);
    for (size_t k = 0; k < o.size(); k++) {
        if (isOther(i, static_cast<int>(k))) break;
        const std::string& v = o[k].second;
        bool same;
        switch (c.kind) {
            case Kind::Int:
            case Kind::Float:
            case Kind::Duration: same = seconds(v) >= 0 && seconds(v) == seconds(r->value); break;
            case Kind::OnOff:
            case Kind::Word: same = firstWord(r->value) == v; break;
            default: same = r->value == v; break;
        }
        if (same) return static_cast<int>(k);
    }
    return -1;
}

RepeaterAdminMenu::Outcome RepeaterAdminMenu::queue(int entry, std::string_view value, bool confirmed) {
    const Command& c = at(entry);
    Pending p{.op = Op::Write, .entry = entry};
    if (loadingRegions_) {
        // Q472: while `region load` reads lines, anything sent is a region line; only the Console sends.
        if (!isConsole(entry)) return {.why = "Loading regions: send a blank line in the Console first"};
        if (value.size() > rpt::kMaxCommand) return {.why = "Too long"};
        p.regionLine = true;
        p.command = trim(value).empty() ? " " : std::string(value);  // a single space ends the load
    } else {
        if (std::string why = rpt::check(c, value, ownKeyHex_); !why.empty()) return {.why = why};
        if (std::string ask = rpt::danger(c, value); !ask.empty() && !confirmed) return {.confirm = ask};
        p.command = rpt::build(c, value);
        p.value = c.kind == Kind::Text ? std::string(value) : std::string(trim(value));
    }
    // The owner's change goes before the reads still waiting.
    auto it = queue_.begin();
    while (it != queue_.end() && it->op == Op::Write) ++it;
    std::string command = p.command;
    queue_.insert(it, std::move(p));
    row(entry).state = State::Sending;
    return {.command = command};
}

RepeaterAdminMenu::Outcome RepeaterAdminMenu::choose(int i, int choice, bool confirmed) {
    const Command* c = command(i);
    if (!c) return {.why = "Not a command"};
    auto o = offers(*c);
    if (choice < 0 || choice >= static_cast<int>(o.size())) return {.why = "No such choice"};
    if (isOther(i, choice)) return {.typeIn = true};
    return queue(entryOf(i), o[static_cast<size_t>(choice)].second, confirmed);
}

RepeaterAdminMenu::Outcome RepeaterAdminMenu::setText(int i, std::string_view text, bool confirmed) {
    const Command* c = command(i);
    if (!c || (!c->set && c->kind != Kind::Line)) return {.why = "Nothing to set"};
    return queue(entryOf(i), text, confirmed);
}

RepeaterAdminMenu::Outcome RepeaterAdminMenu::run(int i, bool confirmed) {
    const Command* c = command(i);
    if (!c) return {.why = "Not a command"};
    if (c->set && !takesValue(*c)) return queue(entryOf(i), "", confirmed);
    if (!c->set && c->get) {
        if (std::string why = read(i); !why.empty()) return {.why = why};
        return {.command = c->get};
    }
    return {.typeIn = true};
}

std::string RepeaterAdminMenu::read(int i) {
    int e = entryOf(i);
    if (e < 0 || !at(e).get) return "Nothing to read";
    if (loadingRegions_) return "Loading regions: send a blank line in the Console first";
    queueRead(e);
    return "";
}

void RepeaterAdminMenu::reread() {
    if (group_ < 0) return;
    if (Request r = requestOf(group_); r != Request::None) {
        if (r == Request::Neighbours) neighbours_.reset();
        queueRequest(r);
    }
    for (const Command& c : rpt::catalog())
        if (listed(c, group_) && c.autoRead && c.get) queueRead(indexOf(&c));
}

void RepeaterAdminMenu::queueRead(int entry) {
    if (out_ && out_->op == Op::Read && out_->entry == entry) return;
    for (const Pending& p : queue_)
        if (p.op == Op::Read && p.entry == entry) return;
    queue_.push_back(Pending{.op = Op::Read, .entry = entry, .command = at(entry).get});
    row(entry).state = State::Reading;
}

void RepeaterAdminMenu::queueRequest(Request r, uint16_t offset) {
    if (out_ && out_->op == Op::Request && out_->request == r) return;
    for (const Pending& p : queue_)
        if (p.op == Op::Request && p.request == r) return;
    queue_.push_back(Pending{.op = Op::Request, .request = r, .offset = offset});
    setRequestState(r, State::Reading);
}

void RepeaterAdminMenu::setRequestState(Request r, State s, std::string why) {
    requestStates_[indexOf(r)] = s;
    requestErrors_[indexOf(r)] = std::move(why);
}

std::string RepeaterAdminMenu::help(int i) const {
    const Command* c = command(i);
    return c ? rpt::help(*c) : "";
}

std::string RepeaterAdminMenu::danger(int i, std::string_view value) const {
    const Command* c = command(i);
    return c ? rpt::danger(*c, value) : "";
}

std::string RepeaterAdminMenu::nextPrefix() {
    // Two of 36 characters: 1296 commands before one comes back, far more than a session sends.
    static constexpr char kChars[] = "0123456789abcdefghijklmnopqrstuvwxyz";
    uint16_t n = prefixCounter_++ % (36 * 36);
    return {kChars[n / 36], kChars[n % 36]};
}

std::optional<RepeaterAdminMenu::Send> RepeaterAdminMenu::next(uint32_t random) {
    if (out_) return std::nullopt;  // Q470: one at a time
    auto it = queue_.begin();
    if (loadingRegions_)  // only region lines go until the blank one
        while (it != queue_.end() && !it->regionLine) ++it;
    if (it == queue_.end()) return std::nullopt;
    Pending p = std::move(*it);
    queue_.erase(it);
    Send s;
    if (p.op == Op::Request) {
        s.request = p.request;
        if (p.request == Request::AccessList) s.bytes = rpt::accessListRequest();
        else if (p.request == Request::Neighbours) s.bytes = rpt::neighboursRequest({.offset = p.offset}, random);
        else if (p.request == Request::Owner) s.bytes = rpt::ownerRequest();
        out_ = std::move(p);
        return s;
    }
    if (p.regionLine) {
        // Sent bare: while loading, the repeater reads lines before it looks for a prefix. A line gets no
        // reply; the blank one ends the load and is answered without a prefix.
        s.text = s.shown = p.command;
        if (trim(p.command).empty()) {
            loadingRegions_ = false;
            out_ = std::move(p);
        } else {
            s.expectsReply = false;
            row(p.entry).state = State::Sent;
        }
        return s;
    }
    p.prefix = nextPrefix();
    s.text = p.prefix + "|" + p.command;
    s.shown = rpt::maskCommand(p.command);
    std::string_view v;
    bool set = true;
    const Command* m = isConsole(p.entry) ? rpt::match(p.command, &v, &set) : &at(p.entry);
    if (!set) m = nullptr;  // a read: nothing to fear
    if (m && m->set && std::string_view(m->set) == "region load") loadingRegions_ = true;  // Q472
    if (m && m->noReply) {
        // It restarts or switches off before it could answer.
        s.expectsReply = false;
        row(p.entry).state = State::Sent;
        return s;
    }
    out_ = std::move(p);
    return s;
}

void RepeaterAdminMenu::finish(const Pending& p, std::string_view rest, ReplyResult& r) {
    rpt::Reply parsed = rpt::parseReply(rest);
    r.error = parsed.kind == rpt::Reply::Kind::Error;
    r.text = rpt::maskReply(p.command, rest);
    r.entry = isConsole(p.entry) ? -1 : p.entry;
    Row& row = this->row(p.entry);
    // Q473: the repeater repeats the new admin password; the saved login takes it once it is in place.
    std::string_view v;
    bool set = false;
    const Command* m = rpt::match(p.command, &v, &set);
    constexpr std::string_view kNow = "password now: ";
    if (m && m->secret && !m->get && rest.starts_with(kNow)) newPassword_ = std::string(rest.substr(kNow.size()));
    if (r.error) {
        row.state = State::Error;
        row.error = parsed.text;
        if (p.op == Op::Read) row.value.clear();
        return;
    }
    row.state = State::Value;
    if (p.op == Op::Read || !takesValue(at(p.entry)) || !at(p.entry).get) row.value = isConsole(p.entry) ? r.text : parsed.text;
    else row.value = p.value;
    // Q473: a secret is kept as **** (or empty, which says something: anyone may log in).
    if (at(p.entry).secret) row.value = at(p.entry).get ? (row.value.empty() ? "" : "****") : r.text;
    // A read or a change typed in the Console fills its row as well.
    if (isConsole(p.entry) && m && m->get) {
        std::string value;
        if (!set && trim(p.command) == m->get) value = parsed.text;
        else if (set && takesValue(*m)) value = m->kind == Kind::Text ? std::string(v) : std::string(trim(v));
        else return;
        if (m->secret && !value.empty()) value = "****";
        int e = indexOf(m);
        this->row(e) = Row{.entry = static_cast<uint8_t>(e), .state = State::Value, .value = value};
    }
}

RepeaterAdminMenu::ReplyResult RepeaterAdminMenu::reply(std::string_view text) {
    ReplyResult r;
    std::string_view prefix, rest;
    if (rpt::splitPrefix(text, prefix, rest)) {
        if (out_ && out_->op != Op::Request && out_->prefix == prefix) {
            Pending p = std::move(*out_);
            out_.reset();
            r.matched = true;
            finish(p, rest, r);
            return r;
        }
        // Q475: no retry, but an answer that came after the wait still fills its row.
        for (auto it = late_.begin(); it != late_.end(); ++it) {
            if (it->prefix == prefix) {
                Pending p = std::move(*it);
                late_.erase(it);
                r.matched = r.late = true;
                finish(p, rest, r);
                return r;
            }
        }
    } else if (out_ && out_->op != Op::Request && out_->prefix.empty()) {
        Pending p = std::move(*out_);  // the end of a region load, answered bare
        out_.reset();
        r.matched = true;
        finish(p, text, r);
        return r;
    }
    r.text = rpt::maskReply({}, text);
    return r;
}

bool RepeaterAdminMenu::answer(const uint8_t* data, size_t len) {
    if (!out_ || out_->op != Op::Request) return false;
    Pending p = std::move(*out_);
    out_.reset();
    bool ok = true;
    switch (p.request) {
        case Request::Status: {
            rpt::Stats s;
            if ((ok = rpt::parseStats(data, len, s))) stats_ = s;
            break;
        }
        case Request::Neighbours: {
            rpt::Neighbours n;
            if ((ok = rpt::parseNeighbours(data, len, rpt::NeighboursQuery{}.prefixLength, n))) {
                if (p.offset && neighbours_) {
                    neighbours_->total = n.total;
                    neighbours_->list.insert(neighbours_->list.end(), n.list.begin(), n.list.end());
                } else {
                    neighbours_ = std::move(n);
                }
            }
            break;
        }
        case Request::AccessList: {
            std::vector<rpt::AccessEntry> a;
            if ((ok = rpt::parseAccessList(data, len, a))) acl_ = std::move(a);
            break;
        }
        case Request::Owner: {
            rpt::OwnerInfo o;
            if ((ok = rpt::parseOwner(data, len, o))) owner_ = std::move(o);
            break;
        }
        case Request::Telemetry: telemetry_ = std::vector<uint8_t>(data, data + len); break;
        case Request::None: ok = false; break;
    }
    setRequestState(p.request, ok ? State::Value : State::Error, ok ? "" : "An answer not understood");
    return ok;
}

void RepeaterAdminMenu::timeout() {
    if (!out_) return;
    Pending p = std::move(*out_);
    out_.reset();
    if (p.op == Op::Request) {
        setRequestState(p.request, State::NoAnswer);
        return;
    }
    row(p.entry).state = State::NoAnswer;
    if (p.prefix.empty()) return;  // the end of a region load: its reply has no prefix to match
    late_.push_back(std::move(p));
    if (late_.size() > kLateKept) late_.pop_front();
}

void RepeaterAdminMenu::refused(std::string why) {
    if (!out_) return;
    Pending p = std::move(*out_);
    out_.reset();
    if (p.op == Op::Request) {
        setRequestState(p.request, State::Error, std::move(why));
        return;
    }
    Row& r = row(p.entry);
    r.state = State::Error;
    r.error = std::move(why);
}

Request RepeaterAdminMenu::request() const { return group_ < 0 ? Request::None : requestOf(group_); }

State RepeaterAdminMenu::requestState() const {
    Request r = request();
    return r == Request::None ? State::Unknown : requestStates_[indexOf(r)];
}

std::string RepeaterAdminMenu::requestError() const {
    return requestState() == State::Error ? requestErrors_[indexOf(request())] : "";
}

void RepeaterAdminMenu::moreNeighbours() {
    if (neighbours_ && static_cast<int>(neighbours_->list.size()) < neighbours_->total)
        queueRequest(Request::Neighbours, static_cast<uint16_t>(neighbours_->list.size()));
}

std::optional<std::string> RepeaterAdminMenu::takeNewPassword() {
    std::optional<std::string> p = std::move(newPassword_);
    newPassword_.reset();
    return p;
}

}  // namespace roro
