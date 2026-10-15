#include <unity.h>

#include <cmath>

#include "asteroids.h"
#include "mines.h"
#include "twenty48.h"

using namespace roro::games;

void setUp() {}
void tearDown() {}

// ---- Minesweeper ----

namespace {
uint16_t at(int col, int row) { return static_cast<uint16_t>(row * Mines::kCols + col); }
int countOpen(const Mines& m) {
    int n = 0;
    for (int r = 0; r < Mines::kRows; r++)
        for (int c = 0; c < Mines::kCols; c++) n += m.open(c, r);
    return n;
}
int countMines(const Mines& m) {
    int n = 0;
    for (int r = 0; r < Mines::kRows; r++)
        for (int c = 0; c < Mines::kCols; c++) n += m.mine(c, r);
    return n;
}
}  // namespace

void test_mines_the_first_dig_is_never_a_mine_and_opens_something() {
    for (uint32_t seed = 1; seed <= 30; seed++) {
        Mines m(seed);
        TEST_ASSERT_TRUE(m.phase() == Mines::Phase::Fresh);
        int col = static_cast<int>(seed * 7 % Mines::kCols), row = static_cast<int>(seed * 3 % Mines::kRows);
        uint8_t e = m.dig(col, row);
        TEST_ASSERT_TRUE(e & Mines::Opened);
        TEST_ASSERT_FALSE(e & Mines::Boom);
        TEST_ASSERT_EQUAL(Mines::kMines, countMines(m));
        TEST_ASSERT_EQUAL(0, m.around(col, row));  // nor is one next to it
        TEST_ASSERT_TRUE(countOpen(m) >= 4);       // so its neighbours opened too
        TEST_ASSERT_TRUE(m.phase() == Mines::Phase::Running);
    }
}

void test_mines_numbers_count_the_mines_around() {
    Mines m(1);
    const uint16_t where[] = {at(5, 5), at(6, 5), at(7, 6)};
    m.lay(where, 3);
    TEST_ASSERT_EQUAL(3, m.around(6, 6));  // all three touch it
    TEST_ASSERT_EQUAL(1, m.around(4, 4));  // only (5,5), by a corner
    TEST_ASSERT_EQUAL(2, m.around(6, 4));  // the two above which it sits
    TEST_ASSERT_EQUAL(0, m.around(20, 10));
}

void test_mines_an_empty_cell_opens_up_to_the_numbers() {
    Mines m(1);
    const uint16_t where[] = {at(0, 0)};
    m.lay(where, 1);
    m.dig(15, 6);
    TEST_ASSERT_EQUAL(Mines::kCols * Mines::kRows - 1, countOpen(m));  // everything but the mine
    TEST_ASSERT_TRUE(m.open(1, 1));
    TEST_ASSERT_FALSE(m.open(0, 0));
}

void test_mines_a_number_opens_alone() {
    Mines m(1);
    const uint16_t where[] = {at(5, 5)};
    m.lay(where, 1);
    TEST_ASSERT_EQUAL(Mines::Opened, m.dig(4, 4));
    TEST_ASSERT_EQUAL(1, countOpen(m));
}

void test_mines_digging_a_mine_loses() {
    Mines m(1);
    const uint16_t where[] = {at(5, 5), at(20, 3)};
    m.lay(where, 2);
    m.dig(4, 4);
    uint8_t e = m.dig(5, 5);
    TEST_ASSERT_TRUE(e & Mines::Boom);
    TEST_ASSERT_TRUE(m.phase() == Mines::Phase::Lost);
    TEST_ASSERT_EQUAL(0, m.dig(0, 0));  // nothing more
    TEST_ASSERT_EQUAL(0, m.flag(0, 0));
}

