#include "mesh_identity.h"

#include <Utils.h>

#include <cctype>
#include <cmath>
#include <cstring>

namespace roro::mesh {

namespace {
std::string lower(std::string s) {  // upstream writes upper case; the project's keys are lower case
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
}  // namespace

::mesh::LocalIdentity makeIdentity(::mesh::RNG& rng) {
    for (;;) {
        ::mesh::LocalIdentity id(&rng);
        uint8_t keys[PRV_KEY_SIZE + PUB_KEY_SIZE];
        id.writeTo(keys, sizeof keys);
        if (::mesh::LocalIdentity::validatePrivateKey(keys)) return id;
    }
}

std::string encodeIdentity(const ::mesh::LocalIdentity& id) {
    ::mesh::LocalIdentity copy = id;  // upstream's writeTo isn't const
    uint8_t keys[PRV_KEY_SIZE + PUB_KEY_SIZE];
    size_t n = copy.writeTo(keys, sizeof keys);
    char hex[2 * sizeof keys + 1];
    ::mesh::Utils::toHex(hex, keys, n);
    return lower(std::string(hex, 2 * n));
}

std::string storedPublicKey(const std::string& hex) {
    if (hex.size() != kIdentityHexLength) return "";
    return lower(hex.substr(2 * PRV_KEY_SIZE));
}

bool decodeIdentity(const std::string& hex, ::mesh::LocalIdentity& out, std::string* why, bool check) {
    if (!check) {
        uint8_t keys[PRV_KEY_SIZE + PUB_KEY_SIZE];
        if (hex.size() != kIdentityHexLength || !::mesh::Utils::fromHex(keys, sizeof keys, hex.c_str())) {
            if (why) *why = "not a kept key";
            return false;
        }
        out.readFrom(keys, sizeof keys);
        return true;
    }
    if (hex.size() != kIdentityHexLength && hex.size() != 2 * PRV_KEY_SIZE) {
        if (why) *why = "a key is 192 hex digits (private, then public), or 128 (private alone)";
        return false;
    }
    uint8_t keys[PRV_KEY_SIZE + PUB_KEY_SIZE];
    if (!::mesh::Utils::fromHex(keys, static_cast<int>(hex.size() / 2), hex.c_str())) {
        if (why) *why = "not hex digits";
        return false;
    }
    if (!::mesh::LocalIdentity::validatePrivateKey(keys)) {
        if (why) *why = "not a key MeshCore would use";
        return false;
    }
    ::mesh::LocalIdentity id;
    id.readFrom(keys, hex.size() / 2);
    if (hex.size() == kIdentityHexLength) {  // the public key given must be the private key's
        ::mesh::LocalIdentity derived;
        derived.readFrom(keys, PRV_KEY_SIZE);
        if (!derived.matches(id)) {
            if (why) *why = "the public key isn't the private key's";
            return false;
        }
    }
    out = id;
    return true;
}

std::string publicKeyHex(const ::mesh::Identity& id) {
    char hex[2 * PUB_KEY_SIZE + 1];
    ::mesh::Utils::toHex(hex, id.pub_key, PUB_KEY_SIZE);
    return lower(std::string(hex, 2 * PUB_KEY_SIZE));
}

bool advertPosition(AdvertPosition mode, bool known, double lat, double lon, double& outLat, double& outLon) {
    if (mode == AdvertPosition::Off || !known) return false;
    if (mode == AdvertPosition::Rounded) {
        outLat = std::round(lat * 100.0) / 100.0;
        outLon = std::round(lon * 100.0) / 100.0;
    } else {
        outLat = lat;
        outLon = lon;
    }
    return true;
}

}  // namespace roro::mesh
