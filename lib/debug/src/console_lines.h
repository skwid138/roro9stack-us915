#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

// What a console line is, before it is run: the rules the three places that take a line (USB serial,
// the Debug Console, the Shell App) must agree on, so they are written once.
namespace roro::debug {

// A line that carries a secret is never echoed into the console, whose backlog a later Debug Console
// client reads, and isn't kept in the Shell's history (Q210, M5 Q306). The lines are:
//   debug token <value>                       (not `debug token new`, which carries none)
//   mesh key import <hex>
//   mesh login <who> <password>               (not `mesh login <who>`: the password kept)
//   mesh channel add <name><TAB><secret>      (not `mesh channel add #name`: anyone may derive it)
//   wifi add <ssid><TAB><password>
// The line is taken as the consoles run it: spaces around it don't count.
bool carriesSecret(const std::string& line);

// How such a line is shown instead: everything up to the secret, then "...". The line itself when it
// carries none.
std::string withoutSecret(const std::string& line);

// Hex digits, two per byte, nothing else (no spaces, no odd digit at the end): the bytes, and true.
// False, with `n` 0, for anything else, an empty text or more than `max` bytes.
bool parseHexBytes(const std::string& hex, uint8_t* out, size_t max, size_t& n);

}  // namespace roro::debug
