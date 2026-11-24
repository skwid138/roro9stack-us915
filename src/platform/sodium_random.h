#pragma once

namespace roro {

// libsodium reads /dev/urandom for its random numbers, which the ESP32 doesn't have: its first
// sodium_init() aborts (found in M4 step 4). This gives it the chip's hardware generator instead,
// and initialises it. Call once at boot, before anything uses libsodium: MeshCore's Ed25519, the SSH
// client's key, WireGuard. False if libsodium failed to start.
bool initSodium();

}  // namespace roro
