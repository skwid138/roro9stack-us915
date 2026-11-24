#include "memory_room.h"

namespace roro::memory {

namespace {
struct Named {
    Holder holder;
    const char* name;
};
// Bluetooth apart: it isn't closed, it's switched off, and that takes a restart.
const Named kClosable[] = {{Ssh, "SSH"},         {Scp, "the SCP copy"}, {Irc, "IRC"},
                           {Gemini, "the Gemini page"}, {Scanner, "the LoRa Scanner"}, {Mesh, "the mesh"}};
}  // namespace

std::string advice(uint16_t holders, uint16_t except) {
    holders &= static_cast<uint16_t>(~except);
    if (holders & Bluetooth) return "switch Bluetooth off (Settings > Network; it takes a restart)";
    std::string names[3];
    size_t n = 0;
    for (const Named& c : kClosable)
        if ((holders & c.holder) && n < 3) names[n++] = c.name;
    std::string out;
    if (n > 0) out = "close " + names[0];
    if (n == 2) out += " or " + names[1];
    if (n == 3) out += ", " + names[1] + " or " + names[2];
    if (holders & Player) out += out.empty() ? "stop the Player" : ", or stop the Player";  // stopped, not closed
    return out;
}

std::string refusal(const std::string& counts, uint16_t holders, uint16_t except) {
    std::string why = advice(holders, except);
    return "Not enough memory" + (counts.empty() ? std::string() : " (" + counts + ")") + ": " +
           (why.empty() ? "try again in a moment" : why);
}

}  // namespace roro::memory
