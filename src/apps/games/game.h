#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "key_event.h"
#include "key_help.h"

namespace roro {

class Canvas;

// What a Game asks of the Games App that runs it.
class GameHost {
   public:
    virtual void beep(int hz, int ms) = 0;  // if Sound is on
    // The game is over: `score` is kept as the best if it beats it (Game::beats).
    virtual void ended(int score) = 0;
    virtual void redraw() = 0;

   protected:
    ~GameHost() = default;
};

// Where a Game stands. The App keeps it: it starts, pauses and ends every Game the same way.
enum class GameState : uint8_t { Ready, Playing, Paused, Over };

// What a Game is drawn with besides itself.
struct Standing {
    GameState state;
    int best;      // 0: none yet
    bool newBest;  // the game just ended set it
};

// One Game as the Games App runs it (issue #101). The rules are a state machine in lib/games; a Game
// gives it the keys and the time, beeps for what happens, and draws it.
class Game {
   public:
    explicit Game(GameHost& host) : host_(host) {}
    virtual ~Game() = default;

    virtual const char* name() const = 0;       // under its icon
    virtual const char* helpTitle() const = 0;  // "Games: Pong"
    virtual const char* bestKey() const = 0;    // where its best is kept in NVS
    virtual const uint8_t* icon() const = 0;
    virtual void help(std::vector<KeyHelp>& out) const = 0;

    virtual void start(uint32_t seed) = 0;  // a new game
    // A key that switches one of the Game's options, whatever the game is doing (Tetris's music,
    // Pong's tilting): false if it is not one.
    virtual bool optionKey(const KeyEvent& e) {
        (void)e;
        return false;
    }
    virtual void onKey(const KeyEvent& e) = 0;  // while it is played
    // `ms` gone by while it is played. True if it moves by itself: it is then drawn 30 times a second.
    virtual bool tick(uint32_t ms, uint32_t nowMs) = 0;
    virtual void draw(Canvas& c, const Standing& s) = 0;

    // Whether `score` beats `best` (0: none yet). More is better, but for Minesweeper's seconds.
    virtual bool beats(int score, int best) const { return score > best; }
    // Its best, under its icon in the row.
    virtual std::string bestLine(int best) const { return "best " + std::to_string(best); }
    // A Game that waits for a move (Minesweeper, 2048) does not keep the screen lit while it is played:
    // there a key is pressed, or nobody is playing.
    virtual bool keepsScreenOn() const { return true; }
    // 2048 has no clock: nothing to pause, and any key carries on.
    virtual bool hasClock() const { return true; }

   protected:
    GameHost& host_;
};

// A box in the middle of the field: where a Game stands when it is not running.
void drawBanner(Canvas& c, const std::string& title, const std::string& detail);

// The speaker mixes its channels: Tetris's tune has one, the beeps another, so a line cleared does
// not cut a note short.
constexpr int kTuneChannel = 0, kBeepChannel = 1;
void quietTune();  // the tune stops where it is

// The device's lean, both ways, from the accelerometer, smoothed. Asteroids is steered by leaning it
// left and right, Pong if asked by tilting it up and down: "level" is how it was held when the game
// began. One for both, as the App had it.
struct Tilt {
    float lean = 0, level = 0, pitch = 0, pitchLevel = 0;
    void read();
    void setLevel();  // however it is held now is "straight on"
};

}  // namespace roro
