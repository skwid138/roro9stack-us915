#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>

namespace roro {

// The Bluetooth link the MeshCore app connects through (M6 step 3, ADR 0012): NimBLE, one phone at a time,
// upstream's Nordic UART service (lib/companion/PROTOCOL.md, 1). Its two characteristics need an encrypted,
// authenticated link, so the phone's first command makes it pair: Passkey Entry, the device showing a
// random 6-digit PIN for each pairing (Q322), and the bond kept. One bonded phone (Q328): a new pairing
// drops the other's bond. A frame is one write in, one notification out.
//
// NimBLE calls back on its own task; frames from the phone wait in a queue for the main loop, and everything
// else here is called from the main loop.
class BleLink {
   public:
    static constexpr size_t kMaxFrame = 176;  // upstream's MAX_FRAME_SIZE
    static constexpr size_t kQueued = 4;      // frames from the phone the main loop hasn't read yet: upstream's 4

    // Advertising: waiting for a phone. Connected: one is, not yet encrypted. Pairing: the PIN is showing.
    // Ready: encrypted with a bond, frames go both ways.
    enum class State : uint8_t { Off, Advertising, Connected, Pairing, Ready };

    // The Bluetooth setting as kept in NVS (Setting::Bluetooth, "ble_on"), read before setup(): Arduino
    // asks bleInUse() then, and the controller's memory is given back for good unless it is on.
    static bool wanted();

    // Advertises as `name` (at most 29 bytes go out). False when the stack wouldn't start.
    bool begin(const std::string& name);
    void end();  // everything stopped and its memory given back; begin() can't be called again before a restart
    bool running() const { return running_; }

    State state() const { return state_.load(); }
    uint32_t pin() const { return state_.load() == State::Pairing ? pin_.load() : 0; }  // to show while pairing

    bool receive(uint8_t* out, size_t& len);  // a frame from the phone; false when none is waiting
    bool send(const uint8_t* frame, size_t len);  // one notification; false unless Ready
    void loop();  // the main loop's share: a new bond's housekeeping

    // The bonded phone's address ("" for none), and forgetting it: the phone must pair again.
    std::string bondedPhone() const;
    bool forgetBond();

    uint16_t mtu() const { return mtu_.load(); }
    std::string peer() const;  // the connected phone's address, or ""

    struct Stats {
        std::atomic<uint32_t> connects{0}, pairings{0}, pairingsFailed{0}, framesIn{0}, framesOut{0}, droppedIn{0};
    };
    const Stats& stats() const { return stats_; }

    // The last encryption's status and the last disconnection's reason, NimBLE's codes (-1: none yet): for the log.
    enum class Diag : uint8_t { EncChange, Disconnect, kCount };
    void noteDiag(Diag d, int code) { diag_[static_cast<size_t>(d)] = code; }
    int diag(Diag d) const { return diag_[static_cast<size_t>(d)].load(); }

    // NimBLE's side (ble_link.cpp's callbacks).
    void onConnect(uint16_t handle, const uint8_t peerAddr[6]);
    void onDisconnect();
    void onPassKey(uint32_t pin);
    void onAuthenticated(bool ok, bool encrypted);
    void onWrite(const uint8_t* data, size_t len);
    void onMtu(uint16_t mtu) { mtu_ = mtu; }

   private:
    bool running_ = false;
    std::atomic<State> state_{State::Off};
    std::atomic<uint32_t> pin_{0};
    std::atomic<uint16_t> mtu_{23};
    std::atomic<uint16_t> handle_{0xFFFF};
    std::atomic<bool> prune_{false};  // a new bond: the others go (from the main loop)
    uint8_t peer_[6] = {};
    void* queue_ = nullptr;  // QueueHandle_t
    void* tx_ = nullptr;     // BLECharacteristic*
    void* server_ = nullptr;  // BLEServer*
    Stats stats_;
    std::atomic<int> diag_[static_cast<size_t>(Diag::kCount)] = {{-1}, {-1}};
};

}  // namespace roro
