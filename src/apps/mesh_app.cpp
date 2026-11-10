#include "app_keys.h"
#include "mesh_app.h"

#include <Arduino.h>

#include <algorithm>
#include <cstdio>
#include <ctime>

#include "text_wrap.h"
#include "ui/canvas.h"
#include "ui/fonts.h"
#include "ui/widgets.h"

namespace roro {

namespace {
constexpr uint32_t kMessageMs = 4000;
}

void MeshApp::onEnter() {
    open(View::Channels);
}

void MeshApp::onExit() {
    mesh_.viewing(-1);
    dialog_.reset();
}

void MeshApp::open(View v) {
    view_ = v;
    mesh_.viewing(v == View::Messages ? channel_ : -1);
    scroll_ = 0;
    nodeTop_ = 0;
    requestRedraw();
}

void MeshApp::say(const std::string& text) {
    message_ = text;
    messageMs_ = millis();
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
    if (dialog_) {
        dialog_->onKey(e);
        int result = dialog_->result();
        if (result == DialogModel::kPending) return true;
        dialog_.reset();
        if (advertDialog_) {
            advertDialog_ = false;
            if (result == 1) {
                std::string why = mesh_.advertise(true);
                say(why.empty() ? "Advert sent to the whole mesh" : why);
            }
            return true;
        }
        if (result == 1) {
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
        case View::Messages:
            if (e.key == Key::Up) scroll_++;
            else if (e.key == Key::Down) scroll_ = std::max(0, scroll_ - 1);
            else if (e.key == Key::Back) open(View::Channels);
            else return e.key != Key::Home;
            return true;
        case View::Node:
            if (e.key == Key::Up) nodeTop_ = std::max(0, nodeTop_ - 1);
            else if (e.key == Key::Down) nodeTop_++;
            else if (e.key == Key::Back || e.key == Key::Select) open(View::Nodes);
            else return e.key != Key::Home;
            return true;
        case View::Nodes:
            if (e.key == Key::Up) nodes_.up();
            else if (e.key == Key::Down) nodes_.down();
            else if (e.key == Key::Tab) open(View::Channels);
            else if (e.key == Key::Char && (e.ch == 'a' || e.ch == 'A')) {  // Q309: a flood advert, asked first
                if (!mesh_.sending()) say("Mesh is Listening: Settings > GNSS and radio > Mesh");
                else {
                    advertDialog_ = true;
                    dialog_.reset(new DialogModel({"Cancel", "Send"}));
                }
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
        if (channels_.selected() < 0) return true;
        channel_ = channels_.selected();
        open(View::Messages);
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
        else if (i < static_cast<int>(list.size())) dialog_.reset(new DialogModel({"Cancel", "Remove"}));
    } else return false;  // Back leaves the App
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
    if (mesh_.revision() != shownRevision_ || nowMs - lastDrawMs_ >= 5000 ||
        (!message_.empty() && nowMs - messageMs_ >= kMessageMs))
        requestRedraw();
}

void MeshApp::help(std::vector<KeyHelp>& out) const {
    switch (view_) {
        case View::Channels: keys::add(out, keys::kMesh); break;
        case View::Messages: keys::add(out, keys::kMeshChannel); break;
        case View::Nodes: keys::add(out, keys::kMeshNodes); break;
        case View::Node: keys::add(out, keys::kMeshNode); break;
        case View::Add: keys::add(out, keys::kMeshAdd); keys::add(out, keys::kText); break;
    }
}

const char* MeshApp::helpTitle() const {
    switch (view_) {
        case View::Messages: return "Mesh: a channel";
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
    c.drawString(state, 4, area.y + 2);
    if (mesh_.running() && !mesh_.saving()) {
        c.setTextDatum(top_right);
        c.setTextColor(theme::kWarning);
        c.drawString("not saved", area.w - 3, area.y + 2);
        c.setTextDatum(top_left);
    }
}

void MeshApp::draw(Canvas& c) {
    lastDrawMs_ = millis();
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
    }
    const auto& area = theme::kContent;
    if (!message_.empty() && millis() - messageMs_ < kMessageMs) {
        c.setFont(&fonts::small);
        c.setTextColor(theme::kWarning);
        c.drawString(message_.c_str(), 4, area.y + area.h - 9);
    }
    if (dialog_ && advertDialog_) {
        widgets::dialog(c, "Advertise", "Tell the whole mesh about this device? Every repeater in range passes it on.",
                        *dialog_);
    } else if (dialog_) {
        std::vector<mesh::ChannelSpec> list = mesh_.channels();
        int i = channels_.selected();
        std::string name = i >= 0 && i < static_cast<int>(list.size()) ? list[i].name : "";
        widgets::dialog(c, "Remove", "Stop following " + name + "? Its history stays on the card.", *dialog_);
    }
}

void MeshApp::drawChannels(Canvas& c) {
    const auto& area = theme::kContent;
    drawHeader(c, "Channels  (Tab: nodes)");
    std::vector<mesh::ChannelSpec> list = mesh_.channels();
    channels_.setCount(static_cast<int>(list.size()));
    if (channels_.selected() < 0 && !list.empty()) channels_.select(0);
    widgets::list(
        c, channels_, {area.x, area.y + 12, area.w, kListRows * theme::kLineHeight},
        [&](int i) { return list[i].name; },
        [&](int i) { return mesh::channelValue(list[i], mesh_.unread(i)); });
}

void MeshApp::drawMessages(Canvas& c) {
    const auto& area = theme::kContent;
    std::vector<mesh::ChannelSpec> list = mesh_.channels();
    std::string name = channel_ < static_cast<int>(list.size()) ? list[channel_].name : "?";
    drawHeader(c, name.c_str());
    theme::Rect box{area.x + 2, area.y + 12, area.w - 4, area.h - 12};
    const mesh::MessageHistory& h = mesh_.history();
    std::vector<std::string> lines;
    if (channel_ < static_cast<int>(h.channels())) {
        auto measure = widgets::bodyMeasure(c);
        for (const mesh::ChannelMessage& m : h.of(channel_))
            for (auto& w : wrapText(timeOf(m.heardUtc) + " " + m.text, box.w - 6, measure)) lines.push_back(w);
    }
    if (lines.empty()) {
        c.setFont(&fonts::body);
        c.setTextColor(theme::kMuted);
        c.drawString("Nothing yet.", 4, box.y + 4);
        c.drawString("Messages heard on it show here.", 4, box.y + 4 + theme::kLineHeight);
        return;
    }
    int rows = box.h / theme::kLineHeight;
    int maxScroll = std::max(0, static_cast<int>(lines.size()) - rows);
    scroll_ = std::min(scroll_, maxScroll);
    int first = std::max(0, static_cast<int>(lines.size()) - rows - scroll_);  // newest at the bottom
    widgets::textLines(c, lines, first, box);
}

void MeshApp::drawNodes(Canvas& c) {
    const auto& area = theme::kContent;
    nodeList_ = mesh_.nodes();
    char title[40];
    std::snprintf(title, sizeof title, "%u nodes  (Tab: channels)", (unsigned)nodeList_.size());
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
        if (std::equal(n.key, n.key + 32, node_.key)) node_ = n;
    std::vector<std::string> lines =
        mesh::nodeDetails(node_, clock_.utcNow(), here(), settings_.getBool(Setting::CoordinatesDms));
    nodeTop_ = std::min(nodeTop_, std::max(0, static_cast<int>(lines.size()) - 8));
    widgets::textLines(c, lines, nodeTop_, {area.x + 2, area.y + 2, area.w - 2, area.h - 2});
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
