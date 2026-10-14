#include <unity.h>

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
    return UNITY_END();
}
