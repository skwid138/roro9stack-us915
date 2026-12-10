#pragma once

#include <memory>
#include <string>
#include <vector>

#include "app.h"
#include "memory_room.h"
#include "meshcore_key.h"
#include "services/mesh_service.h"

namespace roro {

// Repeater Admin (M7 step 2, Q467-Q477): administers a MeshCore repeater from the device. It lists the repeaters
// of the node list, favourites first; choosing one logs in (the password kept, or one typed), then shows the
// groups of RepeaterAdminMenu (lib/apps_model), each row's value read when its group opens, one command out at a
// time (Q470). Enter changes a row (the default, the presets, "Other..." typed and checked), `i` opens its
// RptAdmHelp (Q471), a Danger command asks first, Cancel first (Q472). Pages for the status, neighbours, access
// list, owner and telemetry answers, a trace out and back, and the Console. Also opened from a repeater in the
// Mesh App (administer()).
//
// Its state is made when the App opens and freed when it is left, so it costs nothing in the background; with
// too little memory it says so instead.
class RepeaterAdminApp : public App, private MeshObserver {
   public:
    static constexpr size_t kStartFloor = memory::floorFor(memory::cost::kRepeaterAdmin);

    explicit RepeaterAdminApp(MeshService& mesh);
    ~RepeaterAdminApp() override;

    // The Mesh App's way in (Q467): the next onEnter logs in to this repeater.
    void administer(const meshcore::PublicKey& key);

    void onEnter() override;
    void onExit() override;
    bool onKey(const KeyEvent& e) override;
    void update(uint32_t nowMs) override;
    bool textEntryActive() const override;
    void draw(Canvas& c) override;
    void help(std::vector<KeyHelp>& out) const override;
    const char* helpTitle() const override;
    bool showsSecret() const override;

    struct Session;  // everything while the App is open (repeater_admin_app.cpp)

   private:
    // MeshObserver: the answers to what the App sent, while it administers (MeshService::setAdmin).
    void meshDirectMessage(const mesh::DirectMessage& message) override;
    void meshResponse(const meshcore::PublicKey& node, uint32_t tag, mesh::ResponseKind kind, const uint8_t* data,
                      size_t len) override;
    void meshLogin(const mesh::LoginResult& result) override;
    void meshTrace(const mesh::TraceResult& trace) override;

    MeshService& mesh_;
    std::unique_ptr<Session> s_;
    bool pending_ = false;  // administer() was called: pendingKey_ is next
    meshcore::PublicKey pendingKey_;
};

}  // namespace roro
