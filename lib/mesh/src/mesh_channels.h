#pragma once

#include "mesh_tables.h"
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace roro::mesh {

// A MeshCore group channel the device follows (M4, Q298): a name and a 16-byte secret.
//  - Public: the published key every MeshCore node has. Always there, never stored.
//  - Hashtag ("#name"): the secret is the first 16 bytes of SHA-256 of the name, '#' included, as
//    upstream derives it; anyone who guesses the name reads it.
//  - Private: a name and a secret typed in.
struct ChannelSpec {
    std::string name;
    uint8_t secret[16] = {};
    bool isPublic() const { return name == kPublicName; }
    bool isHashtag() const { return !name.empty() && name[0] == '#'; }
    static constexpr const char* kPublicName = "Public";
};

constexpr size_t kMaxChannels = MAX_GROUP_CHANNELS;  // Public and 7 more (mesh_tables.h)
constexpr size_t kMaxChannelName = 31;

ChannelSpec publicChannel();
// False, with why, when the name or the secret can't be used.
bool hashtagChannel(const std::string& name, ChannelSpec& out, std::string* why = nullptr);
bool privateChannel(const std::string& name, const std::string& secretHex, ChannelSpec& out, std::string* why = nullptr);

// The first byte of SHA-256 of the secret: what a packet names its channel by.
uint8_t channelHash(const uint8_t secret[16]);

// The channels added by hand, as Settings keeps them (Setting::MeshChannels): one a line, "#name"
// for a hashtag channel, "name<TAB>32 hex digits" for a private one. Public isn't in it.
// parseChannelList gives Public first, then the rest; false, with why, on any line it can't use.
bool parseChannelList(const std::string& text, std::vector<ChannelSpec>& out, std::string* why = nullptr);
std::string formatChannelList(const std::vector<ChannelSpec>& channels);

// Editing the list (re-check of 2026-11-19, item 10): the only place that knows Public stays first, names are
// unique and kMaxChannels is the most. The Mesh App, the console and the companion app all edit through these.
// False, with why, and the list as it was, when the edit can't be made.
bool addChannel(std::vector<ChannelSpec>& list, const ChannelSpec& channel, std::string* why = nullptr);
bool removeChannel(std::vector<ChannelSpec>& list, const std::string& name, std::string* why = nullptr);
bool replaceChannel(std::vector<ChannelSpec>& list, size_t index, const ChannelSpec& channel, std::string* why = nullptr);

// The file a channel's history goes in, under /mesh/: lower case letters, digits and '-' from its
// name, then its hash, so two names that tidy the same don't share a file ("public-11.log").
std::string channelFileName(const ChannelSpec& channel);

}  // namespace roro::mesh
