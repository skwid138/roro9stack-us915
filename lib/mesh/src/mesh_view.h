#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "mesh_channels.h"
#include "mesh_log.h"

namespace roro::mesh {

// What the Mesh App shows (M4, Q301), as text: host-tested here, drawn in src/apps/mesh_app.

// How long ago, short: "40s", "12m", "3h", "2d"; "?" when either time isn't known.
std::string ago(uint32_t thenUtc, int64_t nowUtc);

// Where we are, when the GNSS has a position.
struct Here {
    bool known = false;
    double lat = 0, lon = 0;
};

// A row of the node list: the name (its key's start when it gave none), and on the right its kind,
// when it was heard and, when both sides have a position, how far.
std::string nodeLabel(const NodeRecord& n);
std::string nodeValue(const NodeRecord& n, int64_t nowUtc, const Here& here);

// A node's page.
std::vector<std::string> nodeDetails(const NodeRecord& n, int64_t nowUtc, const Here& here, bool dms);

// What was typed to add a channel: "#name" for a hashtag channel, "name" and a space and 32 hex
// digits for a private one. False, with why, otherwise.
bool parseChannelInput(const std::string& typed, ChannelSpec& out, std::string* why);

// A channel's row: its name, and on the right how many messages are unread, or its kind.
std::string channelValue(const ChannelSpec& c, int unread);

}  // namespace roro::mesh
