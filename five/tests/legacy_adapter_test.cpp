// P2 legacy C API adapter smoke test (include/five.h -> RuleSet + ClassicMcts).
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <set>
#include <utility>
#include <vector>

#include "five.h"

namespace {

struct CallbackState {
    int callbacks = 0;
    std::size_t total = 0;
    std::size_t children = 0;
    bool invalid = false;
    std::vector<st_info> items;
};

void on_progress(void* p, std::size_t total, st_info* list, std::size_t size) {
    auto* state = static_cast<CallbackState*>(p);
    if (state == nullptr) return;
    ++state->callbacks;
    state->total = total;
    state->children = size;
    state->items.assign(list, list + size);
    if (size > 0 && list == nullptr) state->invalid = true;
    for (std::size_t i = 0; i < size && list != nullptr; ++i) {
        const st_info& item = list[i];
        if (item.x_ < 0 || item.x_ >= 15 || item.y_ < 0 || item.y_ >= 15) state->invalid = true;
        if (item.visits_ < 0 || item.win_ < 0) state->invalid = true;
        if (!(item.rate_ >= 0.0 && item.rate_ <= 1.0)) state->invalid = true;
        if (!std::isfinite(item.score_)) state->invalid = true;
    }
}

int failures = 0;

#define CHECK(cond)                                                                   \
    do {                                                                              \
        if (!(cond)) {                                                                \
            std::fprintf(stderr, "CHECK FAILED: %s (%s:%d)\n", #cond, __FILE__, __LINE__); \
            ++failures;                                                               \
        }                                                                             \
    } while (0)

bool free_cell(int x, int y, const std::set<std::pair<int, int>>& used) {
    return x >= 0 && x < 15 && y >= 0 && y < 15 && used.count({x, y}) == 0;
}

}  // namespace

int main() {
    CallbackState state;
    five_prepare(&on_progress, 8, 0, &state);  // limit=8 simulations, timeout=0 -> 1000 ms
    five_start_game();
    unsigned x = 15, y = 15;  // legacy "no human move"
    std::size_t visits = five_calc_next(&x, &y);
    CHECK(visits > 0);
    CHECK(x < 15 && y < 15);
    CHECK(state.callbacks >= 1);
    CHECK(state.total > 0);
    CHECK(!state.invalid);
    CHECK(!state.items.empty());
    if (!state.items.empty()) CHECK(state.items.front().visits_ == static_cast<int>(visits));
    std::set<std::pair<int, int>> used;
    used.insert({static_cast<int>(x), static_cast<int>(y)});

    // Human move (first free cell), then AI reply on the same game.
    int hx = -1, hy = -1;
    for (int yy = 0; yy < 15 && hx < 0; ++yy) {
        for (int xx = 0; xx < 15; ++xx) {
            if (free_cell(xx, yy, used)) {
                hx = xx;
                hy = yy;
                break;
            }
        }
    }
    CHECK(hx >= 0 && hy >= 0);
    unsigned pending_x = static_cast<unsigned>(hx), pending_y = static_cast<unsigned>(hy);
    const int callbacks_before = state.callbacks;
    visits = five_calc_next(&pending_x, &pending_y);
    CHECK(visits > 0);
    CHECK(pending_x < 15 && pending_y < 15);
    CHECK(!(static_cast<int>(pending_x) == hx && static_cast<int>(pending_y) == hy));
    CHECK(used.count({static_cast<int>(pending_x), static_cast<int>(pending_y)}) == 0);
    CHECK(state.callbacks == callbacks_before + 1);
    CHECK(!state.invalid);
    used.insert({static_cast<int>(pending_x), static_cast<int>(pending_y)});

    // five_start_game resets the board: a fresh first move is valid again.
    five_start_game();
    unsigned rx = 15, ry = 15;
    visits = five_calc_next(&rx, &ry);
    CHECK(visits > 0);
    CHECK(rx < 15 && ry < 15);
    CHECK(!state.invalid);

    // limit=1 + sticky timeout (-1 keeps the previous timeout value).
    CallbackState single;
    five_prepare(&on_progress, 1, static_cast<std::size_t>(-1), &single);
    five_start_game();
    unsigned sx = 15, sy = 15;
    visits = five_calc_next(&sx, &sy);
    CHECK(visits > 0);
    CHECK(sx < 15 && sy < 15);
    CHECK(single.callbacks == 1);
    CHECK(!single.invalid);

    // Null out-params are rejected without crashing.
    CHECK(five_calc_next(nullptr, &sy) == 0);
    CHECK(five_calc_next(&sx, nullptr) == 0);

    // Restart again after errors.
    five_start_game();
    unsigned nx = 15, ny = 15;
    CHECK(five_calc_next(&nx, &ny) > 0);
    CHECK(nx < 15 && ny < 15);

    if (failures != 0) {
        std::fprintf(stderr, "legacy_adapter_test FAILED: %d check(s)\n", failures);
        return 1;
    }
    std::printf("legacy_adapter_test PASS\n");
    return 0;
}