void test_mines_a_flag_guards_its_cell_and_counts() {
    Mines m(1);
    const uint16_t where[] = {at(5, 5)};
    m.lay(where, 1);
    TEST_ASSERT_EQUAL(Mines::kMines, m.minesLeft());
    TEST_ASSERT_EQUAL(Mines::Flagged, m.flag(5, 5));
    TEST_ASSERT_EQUAL(Mines::kMines - 1, m.minesLeft());
    TEST_ASSERT_EQUAL(0, m.dig(5, 5));  // not while it is flagged
    TEST_ASSERT_FALSE(m.open(5, 5));
    m.flag(5, 5);  // taken off
    TEST_ASSERT_EQUAL(Mines::kMines, m.minesLeft());
    m.dig(4, 4);
    TEST_ASSERT_EQUAL(0, m.flag(4, 4));  // an open cell takes no flag
}

void test_mines_a_number_with_its_flags_opens_the_rest() {
    Mines m(1);
    const uint16_t where[] = {at(5, 5), at(20, 3)};
    m.lay(where, 2);
    m.dig(4, 4);  // a 1
    TEST_ASSERT_EQUAL(0, m.dig(4, 4));  // no flag yet: nothing
    m.flag(5, 5);
    uint8_t e = m.dig(4, 4);
    TEST_ASSERT_TRUE(e & Mines::Opened);
    TEST_ASSERT_TRUE(m.open(3, 3));
    TEST_ASSERT_TRUE(m.open(4, 5));
    TEST_ASSERT_FALSE(m.open(5, 5));
}

void test_mines_a_wrong_flag_and_the_same_dig_loses() {
    Mines m(1);
    const uint16_t where[] = {at(5, 5), at(20, 3)};
    m.lay(where, 2);
    m.dig(4, 4);
    m.flag(3, 3);  // the wrong cell
    TEST_ASSERT_TRUE(m.dig(4, 4) & Mines::Boom);
}

void test_mines_opening_everything_else_wins() {
    Mines m(1);
    uint16_t many[Mines::kMines];
    for (int i = 0; i < Mines::kMines; i++) many[i] = at(i % Mines::kCols, i / Mines::kCols);  // the first row and part of the second
    m.lay(many, Mines::kMines);
    uint8_t all = 0;
    for (int r = 0; r < Mines::kRows; r++)
        for (int c = 0; c < Mines::kCols; c++)
            if (!m.mine(c, r)) all |= m.dig(c, r);
    TEST_ASSERT_TRUE(all & Mines::Won);
    TEST_ASSERT_FALSE(all & Mines::Boom);
    TEST_ASSERT_TRUE(m.phase() == Mines::Phase::Won);
}

void test_mines_the_clock_runs_from_the_first_dig_to_the_end() {
    Mines m(1);
    m.tick(5000);
    TEST_ASSERT_EQUAL(0, m.seconds());  // not before the first dig
    const uint16_t where[] = {at(5, 5), at(20, 3)};
    m.lay(where, 2);
    m.dig(4, 4);
    m.tick(2500);
    TEST_ASSERT_EQUAL(2, m.seconds());
    m.dig(5, 5);
    m.tick(9000);
    TEST_ASSERT_EQUAL(2, m.seconds());  // stopped
    m.start();
    TEST_ASSERT_EQUAL(0, m.seconds());
    TEST_ASSERT_EQUAL(0, countOpen(m));
}

// ---- 2048 ----

namespace {
void board(Twenty48& t, std::initializer_list<uint8_t> powers) {
    uint8_t p[16] = {};
    int i = 0;
    for (uint8_t v : powers) p[i++] = v;
    t.set(p);
}
int tiles(const Twenty48& t) {
    int n = 0;
    for (int r = 0; r < 4; r++)
        for (int c = 0; c < 4; c++) n += t.power(c, r) != 0;
    return n;
}
}  // namespace

void test_2048_starts_with_two_tiles() {
    for (uint32_t seed = 1; seed <= 20; seed++) {
        Twenty48 t(seed);
        TEST_ASSERT_EQUAL(2, tiles(t));
        TEST_ASSERT_EQUAL(0, t.score());
        TEST_ASSERT_FALSE(t.over());
    }
}

