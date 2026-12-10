#include "mesh_channels.h"

#include <cstdio>
#include <cstring>

#include "roro_sha256.h"

namespace roro::mesh {

namespace {

// izOH6cXN6mrJ5e26oRXNcg== in base64, as the apps show it (lib/meshcore has the same).
const uint8_t kPublicSecret[16] = {0x8b, 0x33, 0x87, 0xe9, 0xc5, 0xcd, 0xea, 0x6a,
                                   0xc9, 0xe5, 0xed, 0xba, 0xa1, 0x15, 0xcd, 0x72};

bool fail(std::string* why, const char* text) {
    if (why) *why = text;
    return false;
}

bool usableName(const std::string& name, std::string* why) {
    if (name.empty()) return fail(why, "a channel needs a name");
    if (name.size() > kMaxChannelName) return fail(why, "a channel's name is 31 characters at most");
    for (unsigned char c : name)
        if (c < ' ' || c == 0x7f) return fail(why, "a channel's name can't hold tabs or line breaks");
    return true;
}

int hexValue(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

}  // namespace

ChannelSpec publicChannel() {
    ChannelSpec c;
    c.name = ChannelSpec::kPublicName;
    std::memcpy(c.secret, kPublicSecret, 16);
    return c;
}

bool hashtagChannel(const std::string& name, ChannelSpec& out, std::string* why) {
    if (name.size() < 2 || name[0] != '#') return fail(why, "a hashtag channel's name starts with # (#brussels)");
    if (!usableName(name, why)) return false;
    uint8_t digest[32];
    Sha256::hash(reinterpret_cast<const uint8_t*>(name.data()), name.size(), digest);
    out.name = name;
    std::memcpy(out.secret, digest, 16);
    return true;
}

bool privateChannel(const std::string& name, const std::string& secretHex, ChannelSpec& out, std::string* why) {
    if (!usableName(name, why)) return false;
    if (name[0] == '#') return fail(why, "a name starting with # is a hashtag channel, which has no secret to type");
    if (name == ChannelSpec::kPublicName) return fail(why, "Public is already there");
    if (secretHex.size() != 32) return fail(why, "a private channel's secret is 32 hex digits (16 bytes)");
    for (size_t i = 0; i < 16; ++i) {
        int hi = hexValue(secretHex[2 * i]), lo = hexValue(secretHex[2 * i + 1]);
        if (hi < 0 || lo < 0) return fail(why, "a private channel's secret is 32 hex digits (16 bytes)");
        out.secret[i] = static_cast<uint8_t>(hi << 4 | lo);
    }
    out.name = name;
    return true;
}

uint8_t channelHash(const uint8_t secret[16]) {
    uint8_t digest[32];
    Sha256::hash(secret, 16, digest);
    return digest[0];
}

bool parseChannelList(const std::string& text, std::vector<ChannelSpec>& out, std::string* why) {
    out.clear();
    out.push_back(publicChannel());
    size_t start = 0;
    while (start <= text.size()) {
        size_t end = text.find('\n', start);
        if (end == std::string::npos) end = text.size();
        std::string line = text.substr(start, end - start);
        start = end + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        ChannelSpec c;
        size_t tab = line.find('\t');
        bool ok = tab == std::string::npos ? hashtagChannel(line, c, why)
                                           : privateChannel(line.substr(0, tab), line.substr(tab + 1), c, why);
        if (!ok) return false;
        for (const ChannelSpec& have : out)
            if (have.name == c.name) return fail(why, "two channels have the same name");
        if (out.size() == kMaxChannels) return fail(why, "8 channels at most, Public included");
        out.push_back(c);
    }
    return true;
}

std::string formatChannelList(const std::vector<ChannelSpec>& channels) {
    std::string text;
    for (const ChannelSpec& c : channels) {
        if (c.isPublic()) continue;
        if (!text.empty()) text += '\n';
        text += c.name;
        if (c.isHashtag()) continue;
        text += '\t';
        char hex[3];
        for (uint8_t b : c.secret) {
            std::snprintf(hex, sizeof hex, "%02x", b);
            text += hex;
        }
    }
    return text;
}

std::string channelFileName(const ChannelSpec& channel) {
    std::string base;
    for (unsigned char c : channel.name) {
        if (c >= 'A' && c <= 'Z') base += static_cast<char>(c - 'A' + 'a');
        else if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) base += static_cast<char>(c);
        else if (!base.empty() && base.back() != '-') base += '-';
    }
    while (!base.empty() && base.back() == '-') base.pop_back();
    if (base.empty()) base = "channel";
    char hash[4];
    std::snprintf(hash, sizeof hash, "%02x", channelHash(channel.secret));
    return base + "-" + hash + ".log";
}

namespace {
bool refuse(std::string* why, const std::string& text) {
    if (why) *why = text;
    return false;
}
bool nameTaken(const std::vector<ChannelSpec>& list, const std::string& name, size_t except, std::string* why) {
    for (size_t i = 0; i < list.size(); ++i)
        if (i != except && list[i].name == name) return !refuse(why, "there is already a channel " + name);
    return false;
}
}  // namespace

bool addChannel(std::vector<ChannelSpec>& list, const ChannelSpec& channel, std::string* why) {
    if (nameTaken(list, channel.name, list.size(), why)) return false;
    if (list.size() >= kMaxChannels) return refuse(why, "8 channels at most, Public included");
    list.push_back(channel);
    return true;
}

bool removeChannel(std::vector<ChannelSpec>& list, const std::string& name, std::string* why) {
    if (name == ChannelSpec::kPublicName) return refuse(why, "Public stays");
    for (size_t i = 0; i < list.size(); ++i)
        if (list[i].name == name) {
            list.erase(list.begin() + static_cast<long>(i));
            return true;
        }
    return refuse(why, "there is no channel " + name);
}

bool replaceChannel(std::vector<ChannelSpec>& list, size_t index, const ChannelSpec& channel, std::string* why) {
    if (index >= list.size()) return refuse(why, "there is no channel there");
    if ((index == 0) != channel.isPublic()) return refuse(why, "Public stays first");
    if (nameTaken(list, channel.name, index, why)) return false;
    list[index] = channel;
    return true;
}

}  // namespace roro::mesh
