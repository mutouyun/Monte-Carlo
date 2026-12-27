// P0 legacy-behavior contrast tests.
//
// These tests intentionally pin the CURRENT (unmodified, pre-refactor) behavior
// of the engine so that P1 can show exactly what changed. They are NOT a
// specification of the target rules: open-four-as-win, no draw, timeout~31
// loops, the soft limit and the occupied-cell overwrite are known legacy quirks
// that P1/P2 will replace (see decision records 4/6/8 of
// _team/reports/five-architecture-and-tech-plan.md).
//
// The implementation TU (src/five.cpp) is included directly so that the
// anonymous-namespace helpers (simulation(), do_calc()) can be exercised
// without changing the library.
//
// Usage: five_old_behavior_test [--slow]
//   --slow also runs the default timeout=30 (31 loops, ~31 s) case.

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <string>
#include <utility>
#include <vector>

#include "../src/five.cpp"

namespace {

using Clock = std::chrono::steady_clock;
constexpr std::size_t kUnlimited = std::size_t(-1);
constexpr unsigned kNoMove = 15;

int g_checks = 0;
int g_failures = 0;

void check(bool ok, const std::string& what) {
    ++g_checks;
    if (ok) {
        std::printf("  [PASS] %s\n", what.c_str());
    } else {
        ++g_failures;
        std::printf("  [FAIL] %s\n", what.c_str());
    }
}

using CoordList = std::vector<coord>;

// board::set() always places the next color and alternates, so a position is
// built as B,W,B,W,... and must have |B| == |W| (next Black) or
// |B| == |W| + 1 (next White).
bool fill_alternating(board& b, const CoordList& blacks, const CoordList& whites) {
    if (blacks.size() == whites.size()) {
        for (std::size_t i = 0; i < blacks.size(); ++i) {
            b.set(blacks[i]);
            b.set(whites[i]);
        }
        return b.next_pie() == Black;
    }
    if (blacks.size() == whites.size() + 1) {
        for (std::size_t i = 0; i < whites.size(); ++i) {
            b.set(blacks[i]);
            b.set(whites[i]);
        }
        b.set(blacks.back());
        return b.next_pie() == White;
    }
    return false;
}

// Calls board::set_and_check() (the same entry the search uses) for the
// completing move and compares with the pinned legacy outcome.
void pattern_case(const char* name, const char* shape, const CoordList& blacks,
                  const CoordList& whites, coord move, bool expect_win) {
    board b;
    const bool built = fill_alternating(b, blacks, whites);
    check(built, std::string(name) + ": position built");
    const piece_t mover = b.next_pie();
    const bool win = b.set_and_check(move);
    std::printf("    %-34s shape=%-9s mover=%s -> legacy over=%s (expected %s)\n", name, shape,
                mover == Black ? "Black" : "White", win ? "WIN" : "no", expect_win ? "WIN" : "no");
    check(win == expect_win, std::string(name) + ": legacy over() result");
}

void test_over_patterns() {
    std::printf("== legacy over()/set_and_check() patterns ==\n");
    // White dummies live on row 14 (far from the row-7 patterns); black
    // dummies live on row 0. Over only looks 4 cells along each direction.

    // 1. Exact five, Black: xxxxx on row 7.
    pattern_case("exact-five-black", "xxxxx", {{1, 7}, {2, 7}, {3, 7}, {4, 7}},
                 {{0, 14}, {1, 14}, {2, 14}, {3, 14}}, coord{5, 7}, true);

    // 2. Open four, Black: _xxxx_ (legacy treats it as an immediate win).
    pattern_case("open-four-black", "_xxxx_", {{5, 7}, {6, 7}, {7, 7}},
                 {{0, 14}, {1, 14}, {2, 14}}, coord{8, 7}, true);

    // 3. Blocked four, Black: Wxxxx_ (not a win in legacy code either).
    pattern_case("blocked-four-black", "Wxxxx_", {{5, 7}, {6, 7}, {7, 7}},
                 {{4, 7}, {0, 14}, {1, 14}}, coord{8, 7}, false);

    // 4. Overline, Black: xxxxxx (legacy stops counting at 4 -> true).
    pattern_case("overline-six-black", "xxxxxx", {{3, 7}, {4, 7}, {5, 7}, {6, 7}, {7, 7}},
                 {{0, 14}, {1, 14}, {2, 14}, {3, 14}, {4, 14}}, coord{8, 7}, true);

    // 5. Three in a row, Black: not a win.
    pattern_case("three-in-row-black", "_xxx_", {{5, 7}, {6, 7}},
                 {{0, 14}, {1, 14}}, coord{7, 7}, false);

    // 6. Exact five, White (5 Black dummies + 4 White stones -> White to move).
    pattern_case("exact-five-white", "xxxxx", {{0, 0}, {1, 0}, {2, 0}, {3, 0}, {4, 0}},
                 {{1, 7}, {2, 7}, {3, 7}, {4, 7}}, coord{5, 7}, true);

    // 7. Open four, White: _xxxx_.
    pattern_case("open-four-white", "_xxxx_", {{0, 0}, {1, 0}, {2, 0}, {3, 0}},
                 {{5, 7}, {6, 7}, {7, 7}}, coord{8, 7}, true);
}

void test_steps_occupancy() {
    std::printf("== legacy steps::set() occupied-cell overwrite ==\n");
    steps<int, -1> s;
    check(s.set(coord{3, 3}, 7), "steps::set first write accepted");
    check(s.set(coord{3, 3}, 9), "steps::set on an occupied cell is accepted (legacy bug)");
    check(s.size() == 2, "legacy: set_count_ incremented twice for one cell");
    check(s.get(coord{3, 3}) == 9, "legacy: occupied cell value is overwritten");

    board b;
    b.set(coord{7, 7});
    b.set(coord{7, 7});
    check(b.get_steps().size() == 2, "legacy: board::set twice on one cell counts two stones");
    check(b.get(coord{7, 7}) == White, "legacy: second set overwrites the piece (White)");
    check(b.next_pie() == Black, "legacy: turn toggles twice, back to Black");
}

void test_full_board_no_draw() {
    std::printf("== legacy full board: no draw ==\n");
    // 2-coloring color(x,y) = ((x + 2*y) mod 4) < 2. It has 113 Black and 112
    // White cells and no monochromatic run of 5 in any of the 4 directions
    // (max run is 2), so no over() fires. Pre-place 224 alternating stones and
    // let simulation() play the last cell (0,0).
    board b;
    std::vector<coord> blacks;
    std::vector<coord> whites;
    for (unsigned y = 0; y < 15; ++y) {
        for (unsigned x = 0; x < 15; ++x) {
            const unsigned v = (x + 2 * y) % 4;
            if (v < 2) {
                if (x == 0 && y == 0) continue;  // left empty for the final move
                blacks.push_back(coord{x, y});
            } else {
                whites.push_back(coord{x, y});
            }
        }
    }
    check(blacks.size() == 112 && whites.size() == 112,
          "full-board fixture: 112 Black + 112 White pre-placed");
    for (std::size_t i = 0; i < blacks.size(); ++i) {
        b.set(blacks[i]);
        b.set(whites[i]);
    }
    check(b.next_pie() == Black && !b.full() && b.get(coord{0, 0}) == Empty,
          "full-board fixture: 224 stones, Black to move, (0,0) empty");

    const bool r = simulation(b, coord{0, 0});
    check(b.full(), "full-board: board.full() true after the last move");
    check(r == false,
          "full-board without five: simulation() returns false (no draw; mover scored as loser)");
    std::printf("    simulation(full board, no five) = %s, full() = %s\n", r ? "true" : "false",
                b.full() ? "true" : "false");
}

struct ApiCb {
    Clock::time_point start{};
    int calls = 0;
    long long first_ms = -1;
    long long last_ms = -1;
    std::size_t last_t = 0;
    std::size_t max_t = 0;
    std::size_t last_children = 0;
    std::vector<long long> at_ms;
    bool invalid = false;
};

void api_cb(void* p, std::size_t t, st_info* l, std::size_t s) {
    auto* c = static_cast<ApiCb*>(p);
    if (c == nullptr) return;
    const long long ms =
        std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - c->start).count();
    ++c->calls;
    if (c->calls == 1) c->first_ms = ms;
    c->last_ms = ms;
    c->at_ms.push_back(ms);
    if (t < c->last_t) c->invalid = true;
    c->last_t = t;
    c->max_t = std::max(c->max_t, t);
    c->last_children = s;
    if (s > 0 && l == nullptr) c->invalid = true;
    for (std::size_t i = 0; i < s && l != nullptr; ++i) {
        if (l[i].x_ < 0 || l[i].x_ >= 15 || l[i].y_ < 0 || l[i].y_ >= 15) c->invalid = true;
        if (l[i].visits_ < 0 || l[i].win_ < 0) c->invalid = true;
        if (!(l[i].rate_ >= 0.0 && l[i].rate_ <= 1.0)) c->invalid = true;
        if (!(l[i].score_ == l[i].score_)) c->invalid = true;
    }
}