void test_2048_tiles_slide_to_the_side() {
    Twenty48 t(1);
    board(t, {0, 1, 0, 2,  0, 0, 0, 0,  0, 0, 0, 0,  0, 0, 0, 0});
    uint8_t e = t.slide(Twenty48::Dir::Left);
    TEST_ASSERT_TRUE(e & Twenty48::Moved);
    TEST_ASSERT_FALSE(e & Twenty48::Merged);
    TEST_ASSERT_EQUAL(2, t.value(0, 0));
    TEST_ASSERT_EQUAL(4, t.value(1, 0));
    TEST_ASSERT_EQUAL(3, tiles(t));  // and a new one came
}

void test_2048_two_alike_become_one_and_score() {
    Twenty48 t(1);
    board(t, {1, 1, 0, 0,  0, 0, 0, 0,  0, 0, 0, 0,  0, 0, 0, 0});
    uint8_t e = t.slide(Twenty48::Dir::Right);
    TEST_ASSERT_TRUE(e & Twenty48::Merged);
    TEST_ASSERT_EQUAL(4, t.value(3, 0));
    TEST_ASSERT_EQUAL(4, t.score());
}

void test_2048_a_tile_merges_once_a_move() {
    Twenty48 t(1);
    board(t, {1, 1, 1, 1,  2, 1, 1, 0,  0, 0, 0, 0,  0, 0, 0, 0});
    t.slide(Twenty48::Dir::Left);
    TEST_ASSERT_EQUAL(4, t.value(0, 0));  // 2 2 2 2 is 4 4, not 8
    TEST_ASSERT_EQUAL(4, t.value(1, 0));
    TEST_ASSERT_EQUAL(4, t.value(0, 1));  // 4 2 2 is 4 4, not 8
    TEST_ASSERT_EQUAL(4, t.value(1, 1));
    TEST_ASSERT_EQUAL(12, t.score());
}

void test_2048_the_pair_nearest_the_wall_merges_first() {
    Twenty48 t(1);
    board(t, {1, 1, 1, 0,  0, 0, 0, 0,  0, 0, 0, 0,  0, 0, 0, 0});
    t.slide(Twenty48::Dir::Right);
    TEST_ASSERT_EQUAL(4, t.value(3, 0));
    TEST_ASSERT_EQUAL(2, t.value(2, 0));
}

void test_2048_up_and_down() {
    Twenty48 t(1);
    board(t, {1, 0, 0, 0,  1, 0, 0, 0,  2, 0, 0, 0,  0, 0, 0, 0});
    t.slide(Twenty48::Dir::Down);
    TEST_ASSERT_EQUAL(4, t.value(0, 3));  // the 4 at the bottom...
    TEST_ASSERT_EQUAL(4, t.value(0, 2));  // ...and the two 2s made into one above it
    board(t, {0, 0, 0, 3,  0, 0, 0, 0,  0, 0, 0, 3,  0, 0, 0, 0});
    t.slide(Twenty48::Dir::Up);
    TEST_ASSERT_EQUAL(16, t.value(3, 0));
}

void test_2048_a_move_that_moves_nothing_is_no_move() {
    Twenty48 t(1);
    board(t, {1, 2, 0, 0,  0, 0, 0, 0,  0, 0, 0, 0,  0, 0, 0, 0});
    TEST_ASSERT_EQUAL(0, t.slide(Twenty48::Dir::Left));
    TEST_ASSERT_EQUAL(0, t.slide(Twenty48::Dir::Up));
    TEST_ASSERT_EQUAL(2, tiles(t));  // no new tile either
}

void test_2048_reaching_2048_is_said_once() {
    Twenty48 t(1);
    board(t, {10, 10, 0, 0,  10, 10, 0, 0,  0, 0, 0, 0,  0, 0, 0, 0});
    uint8_t e = t.slide(Twenty48::Dir::Left);
    TEST_ASSERT_TRUE(e & Twenty48::Reached);
    TEST_ASSERT_TRUE(t.reached());
    TEST_ASSERT_EQUAL(2048, t.value(0, 0));
    TEST_ASSERT_FALSE(t.over());  // and it goes on
    board(t, {10, 10, 0, 0,  0, 0, 0, 0,  0, 0, 0, 0,  0, 0, 0, 0});
    TEST_ASSERT_FALSE(t.slide(Twenty48::Dir::Left) & Twenty48::Reached);
}

