// Made by scripts/make_icons.py from assets/icons/*.png: change the pictures, not this file.
#pragma once

#include <cstdint>

namespace roro::icons {

// One bit a pixel, the leftmost first, a row after another, on a grid of kGrid x kGrid;
// widgets::icon() draws one at a scale: kSize pixels at 2, kLarge at 3.
constexpr int kGrid = 16;
constexpr int kSize = 2 * kGrid;
constexpr int kLarge = 3 * kGrid;

extern const uint8_t asteroids[32];  // asteroids.png
extern const uint8_t folder_local[32];  // folder-local.png
extern const uint8_t folder_network[32];  // folder-network.png
extern const uint8_t folder_radio[32];  // folder-radio.png
extern const uint8_t folder_system[32];  // folder-system.png
extern const uint8_t games[32];  // games.png
extern const uint8_t gemini[32];  // gemini.png
extern const uint8_t gnss[32];  // gnss.png
extern const uint8_t irc[32];  // irc.png
extern const uint8_t led[32];  // led.png
extern const uint8_t lora[32];  // lora.png
extern const uint8_t mesh[32];  // mesh.png
extern const uint8_t mines[32];  // mines.png
extern const uint8_t notes[32];  // notes.png
extern const uint8_t notifications[32];  // notifications.png
extern const uint8_t player[32];  // player.png
extern const uint8_t pong[32];  // pong.png
extern const uint8_t reminders[32];  // reminders.png
extern const uint8_t repeater_admin[32];  // repeater-admin.png
extern const uint8_t settings[32];  // settings.png
extern const uint8_t shell[32];  // shell.png
extern const uint8_t snake[32];  // snake.png
extern const uint8_t ssh[32];  // ssh.png
extern const uint8_t storage[32];  // storage.png
extern const uint8_t system[32];  // system.png
extern const uint8_t tetris[32];  // tetris.png
extern const uint8_t todo[32];  // todo.png
extern const uint8_t twenty48[32];  // twenty48.png
extern const uint8_t wifi_tools[32];  // wifi-tools.png

}  // namespace roro::icons