struct ApiRun {
    ApiCb cb;
    unsigned x = kNoMove;
    unsigned y = kNoMove;
    std::size_t visits = 0;
    long long wall_ms = 0;
};

ApiRun api_call(std::size_t limit, std::size_t timeout) {
    ApiRun run;
    run.cb.start = Clock::now();
    five_prepare(&api_cb, limit, timeout, &run.cb);
    five_start_game();
    const auto t0 = Clock::now();
    run.visits = five_calc_next(&run.x, &run.y);
    run.wall_ms =
        std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - t0).count();
    return run;
}

void print_api_run(const char* label, const ApiRun& r) {
    std::printf("    %-42s wall=%lldms callbacks=%d rollouts=%zu result=(%u,%u) visits=%zu at_ms=[",
                label, r.wall_ms, r.cb.calls, r.cb.last_t, r.x, r.y, r.visits);
    for (std::size_t i = 0; i < r.cb.at_ms.size(); ++i) {
        std::printf("%s%lld", i == 0 ? "" : ",", r.cb.at_ms[i]);
    }
    std::printf("]\n");
}

void test_api_timeouts(bool slow) {
    std::printf("== legacy API timeout / limit semantics ==\n");
    {
        const unsigned zero = 0;
        check(five_calc_next(nullptr, nullptr) == 0, "five_calc_next(nullptr, nullptr) returns 0");
        unsigned x = zero;
        check(five_calc_next(&x, nullptr) == 0, "five_calc_next(&x, nullptr) returns 0");
    }

    if (slow) {
        // First API call in this process: timeout__ still has its initial value 30.
        const ApiRun r = api_call(kUnlimited, kUnlimited);
        print_api_run("initial default timeout (initial value 30)", r);
        check(r.cb.calls == 31, "default initial timeout=30 -> 31 callbacks");
        check(r.wall_ms >= 30500 && r.wall_ms <= 45000, "timeout=30 -> ~31 s wall time");
        check(!r.cb.invalid, "timeout=30 callback payload sane");
        check(r.visits > 0 && r.x < 15 && r.y < 15 && r.x == 7 && r.y == 7,
              "timeout=30: valid result, empty-board first move is (7,7)");
    }

    {
        const ApiRun r = api_call(kUnlimited, 0);
        print_api_run("timeout=0", r);
        check(r.cb.calls == 1, "timeout=0 -> 1 loop / 1 callback");
        check(r.wall_ms >= 900, "timeout=0 -> still sleeps ~1 s before the single callback");
        check(!r.cb.invalid && r.cb.last_t > 0, "timeout=0: callback payload sane with rollouts");
        check(r.visits > 0 && r.x == 7 && r.y == 7, "timeout=0: empty-board AI first move is (7,7)");
    }

    {
        // timeout = size_t(-1) is the documented default. It must NOT reset
        // timeout__ to 30; it keeps the previous value (0 from the run above).
        const ApiRun r = api_call(kUnlimited, kUnlimited);
        print_api_run("timeout=unlimited after timeout=0 (sticky)", r);
        check(r.cb.calls == 1, "timeout=size_t(-1) keeps previous timeout 0 (sticky, not reset)");
    }

    {
        const ApiRun r = api_call(kUnlimited, 2);
        print_api_run("timeout=2", r);
        check(r.cb.calls == 3, "timeout=2 -> 3 loops / 3 callbacks");
        check(r.wall_ms >= 2900, "timeout=2 -> ~3 s wall time");
        check(!r.cb.invalid, "timeout=2 callback payload sane");
    }

    {
        const ApiRun r = api_call(1, 100);
        print_api_run("limit=1, timeout=100", r);
        check(r.cb.calls == 1, "limit=1 -> stops after the first ~1 s check (1 callback)");
        check(r.cb.last_t > 1, "limit=1 is a soft cap: rollouts overshoot the limit");
        check(r.wall_ms >= 900 && r.wall_ms < 5000, "limit=1 -> ~1 s wall time");
        check(!r.cb.invalid, "limit=1 callback payload sane");
        std::printf("    soft-cap overshoot: limit=1, rollouts=%zu (overshoot=%zu)\n", r.cb.last_t,
                    r.cb.last_t > 1 ? r.cb.last_t - 1 : 0);
    }
}

}  // namespace

int main(int argc, char** argv) {
    const bool slow = (argc > 1 && std::strcmp(argv[1], "--slow") == 0);
    std::printf("five_old_behavior_test (%s)\n", slow ? "with --slow" : "quick");

    test_over_patterns();
    test_steps_occupancy();
    test_full_board_no_draw();
    test_api_timeouts(slow);

    std::printf("\nRESULT: %s (%d checks, %d failures)\n", g_failures == 0 ? "PASS" : "FAIL",
                g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