void test_2048_is_over_when_nothing_can_move() {
    Twenty48 t(1);
    board(t, {1, 2, 1, 2,  2, 1, 2, 1,  1, 2, 1, 2,  2, 1, 2, 1});
    TEST_ASSERT_TRUE(t.over());
    TEST_ASSERT_EQUAL(0, t.slide(Twenty48::Dir::Left));
    // One pair left: it is not over, and the pair can be made into one.
    board(t, {1, 2, 1, 2,  2, 1, 2, 1,  1, 2, 1, 2,  2, 1, 3, 3});
    TEST_ASSERT_FALSE(t.over());
    uint8_t e = t.slide(Twenty48::Dir::Left);
    TEST_ASSERT_TRUE(e & Twenty48::Merged);
    TEST_ASSERT_EQUAL(16, t.score());
}

void test_2048_the_same_seed_is_the_same_game() {
    Twenty48 a(9), b(9);
    const Twenty48::Dir moves[] = {Twenty48::Dir::Left, Twenty48::Dir::Up, Twenty48::Dir::Right, Twenty48::Dir::Down};
    for (int i = 0; i < 60; i++) {
        a.slide(moves[i % 4]);
        b.slide(moves[i % 4]);
    }
    for (int r = 0; r < 4; r++)
        for (int c = 0; c < 4; c++) TEST_ASSERT_EQUAL(a.power(c, r), b.power(c, r));
    TEST_ASSERT_EQUAL(a.score(), b.score());
}

void test_2048_new_tiles_are_twos_and_sometimes_fours() {
    int twos = 0, fours = 0;
    for (uint32_t seed = 1; seed <= 300; seed++) {
        Twenty48 t(seed);
        for (int r = 0; r < 4; r++)
            for (int c = 0; c < 4; c++) {
                twos += t.value(c, r) == 2;
                fours += t.value(c, r) == 4;
            }
    }
    TEST_ASSERT_EQUAL(600, twos + fours);
    TEST_ASSERT_TRUE(fours > 20 && fours < 120);  // about one in ten
}

// ---- Asteroids ----

namespace {
Asteroids::Rock rockAt(float x, float y, uint8_t size, float vx = 0, float vy = 0) {
    Asteroids::Rock r{};
    r.x = x;
    r.y = y;
    r.vx = vx;
    r.vy = vy;
    r.size = size;
    return r;
}
void fly(Asteroids& a, float seconds, AsteroidsInput in = AsteroidsInput()) {
    for (float t = 0; t < seconds; t += 0.02f) a.step(0.02f, in);
}
}  // namespace

void test_asteroids_a_lean_is_a_turn() {
    TEST_ASSERT_EQUAL_FLOAT(0, tiltTurn(0.02f, 0));     // a steady hand: straight on
    TEST_ASSERT_EQUAL_FLOAT(0, tiltTurn(0.32f, 0.30f));  // around how it was held at the start
    TEST_ASSERT_TRUE(tiltTurn(0.2f, 0) > 0.3f && tiltTurn(0.2f, 0) < 0.7f);
    TEST_ASSERT_EQUAL_FLOAT(1, tiltTurn(0.6f, 0));
    TEST_ASSERT_EQUAL_FLOAT(-1, tiltTurn(-0.6f, 0));
    TEST_ASSERT_EQUAL_FLOAT(-tiltTurn(0.2f, 0), tiltTurn(-0.2f, 0));
}

void test_asteroids_a_wave_starts_away_from_the_ship() {
    for (uint32_t seed = 1; seed <= 20; seed++) {
        Asteroids a(seed);
        TEST_ASSERT_EQUAL(1, a.wave());
        TEST_ASSERT_EQUAL(3, a.rocks().size());
        for (auto& r : a.rocks()) {
            TEST_ASSERT_EQUAL(3, r.size);
            TEST_ASSERT_TRUE(std::hypot(r.x - a.shipX(), r.y - a.shipY()) > 40);
        }
        TEST_ASSERT_EQUAL(Asteroids::kLives, a.lives());
    }
}

