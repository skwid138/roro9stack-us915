#pragma once

#include <memory>
#include <string>
#include <vector>

#include "app.h"
#include "dialog_model.h"
#include "line_editor.h"
#include "list_model.h"
#include "mesh_rooms.h"
#include "mesh_view.h"
#include "services/clock_service.h"
#include "services/gnss_service.h"
#include "services/mesh_service.h"
#include "settings.h"

namespace roro {

// The Mesh App (docs/milestones/M4.md, Q301): the channels the device follows, with their unread
// counts, a channel's messages, and the nodes heard. Tab goes between channels and nodes. It reads
// the Mesh Service, which listens whether the App is open or not; nothing here transmits.
class MeshApp : public App {
   public:
    MeshApp(MeshService& mesh, Settings& settings, ClockService& clock, GnssService& gnss)
        : mesh_(mesh), settings_(settings), clock_(clock), gnss_(gnss) {}
    void onEnter() override;
    void onExit() override;
    bool onKey(const KeyEvent& e) override;
    void update(uint32_t nowMs) override;
    bool textEntryActive() const override { return view_ == View::Add || view_ == View::Messages || view_ == View::Password; }
    void draw(Canvas& c) override;
    void help(std::vector<KeyHelp>& out) const override;
    const char* helpTitle() const override;
    bool badge() const override { return mesh_.totalUnread() > 0; }

   private:
    enum class View { Channels, Messages, Nodes, Node, Add, Password };
    static constexpr int kListRows = 7;

    bool onChannelsKey(const KeyEvent& e);
    bool onAddKey(const KeyEvent& e);
    bool onMessagesKey(const KeyEvent& e);
    void openDirect(const uint8_t peer[32]);  // a room logs in first (Q339)
    bool isRoom(const uint8_t key[32]) const;
    void askPassword();
    bool onPasswordKey(const KeyEvent& e);
    void drawPassword(Canvas& c);
    int listedCount() const;  // channels, then private conversations
    void open(View v);
    void drawHeader(Canvas& c, const char* title);
    void drawChannels(Canvas& c);
    void drawMessages(Canvas& c);
    void drawNodes(Canvas& c);
    void drawNode(Canvas& c);
    void drawAdd(Canvas& c);
    mesh::Here here() const;
    std::string timeOf(uint32_t utc) const;
    void say(const std::string& text);

    MeshService& mesh_;
    Settings& settings_;
    ClockService& clock_;
    GnssService& gnss_;
    View view_ = View::Channels;
    ListModel channels_{kListRows};
    ListModel nodes_{kListRows};
    int channel_ = 0;  // the one whose messages are shown, when not a private conversation
    bool direct_ = false;  // the conversation with peer_ is shown instead
    uint8_t peer_[32] = {};
    LineEditor compose_{mesh::MeshNode::kMaxText};
    int scroll_ = 0;   // lines scrolled back from the newest
    int nodeTop_ = 0;  // the first line shown of a node's page
    std::vector<mesh::NodeRecord> nodeList_;  // as listed when the Nodes view was drawn
    mesh::NodeRecord node_;  // the one whose page is open
    LineEditor input_{80};
    LineEditor password_{mesh::RoomPasswords::kMaxPassword};
    std::unique_ptr<DialogModel> dialog_;  // removing a channel, or a flood advert
    bool advertDialog_ = false;           // the dialog is the flood advert's
    uint32_t shownRevision_ = 0;
    uint32_t lastDrawMs_ = 0;
    std::string message_;
    uint32_t messageMs_ = 0;
};

}  // namespace roro
