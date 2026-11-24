#include "mesh_view.h"

#include <cmath>
#include <cstdio>

#include "compass.h"
#include "geo_format.h"
#include "track.h"

namespace roro::mesh {

namespace {

const char* kindShort(uint8_t type) {
    switch (type) {
        case 1: return "chat";
        case 2: return "rptr";
        case 3: return "room";
        case 4: return "sens";
        default: return "?";
    }
}

const char* kindLong(uint8_t type) {
    switch (type) {
        case 1: return "Chat node";
        case 2: return "Repeater";
        case 3: return "Room server";
        case 4: return "Sensor";
        default: return "Node of an unknown kind";
    }
}

std::string agoLong(uint32_t thenUtc, int64_t nowUtc) {
    std::string a = ago(thenUtc, nowUtc);
    if (a == "?") return "at a time not known";
    char unit = a.back();
    std::string n = a.substr(0, a.size() - 1);
    const char* word = unit == 's' ? " s" : unit == 'm' ? " min" : unit == 'h' ? " h" : " days";
    return n + word + " ago";
}

}  // namespace

std::string ago(uint32_t thenUtc, int64_t nowUtc) {
    if (!thenUtc || nowUtc <= 0) return "?";
    int64_t s = nowUtc - thenUtc;
    if (s < 0) s = 0;
    char out[24];  // what GCC allows for: 20 digits, the unit and the end
    if (s < 120) std::snprintf(out, sizeof out, "%llds", (long long)s);
    else if (s < 2 * 3600) std::snprintf(out, sizeof out, "%lldm", (long long)(s / 60));
    else if (s < 2 * 86400) std::snprintf(out, sizeof out, "%lldh", (long long)(s / 3600));
    else std::snprintf(out, sizeof out, "%lldd", (long long)(s / 86400));
    return out;
}

std::string nodeLabel(const NodeRecord& n) { return n.name.empty() ? n.shortKey() : n.name; }

std::string nodeValue(const NodeRecord& n, int64_t nowUtc, const Here& here) {
    std::string v = std::string(kindShort(n.type)) + " " + ago(n.heardUtc, nowUtc);
    if (here.known && n.hasLocation)
        v += " " + gnss::formatDistance(gnss::distanceMeters(here.lat, here.lon, n.lat / 1e6, n.lon / 1e6));
    return v;
}

std::vector<std::string> nodeDetails(const NodeRecord& n, int64_t nowUtc, const Here& here, bool dms) {
    std::vector<std::string> out;
    out.push_back(nodeLabel(n));
    out.push_back(std::string(kindLong(n.type)) + ", key " + n.keyHex().substr(0, 16) + "...");
    std::string via = n.hops == 0   ? "directly"
                      : n.hops == 1 ? "through 1 repeater"
                                    : "through " + std::to_string(n.hops) + " repeaters";
    out.push_back("Heard " + agoLong(n.heardUtc, nowUtc) + ", " + via);
    char line[80];
    std::snprintf(line, sizeof line, "%d dBm, SNR %.1f dB", n.rssi, n.snr);
    out.push_back(line);
    if (!n.hasLocation) {
        out.push_back("It doesn't say where it is");
        return out;
    }
    double lat = n.lat / 1e6, lon = n.lon / 1e6;
    out.push_back(dms ? gnss::formatDms(lat, true) + " " + gnss::formatDms(lon, false)
                      : gnss::formatDecimal(lat, true) + " " + gnss::formatDecimal(lon, false));
    if (!here.known) {
        out.push_back("Distance: waiting for a GNSS position");
        return out;
    }
    double meters = gnss::distanceMeters(here.lat, here.lon, lat, lon);
    float bearing = static_cast<float>(gnss::bearingDegrees(here.lat, here.lon, lat, lon));
    std::snprintf(line, sizeof line, "%s away, %s (%.0f\xC2\xB0)", gnss::formatDistance(meters).c_str(),
                  gnss::cardinal(bearing), std::round(bearing));
    out.push_back(line);
    return out;
}

bool parseChannelInput(const std::string& typed, ChannelSpec& out, std::string* why) {
    std::string t = typed;
    while (!t.empty() && t.back() == ' ') t.pop_back();
    while (!t.empty() && t.front() == ' ') t.erase(t.begin());
    if (t.empty()) {
        if (why) *why = "Type #name, or a name and its secret";
        return false;
    }
    if (t[0] == '#') return hashtagChannel(t, out, why);
    size_t space = t.rfind(' ');
    if (space == std::string::npos) {
        if (why) *why = "A private channel: its name, a space, then 32 hex digits";
        return false;
    }
    std::string name = t.substr(0, space);
    while (!name.empty() && name.back() == ' ') name.pop_back();
    return privateChannel(name, t.substr(space + 1), out, why);
}

std::string channelValue(const ChannelSpec& c, int unread) {
    if (unread > 0) return std::to_string(unread) + " new";
    return c.isPublic() ? "public" : c.isHashtag() ? "hashtag" : "private";
}

}  // namespace roro::mesh