void test_asteroids_the_ship_turns_and_thrusts() {
    Asteroids a(1);
    a.setRocks({rockAt(10, 10, 1)});
    AsteroidsInput in;
    in.turn = 1;
    fly(a, 0.5f, in);
    TEST_ASSERT_FLOAT_WITHIN(0.1, Asteroids::kTurnSpeed * 0.5f, a.shipAngle());
    a.placeShip(120, 60, 0);  // pointing up
    in = AsteroidsInput();
    in.thrust = true;
    fly(a, 0.5f, in);
    TEST_ASSERT_TRUE(a.shipY() < 50);
    TEST_ASSERT_FLOAT_WITHIN(1, 120, a.shipX());
    TEST_ASSERT_TRUE(a.thrusting());
    float y = a.shipY();
    fly(a, 3);  // no thrust: it drifts on, slowing
    TEST_ASSERT_TRUE(a.shipY() != y);
}

void test_asteroids_everything_wraps_round() {
    Asteroids a(1);
    a.setRocks({rockAt(235, 60, 1, 40, 0)});
    fly(a, 0.5f);
    TEST_ASSERT_TRUE(a.rocks()[0].x < 30);
    a.placeShip(120, 2, 0);
    AsteroidsInput in;
    in.thrust = true;
    fly(a, 0.3f, in);
    TEST_ASSERT_TRUE(a.shipY() > 100);  // out at the top, in at the bottom
}

void test_asteroids_a_bullet_breaks_a_rock_in_two() {
    Asteroids a(1);
    a.placeShip(120, 100, 0);
    a.setRocks({rockAt(120, 60, 3), rockAt(10, 10, 1)});
    AsteroidsInput in;
    in.fire = true;
    uint8_t all = a.step(0.02f, in);
    TEST_ASSERT_TRUE(all & Asteroids::Shot);
    for (int i = 0; i < 20; i++) all |= a.step(0.02f, AsteroidsInput());
    TEST_ASSERT_TRUE(all & Asteroids::Hit);
    TEST_ASSERT_EQUAL(20, a.score());
    int middle = 0;
    for (auto& r : a.rocks()) middle += r.size == 2;
    TEST_ASSERT_EQUAL(2, middle);
    TEST_ASSERT_EQUAL(0, a.bullets().size());  // spent on it
}

void test_asteroids_a_small_rock_is_gone_and_scores_most() {
    Asteroids a(1);
    a.placeShip(120, 100, 0);
    a.setRocks({rockAt(120, 70, 1), rockAt(10, 10, 1)});
    AsteroidsInput in;
    in.fire = true;
    a.step(0.02f, in);
    fly(a, 0.4f);
    TEST_ASSERT_EQUAL(100, a.score());
    TEST_ASSERT_EQUAL(1, a.rocks().size());
}

void test_asteroids_bullets_are_few_and_short_lived() {
    Asteroids a(1);
    a.setRocks({rockAt(10, 10, 1)});
    a.placeShip(120, 60, 1.57f);  // to the right, where nothing is
    AsteroidsInput in;
    in.fire = true;
    for (int i = 0; i < 10; i++) a.step(0.01f, in);
    TEST_ASSERT_EQUAL(Asteroids::kMaxBullets, a.bullets().size());
    fly(a, Asteroids::kBulletLife + 0.1f);
    TEST_ASSERT_EQUAL(0, a.bullets().size());
}

