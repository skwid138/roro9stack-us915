#pragma once

#include <cstdint>
#include <string>

#include "meshcore_key.h"

namespace roro::mesh {

using meshcore::PublicKey;

// The rooms' passwords, as Settings keeps them (M6, Q341): one room a line, the first 8 bytes of its key
// in hex, a tab, the password (upstream sends 15 bytes of it at most). Typed once, on the device or in the
// MeshCore app; never shown again.
class RoomPasswords {
   public:
    static constexpr size_t kMaxPassword = 15;
    static constexpr size_t kMaxRooms = 12;

    explicit RoomPasswords(const std::string& text);
    bool find(const PublicKey& key, std::string& password) const;
    bool has(const PublicKey& key) const;
    // The room's password, replacing one kept; false if it's too long, or 12 rooms are kept already.
    bool set(const PublicKey& key, const std::string& password);
    void forget(const PublicKey& key);
    const std::string& text() const { return text_; }  // for Settings

   private:
    static std::string prefix(const PublicKey& key);
    std::string text_;
};

}  // namespace roro::mesh
