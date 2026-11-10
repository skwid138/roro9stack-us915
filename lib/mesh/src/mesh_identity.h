#pragma once

#include <Identity.h>

#include <string>

namespace roro::mesh {

// The device's own MeshCore identity (M5, Q306): an Ed25519 key made on the device, kept in
// Settings (flash, not the card), exported and imported only from USB. Kept as upstream writes it,
// the 64-byte private key then the 32-byte public one, in hex: 192 digits.
constexpr size_t kIdentityHexLength = 192;

// A new key, made until upstream's own check takes it (its public key mustn't start 00 or FF, and
// a key exchange with it must work).
::mesh::LocalIdentity makeIdentity(::mesh::RNG& rng);

std::string encodeIdentity(const ::mesh::LocalIdentity& id);
// 192 hex digits, or 128 (the private key alone: the public one is worked out). False, with why,
// for anything else or a key upstream wouldn't use.
//
// `check` runs upstream's own test of the key: two key exchanges, several KB of stack (it overflowed
// the main loop's, M5 step 2). For a key coming in; one already kept was checked when it came, and
// is read with `check` false (192 digits only).
bool decodeIdentity(const std::string& hex, ::mesh::LocalIdentity& out, std::string* why = nullptr, bool check = true);
// The public key in a kept identity's hex, with no arithmetic: "" if it isn't one.
std::string storedPublicKey(const std::string& hex);

std::string publicKeyHex(const ::mesh::Identity& id);

// Where an advert says the device is (Q307, Q317): nowhere (0, the default), exactly (1), or
// rounded to 0.01 degree, about 1.1 km north-south and 0.7 km east-west at Brussels (2). False when
// it says nothing: off, or no GNSS position.
enum class AdvertPosition : int { Off = 0, Exact = 1, Rounded = 2 };
bool advertPosition(AdvertPosition mode, bool known, double lat, double lon, double& outLat, double& outLon);

}  // namespace roro::mesh
