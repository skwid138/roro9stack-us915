#pragma once

#include <cstdint>
#include <string>

namespace roro::mesh {

// The rooms' passwords, as Settings keeps them (M6, Q341): one room a line, the first 8 bytes of its key
// in hex, a tab, the password (upstream sends 15 bytes of it at most). Typed once, on the device or in the
// MeshCore app; never shown again.
class RoomPasswords {
   public:
    static constexpr size_t kMaxPassword = 15;
    static constexpr size_t kMaxRooms = 12;

    explicit RoomPasswords(const std::string& text);
    bool find(const uint8_t key[32], std::string& password) const;
    bool has(const uint8_t key[32]) const;
    // The room's password, replacing one kept; false if it's too long, or 12 rooms are kept already.
    bool set(const uint8_t key[32], const std::string& password);
    void forget(const uint8_t key[32]);
    const std::string& text() const { return text_; }  // for Settings

   private:
    static std::string prefix(const uint8_t key[32]);
    std::string text_;
};

}  // namespace roro::mesh
