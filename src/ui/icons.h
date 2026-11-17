// Made by scripts/make_icons.py from assets/icons/*.png: change the pictures, not this file.
#pragma once

#include <cstdint>

namespace roro::icons {

// One bit a pixel, the leftmost first, a row after another: what Canvas::drawBitmap takes.
constexpr int kSize = 32;

extern const uint8_t asteroids[128];  // asteroids.png
extern const uint8_t folder_files[128];  // folder-files.png
extern const uint8_t folder_network[128];  // folder-network.png
extern const uint8_t folder_radio[128];  // folder-radio.png
extern const uint8_t folder_system[128];  // folder-system.png
extern const uint8_t games[128];  // games.png
extern const uint8_t gemini[128];  // gemini.png
extern const uint8_t gnss[128];  // gnss.png
extern const uint8_t irc[128];  // irc.png
extern const uint8_t lora[128];  // lora.png
extern const uint8_t mesh[128];  // mesh.png
extern const uint8_t mines[128];  // mines.png
extern const uint8_t notes[128];  // notes.png
extern const uint8_t pong[128];  // pong.png
extern const uint8_t settings[128];  // settings.png
extern const uint8_t shell[128];  // shell.png
extern const uint8_t snake[128];  // snake.png
extern const uint8_t ssh[128];  // ssh.png
extern const uint8_t storage[128];  // storage.png
extern const uint8_t system[128];  // system.png
extern const uint8_t tetris[128];  // tetris.png
extern const uint8_t twenty48[128];  // twenty48.png
extern const uint8_t wifi_tools[128];  // wifi-tools.png

}  // namespace roro::icons