void test_asteroids_a_rock_costs_a_ship_and_the_last_ends_it() {
    Asteroids a(1);
    a.setRocks({rockAt(120, 60, 3)});
    a.placeShip(120, 60, 0);
    fly(a, 0.5f);  // shielded for a moment after coming in
    TEST_ASSERT_EQUAL(Asteroids::kLives, a.lives());
    uint8_t all = 0;
    for (int i = 0; i < 200 && !(all & Asteroids::Died); i++) all |= a.step(0.02f, AsteroidsInput());
    TEST_ASSERT_TRUE(all & Asteroids::Died);
    TEST_ASSERT_EQUAL(Asteroids::kLives - 1, a.lives());
    TEST_ASSERT_FALSE(a.shipShown());  // out for a moment, then back in the middle
    fly(a, Asteroids::kRespawnWait + 0.1f);
    TEST_ASSERT_TRUE(a.shipShown());
    TEST_ASSERT_TRUE(a.shielded());
    for (int life = 0; life < 2; life++) {
        a.setRocks({rockAt(a.shipX(), a.shipY(), 3)});
        fly(a, Asteroids::kShielded + Asteroids::kRespawnWait + 0.5f);
    }
    TEST_ASSERT_TRUE(a.over());
    TEST_ASSERT_EQUAL(0, a.lives());
    TEST_ASSERT_EQUAL(0, a.step(1, AsteroidsInput()));
}

void test_asteroids_the_last_rock_brings_the_next_wave() {
    Asteroids a(1);
    a.placeShip(120, 100, 0);
    a.setRocks({rockAt(120, 70, 1)});
    AsteroidsInput in;
    in.fire = true;
    uint8_t all = a.step(0.02f, in);
    for (int i = 0; i < 30; i++) all |= a.step(0.02f, AsteroidsInput());
    TEST_ASSERT_TRUE(all & Asteroids::Wave);
    TEST_ASSERT_EQUAL(2, a.wave());
    TEST_ASSERT_EQUAL(4, a.rocks().size());  // one more each wave
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_mines_the_first_dig_is_never_a_mine_and_opens_something);
    RUN_TEST(test_mines_numbers_count_the_mines_around);
    RUN_TEST(test_mines_an_empty_cell_opens_up_to_the_numbers);
    RUN_TEST(test_mines_a_number_opens_alone);
    RUN_TEST(test_mines_digging_a_mine_loses);
    RUN_TEST(test_mines_a_flag_guards_its_cell_and_counts);
    RUN_TEST(test_mines_a_number_with_its_flags_opens_the_rest);
    RUN_TEST(test_mines_a_wrong_flag_and_the_same_dig_loses);
    RUN_TEST(test_mines_opening_everything_else_wins);
    RUN_TEST(test_mines_the_clock_runs_from_the_first_dig_to_the_end);
    RUN_TEST(test_2048_starts_with_two_tiles);
    RUN_TEST(test_2048_tiles_slide_to_the_side);
    RUN_TEST(test_2048_two_alike_become_one_and_score);
    RUN_TEST(test_2048_a_tile_merges_once_a_move);
    RUN_TEST(test_2048_the_pair_nearest_the_wall_merges_first);
    RUN_TEST(test_2048_up_and_down);
    RUN_TEST(test_2048_a_move_that_moves_nothing_is_no_move);
    RUN_TEST(test_2048_reaching_2048_is_said_once);
    RUN_TEST(test_2048_is_over_when_nothing_can_move);
    RUN_TEST(test_2048_the_same_seed_is_the_same_game);
    RUN_TEST(test_2048_new_tiles_are_twos_and_sometimes_fours);
    RUN_TEST(test_asteroids_a_lean_is_a_turn);
    RUN_TEST(test_asteroids_a_wave_starts_away_from_the_ship);
    RUN_TEST(test_asteroids_the_ship_turns_and_thrusts);
    RUN_TEST(test_asteroids_everything_wraps_round);
    RUN_TEST(test_asteroids_a_bullet_breaks_a_rock_in_two);
    RUN_TEST(test_asteroids_a_small_rock_is_gone_and_scores_most);
    RUN_TEST(test_asteroids_bullets_are_few_and_short_lived);
    RUN_TEST(test_asteroids_a_rock_costs_a_ship_and_the_last_ends_it);
    RUN_TEST(test_asteroids_the_last_rock_brings_the_next_wave);
    return UNITY_END();
}
