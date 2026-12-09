#include "app_keys.h"
#include "mesh_app.h"


#include <algorithm>
#include <cstdio>
#include <cstring>
#include <ctime>

#include "text_wrap.h"
#include "ui/canvas.h"
#include "ui/fonts.h"
#include "ui/widgets.h"
#include "platform/clock.h"

namespace roro {

namespace {
}

void MeshApp::onEnter() {
    open(View::Channels);
}

void MeshApp::onExit() {
    mesh_.viewing(-1);
    mesh_.viewingDirect(nullptr);
    ask_.close();
}

void MeshApp::open(View v) {
    view_ = v;
    mesh_.viewing(v == View::Messages && !direct_ ? channel_ : -1);
    mesh_.viewingDirect(v == View::Messages && direct_ ? &nodeKey_ : nullptr);
    scroll_ = 0;
    nodeTop_ = 0;
    requestRedraw();
}

void MeshApp::say(const std::string& text) {
    notice_.say(text, nowMs());
    requestRedraw();
}

mesh::Here MeshApp::here() const {
    mesh::Here h;
    const gnss::GnssState& g = gnss_.state();
    if (gnss_.on() && g.positionValid && g.fix != gnss::FixType::None) {
        h.known = true;
        h.lat = g.latitude;
        h.lon = g.longitude;
    }
    return h;
}

std::string MeshApp::timeOf(uint32_t utc) const {
    if (!utc) return "--:--";
    time_t t = static_cast<time_t>(utc);
    struct tm local;
    localtime_r(&t, &local);
    char buf[8];
    std::snprintf(buf, sizeof buf, "%02d:%02d", local.tm_hour, local.tm_min);
    return buf;
}

bool MeshApp::onKey(const KeyEvent& e) {
    requestRedraw();
    if (ask_.onKey(e)) {
        auto a = ask_.answer();
        if (!a) return true;
        if (a->what == Ask::Advert) {
            if (a->confirmed()) {
                std::string why = mesh_.advertise(true);
                say(why.empty() ? "Advert sent to the whole mesh" : why);
            }
            return true;
        }
        if (a->confirmed()) {
            std::vector<mesh::ChannelSpec> list = mesh_.channels();
            int i = channels_.selected();
            if (i > 0 && i < static_cast<int>(list.size())) {
                std::string why = mesh_.removeChannel(list[i].name);
                say(why.empty() ? list[i].name + " removed" : why);
            }
        }
        return true;
    }
    switch (view_) {
        case View::Add: return onAddKey(e);
        case View::Password: return onPasswordKey(e);
        case View::Messages: return onMessagesKey(e);
        case View::Node:
            if (e.key == Key::Up) nodeTop_ = std::max(0, nodeTop_ - 1);
            else if (e.key == Key::Down) nodeTop_++;
            else if (e.key == Key::Char && (e.ch == 'r' || e.ch == 'R') && node_.type == 2 && administer_)
                administer_(node_.key);  // Q467: Repeater Admin, logged in to it
            else if (e.key == Key::Char && (e.ch == 'm' || e.ch == 'M')) {  // a private conversation (M5)
                if (node_.type == 2) say("A repeater takes commands: r administers it");
                else if (node_.type != 1 && node_.type != 3) say("Only chat nodes and rooms take messages");
                else openDirect(node_.key);
            }
            else if (e.key == Key::Back || e.key == Key::Select) open(View::Nodes);
            else return e.key != Key::Home;
            return true;
        case View::Nodes:
            if (e.key == Key::Up) nodes_.up();
            else if (e.key == Key::Down) nodes_.down();
            else if (e.key == Key::Tab) open(View::Channels);
            else if (e.key == Key::Char && (e.ch == 'a' || e.ch == 'A')) {  // Q309: a flood advert, asked first
                if (!mesh_.sending()) say("Mesh is Listening: Settings > GNSS and radio > Mesh");
                else ask_.ask(Ask::Advert, {"Cancel", "Send"});
            } else if (e.key == Key::Select) {
                int i = nodes_.selected();
                if (i < 0 || i >= static_cast<int>(nodeList_.size())) return true;
                node_ = nodeList_[i];
                open(View::Node);
            } else return false;  // Back leaves the App
            return true;
        case View::Channels: return onChannelsKey(e);
    }
    return false;
}

bool MeshApp::onChannelsKey(const KeyEvent& e) {
    if (e.key == Key::Up) channels_.up();
    else if (e.key == Key::Down) channels_.down();
    else if (e.key == Key::Tab) open(View::Nodes);
    else if (e.key == Key::Select) {
        int i = channels_.selected();
        int channels = static_cast<int>(mesh_.channels().size());
        if (i < 0) return true;
        if (i < channels) {
            channel_ = i;
            direct_ = false;
            open(View::Messages);
        } else {
            const auto& threads = mesh_.direct().threads();
            if (static_cast<size_t>(i - channels) < threads.size()) openDirect(threads[i - channels].node);
        }
    } else if (e.key == Key::Char && (e.ch == 'a' || e.ch == 'A')) {
        if (mesh_.channels().size() >= mesh::kMaxChannels) say("8 channels at most, Public included");
        else {
            input_.setText("#");
            open(View::Add);
        }
    } else if (e.key == Key::Char && (e.ch == 'd' || e.ch == 'D')) {
        std::vector<mesh::ChannelSpec> list = mesh_.channels();
        int i = channels_.selected();
        if (i <= 0) say("Public stays");
        else if (i < static_cast<int>(list.size())) ask_.ask(Ask::Remove, {"Cancel", "Remove"});
        else say("A conversation stays: its messages go when newer ones come");
    } else return false;  // Back leaves the App
    return true;
}

void MeshApp::openDirect(const meshcore::PublicKey& key) {
    nodeKey_ = key;
    direct_ = true;
    compose_.setText("");
    open(View::Messages);
    if (!isRoom(nodeKey_)) return;
    // A room: in with the password kept (Q341), or asked for one; once in, it stays so until the mesh stops.
    MeshService::RoomState s = mesh_.roomState(nodeKey_);
    if (s == MeshService::RoomState::In || s == MeshService::RoomState::LoggingIn) return;
    if (!mesh_.roomPasswordKept(nodeKey_)) return askPassword();
    std::string why = mesh_.login(nodeKey_);
    say(why.empty() ? "Logging in..." : why);
}

bool MeshApp::isRoom(const meshcore::PublicKey& key) const {
    for (const mesh::NodeRecord& n : mesh_.nodes())
        if (n.key == key) return n.type == 3;
    return false;
}

bool MeshApp::isRepeater(const meshcore::PublicKey& key) const {
    mesh::NodeRecord n;
    return mesh_.node(key, n) && n.type == 2;
}

void MeshApp::askPassword() {
    password_.setText("");
    view_ = View::Password;
    requestRedraw();
}

bool MeshApp::onPasswordKey(const KeyEvent& e) {
    switch (e.key) {
        case Key::Char: password_.insert(e.ch); break;
        case Key::Delete: password_.backspace(); break;
        case Key::Left: password_.left(); break;
        case Key::Right: password_.right(); break;
        case Key::Back: open(View::Messages); break;
        case Key::Select: {
            if (password_.text().empty()) break;
            std::string why = mesh_.login(nodeKey_, password_.text());
            password_.setText("");  // not kept here: the Mesh Service keeps it if the room says yes
            open(View::Messages);
            say(why.empty() ? "Logging in..." : why);
            break;
        }
        default: break;
    }
    return true;
}

int MeshApp::listedCount() const {
    return static_cast<int>(mesh_.channels().size() + mesh_.direct().threads().size());
}

// A channel's messages or a conversation, with a line to write in (M5): typing writes, Enter sends,
// Alt with ; and . scrolls, Ctrl+r sends the last failed private message again.
bool MeshApp::onMessagesKey(const KeyEvent& e) {
    if (e.key == Key::Char && e.alt && (e.ch == ';' || e.ch == '.')) {
        if (e.ch == ';') scroll_++;
        else scroll_ = std::max(0, scroll_ - 1);
        return true;
    }
    if (e.key == Key::Char && e.ctrl && (e.ch == 'l' || e.ch == 'L') && direct_ && isRoom(nodeKey_)) return askPassword(), true;
    // A repeater's conversation holds the commands sent to it (Q427, Q474): Repeater Admin from here (Q467).
    if (e.key == Key::Char && e.ctrl && (e.ch == 'a' || e.ch == 'A') && direct_ && administer_ && isRepeater(nodeKey_))
        return administer_(nodeKey_), true;
    if (e.key == Key::Char && e.ctrl && (e.ch == 'r' || e.ch == 'R')) {
        const mesh::DirectHistory::Thread* t = direct_ ? mesh_.direct().find(nodeKey_) : nullptr;
        const mesh::ChannelMessage* failed = nullptr;
        if (t)
            for (const auto& m : t->messages)
                if (m.own && m.state == mesh::MessageState::Failed) failed = &m;
        if (!failed) return say("No failed private message here"), true;
        std::string why = mesh_.sendDirect(nodeKey_, failed->text);
        say(why.empty() ? "Sent again" : why);
        return true;
    }
    switch (e.key) {
        case Key::Char: compose_.insert(e.ch); break;
        case Key::Delete: compose_.backspace(); break;
        case Key::Left: compose_.left(); break;
        case Key::Right: compose_.right(); break;
        case Key::Up: scroll_++; break;
        case Key::Down: scroll_ = std::max(0, scroll_ - 1); break;
        case Key::Back: open(View::Channels); break;
        case Key::Select: {
            std::string text = compose_.text();
            if (text.empty()) break;
            std::string why = direct_ ? mesh_.sendDirect(nodeKey_, text) : mesh_.sendChannel(channel_, text);
            if (!why.empty()) return say(why), true;
            compose_.setText("");
            scroll_ = 0;
            break;
        }
        default: return e.key != Key::Home;
    }
    return true;
}

bool MeshApp::onAddKey(const KeyEvent& e) {
    switch (e.key) {
        case Key::Char: input_.insert(e.ch); break;
        case Key::Delete: input_.backspace(); break;
        case Key::Left: input_.left(); break;
        case Key::Right: input_.right(); break;
        case Key::Back: open(View::Channels); break;
        case Key::Select: {
            mesh::ChannelSpec c;
            std::string why;
            if (!mesh::parseChannelInput(input_.text(), c, &why)) return say(why), true;
            std::string secret;
            if (!c.isHashtag()) {
                char hex[3];
                for (uint8_t b : c.secret) {
                    std::snprintf(hex, sizeof hex, "%02x", b);
                    secret += hex;
                }
            }
            why = mesh_.addChannel(c.name, secret);
            if (!why.empty()) return say(why), true;
            say(c.name + " added");
            open(View::Channels);
            channels_.setCount(static_cast<int>(mesh_.channels().size()));
            channels_.select(channels_.count() - 1);
            break;
        }
        default: break;
    }
    return true;
}

void MeshApp::update(uint32_t nowMs) {
    if (mesh_.revision() != shownRevision_ || nowMs - lastDrawMs_ >= 5000 || notice_.expired(nowMs)) requestRedraw();
}

void MeshApp::help(std::vector<KeyHelp>& out) const {
    if (ask_.open()) return keys::add(out, keys::kDialog);  // it takes the keys (review #4)
    switch (view_) {
        case View::Channels: keys::add(out, keys::kMesh); break;
        case View::Password: keys::add(out, keys::kMeshPassword); break;
        case View::Messages:
            if (direct_ && isRoom(nodeKey_)) keys::add(out, keys::kMeshRoom);
            else if (direct_ && isRepeater(nodeKey_)) keys::add(out, keys::kMeshRepeater);
            else if (direct_) keys::add(out, keys::kMeshDirect);
            else keys::add(out, keys::kMeshChannel);
            break;
        case View::Nodes: keys::add(out, keys::kMeshNodes); break;
        case View::Node: keys::add(out, keys::kMeshNode); break;
        case View::Add: keys::add(out, keys::kMeshAdd); keys::add(out, keys::kText); break;
    }
}

const char* MeshApp::helpTitle() const {
    switch (view_) {
        case View::Messages:
            return !direct_                ? "Mesh: a channel"
                   : isRoom(nodeKey_)      ? "Mesh: a room"
                   : isRepeater(nodeKey_)  ? "Mesh: a repeater's commands"
                                           : "Mesh: a private conversation";
        case View::Password: return "Mesh: a room's password";
        case View::Nodes: return "Mesh: the nodes";
        case View::Node: return "Mesh: a node";
        case View::Add: return "Mesh: a new channel";
        default: return nullptr;
    }
}

// What the mesh is doing, at the top of every view: the user sees at once why nothing comes.
void MeshApp::drawHeader(Canvas& c, const char* title) {
    const auto& area = theme::kContent;
    c.setFont(&fonts::small);
    c.setTextDatum(top_left);
    const char* state;
    uint16_t color = theme::kMuted;
    if (mesh_.waitingForMemory()) {
        state = "Waiting for memory: stop IRC or the VPN";
        color = theme::kWarning;
    } else if (!mesh_.running()) {
        state = "Off: Settings > GNSS and radio > Mesh";
        color = theme::kWarning;
    } else if (mesh_.paused()) {
        state = "Paused: the LoRa Scanner has the radio";
        color = theme::kWarning;
    } else {
        state = title;
    }
    c.setTextColor(color);
    if (mesh_.running() && !mesh_.paused() && !mesh_.waitingForMemory() && mesh_.sending()) {
        c.setTextDatum(top_right);
        c.setTextColor(theme::kAccent);
        if (mesh_.saving()) c.drawString("Sending", area.w - 3, area.y + 2);  // Settings > Mesh, not a message
        c.setTextDatum(top_left);
        c.setTextColor(color);
    }
    c.drawString(state, 4, area.y + 2);
    if (mesh_.running() && !mesh_.saving()) {
        c.setTextDatum(top_right);
        c.setTextColor(theme::kWarning);
        c.drawString("not saved", area.w - 3, area.y + 2);
        c.setTextDatum(top_left);
    }
}

void MeshApp::draw(Canvas& c) {
    lastDrawMs_ = nowMs();
    shownRevision_ = mesh_.revision();
    switch (view_) {
        case View::Channels: drawChannels(c); break;
        case View::Messages: drawMessages(c); break;
        case View::Nodes: drawNodes(c); break;
        case View::Node: drawNode(c); break;
        case View::Add:
            drawChannels(c);
            drawAdd(c);
            break;
        case View::Password:
            drawMessages(c);
            drawPassword(c);
            break;
    }
    const auto& area = theme::kContent;
    // Above the line being written, where there is one, not over it.
    theme::Rect foot = area;
    if (view_ == View::Messages) foot.h -= theme::kLineHeight + 4 + 1;
    widgets::notice(c, notice_, foot);
    if (ask_.isAbout(Ask::Advert)) {
        widgets::dialog(c, "Advertise", "Tell the whole mesh about this device? Every repeater in range passes it on.",
                        ask_.dialog());
    } else if (ask_.open()) {
        std::vector<mesh::ChannelSpec> list = mesh_.channels();
        int i = channels_.selected();
        std::string name = i >= 0 && i < static_cast<int>(list.size()) ? list[i].name : "";
        widgets::dialog(c, "Remove", "Stop following " + name + "? Its history stays on the card.", ask_.dialog());
    }
}

void MeshApp::drawChannels(Canvas& c) {
    const auto& area = theme::kContent;
    drawHeader(c, "Channels");  // Tab, to the nodes: Fn+h lists it (U1, Q199)
    std::vector<mesh::ChannelSpec> list = mesh_.channels();
    const auto& threads = mesh_.direct().threads();
    int n = static_cast<int>(list.size()), total = listedCount();
    channels_.setCount(total);
    if (channels_.selected() < 0 && total > 0) channels_.select(0);
    widgets::list(
        c, channels_, {area.x, area.y + 12, area.w, kListRows * theme::kLineHeight},
        [&](int i) {
            if (i < n) return list[i].name;
            const auto& t = threads[i - n];
            return "@ " + (t.name.empty() ? std::string("someone") : t.name);
        },
        [&](int i) {
            if (i < n) return mesh::channelValue(list[i], mesh_.unread(i));
            int unread = threads[i - n].unread;
            return unread ? std::to_string(unread) + " new" : std::string(isRoom(threads[i - n].node) ? "room" : "private");
        });
}

void MeshApp::drawMessages(Canvas& c) {
    const auto& area = theme::kContent;
    const std::deque<mesh::ChannelMessage>* messages = nullptr;
    std::string title;
    if (direct_) {
        const mesh::DirectHistory::Thread* t = mesh_.direct().find(nodeKey_);
        if (t) messages = &t->messages;
        title = "@ " + (t && !t->name.empty() ? t->name : std::string("a private conversation"));
        if (!t) {  // a node opened from its page: its name from the node list
            for (const mesh::NodeRecord& n : mesh_.nodes())
                if (n.key == nodeKey_) title = "@ " + n.name;
        }
    } else {
        std::vector<mesh::ChannelSpec> list = mesh_.channels();
        title = channel_ < static_cast<int>(list.size()) ? list[channel_].name : "?";
        if (channel_ < static_cast<int>(mesh_.history().channels())) messages = &mesh_.history().of(channel_);
    }
    bool room = direct_ && isRoom(nodeKey_);
    if (room) {  // whether it let us in (Q339)
        switch (mesh_.roomState(nodeKey_)) {
            case MeshService::RoomState::In: title += "  (in)"; break;
            case MeshService::RoomState::LoggingIn: title += "  (logging in)"; break;
            case MeshService::RoomState::Refused: title += "  (refused: ctrl+l)"; break;
            case MeshService::RoomState::Out: title += "  (not in)"; break;
        }
    }
    drawHeader(c, title.c_str());
    int composeH = theme::kLineHeight + 4;
    theme::Rect box{area.x + 2, area.y + 12, area.w - 4, area.h - 12 - composeH - 2};
    std::vector<std::string> lines;
    if (messages) {
        auto measure = widgets::bodyMeasure(c);
        for (const mesh::ChannelMessage& m : *messages) {
            std::string text = m.text;
            if (direct_ && (m.own || !room)) text = (m.own ? "me" : title.substr(2)) + ": " + text;  // a post says who
            if (m.own && m.state != mesh::MessageState::Received) text += std::string("  [") + mesh::messageStateText(m.state) + "]";
            for (auto& w : wrapText(timeOf(m.heardUtc) + " " + text, box.w - 6, measure)) lines.push_back(w);
        }
    }
    if (lines.empty()) {
        c.setFont(&fonts::body);
        c.setTextColor(theme::kMuted);
        c.drawString("Nothing yet.", 4, box.y + 4);
        c.drawString(mesh_.sending() ? "Type below, Enter sends." : "Messages heard show here.", 4, box.y + 4 + theme::kLineHeight);
    } else {
        int rows = box.h / theme::kLineHeight;
        int maxScroll = std::max(0, static_cast<int>(lines.size()) - rows);
        scroll_ = std::min(scroll_, maxScroll);
        int first = std::max(0, static_cast<int>(lines.size()) - rows - scroll_);  // newest at the bottom
        widgets::textLines(c, lines, first, box);
    }
    widgets::lineEditor(c, compose_, {area.x + 2, area.y + area.h - composeH, area.w - 4, composeH});
}

void MeshApp::drawNodes(Canvas& c) {
    const auto& area = theme::kContent;
    nodeList_ = mesh_.nodes();
    char title[40];
    std::snprintf(title, sizeof title, "%u nodes", (unsigned)nodeList_.size());
    drawHeader(c, title);
    nodes_.setCount(static_cast<int>(nodeList_.size()));
    if (nodeList_.empty()) {
        c.setFont(&fonts::body);
        c.setTextColor(theme::kMuted);
        c.drawString("No nodes heard yet.", 4, area.y + 16);
        c.drawString("A node shows here once its advert", 4, area.y + 16 + theme::kLineHeight);
        c.drawString("is heard and its signature checks out.", 4, area.y + 16 + 2 * theme::kLineHeight);
        return;
    }
    if (nodes_.selected() < 0) nodes_.select(0);
    int64_t now = clock_.utcNow();
    mesh::Here at = here();
    widgets::list(
        c, nodes_, {area.x, area.y + 12, area.w, kListRows * theme::kLineHeight},
        [&](int i) { return mesh::nodeLabel(nodeList_[i]); },
        [&](int i) { return mesh::nodeValue(nodeList_[i], now, at); });
}

void MeshApp::drawNode(Canvas& c) {
    const auto& area = theme::kContent;
    // The latest of it, if it was heard again while open.
    for (const mesh::NodeRecord& n : mesh_.nodes())
        if (n.key == node_.key) node_ = n;
    std::vector<std::string> lines =
        mesh::nodeDetails(node_, clock_.utcNow(), here(), settings_.getBool(Setting::CoordinatesDms));
    nodeTop_ = std::min(nodeTop_, std::max(0, static_cast<int>(lines.size()) - 8));
    widgets::textLines(c, lines, nodeTop_, {area.x + 2, area.y + 2, area.w - 2, area.h - 2});
}

void MeshApp::drawPassword(Canvas& c) {
    theme::Rect box{8, 40, theme::kWidth - 16, 60};
    c.fillRect(box.x, box.y, box.w, box.h, theme::kBackground);
    c.drawRect(box.x, box.y, box.w, box.h, theme::kAccent);
    c.setFont(&fonts::bold);
    c.setTextColor(theme::kText);
    c.drawString("The room's password", box.x + 6, box.y + 4);
    c.setFont(&fonts::small);
    c.setTextColor(theme::kMuted);
    c.drawString("Kept on the device once it works", box.x + 6, box.y + 18);
    LineEditor shown(mesh::NodePasswords::kMaxPassword);  // never shown: a star a character
    shown.setText(std::string(password_.text().size(), '*'));
    widgets::lineEditor(c, shown, {box.x + 6, box.y + 32, box.w - 12, theme::kLineHeight + 4});
}

void MeshApp::drawAdd(Canvas& c) {
    theme::Rect box{8, 40, theme::kWidth - 16, 60};
    c.fillRect(box.x, box.y, box.w, box.h, theme::kBackground);
    c.drawRect(box.x, box.y, box.w, box.h, theme::kAccent);
    c.setFont(&fonts::bold);
    c.setTextColor(theme::kText);
    c.drawString("A channel to follow", box.x + 6, box.y + 4);
    c.setFont(&fonts::small);
    c.setTextColor(theme::kMuted);
    c.drawString("#name, or a name, a space, its secret", box.x + 6, box.y + 18);
    widgets::lineEditor(c, input_, {box.x + 6, box.y + 32, box.w - 12, theme::kLineHeight + 4});
}

}  // namespace roro
