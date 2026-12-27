// P0 headless driver for the legacy `five` engine.
//
// Drives the public C API (include/five.h) exactly as the legacy Qt/GDI UIs
// do: five_prepare -> five_start_game -> five_calc_next, where five_calc_next
// blocks for the configured number of ~1s loops and invokes the progress
// callback once per loop. No Qt, no GUI; engine behavior is unchanged.
//
// Usage:
//   five_headless smoke [--moves N] [--timeout N|unlimited] [--limit N|unlimited]
//   five_headless move  [--x X --y Y] [--timeout N|unlimited] [--limit N|unlimited]
//   five_headless --help
//
// Legacy parameter semantics (see docs/p0-baseline/README.md):
//   timeout = N  -> do_calc loops N+1 times (~N+1 seconds, N+1 callbacks)
//   timeout = unlimited (-1) -> keeps whatever timeout was set before (sticky;
//                               initial value is 30)
//   limit        -> rollout soft cap checked once per ~1s loop

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <utility>

#include "five.h"

namespace {

using Clock = std::chrono::steady_clock;

constexpr unsigned kNoMove = 15;  // coord(15, 15) is invalid -> "no player move"
constexpr std::size_t kUnlimited = std::size_t(-1);

struct CallbackState {
    Clock::time_point start{};
    int callbacks = 0;
    long long first_cb_ms = -1;
    long long last_cb_ms = -1;
    std::size_t last_total = 0;
    std::size_t max_total = 0;
    std::size_t last_children = 0;
    bool invalid = false;
    std::string invalid_reason;

    void mark_invalid(const std::string& reason) {
        if (!invalid) {
            invalid = true;
            invalid_reason = reason;
        }
    }
};

void on_progress(void* p, std::size_t t, st_info* l, std::size_t s) {
    auto* st = static_cast<CallbackState*>(p);
    if (st == nullptr) return;

    const long long ms =
        std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - st->start).count();
    ++st->callbacks;
    if (st->callbacks == 1) st->first_cb_ms = ms;
    st->last_cb_ms = ms;
    if (st->callbacks > 1 && t < st->last_total) st->mark_invalid("callback total decreased");
    st->last_total = t;
    st->max_total = std::max(st->max_total, t);
    st->last_children = s;

    if (s > 0 && l == nullptr) {
        st->mark_invalid("children > 0 with null list");
        return;
    }
    for (std::size_t i = 0; i < s && l != nullptr; ++i) {
        const st_info& c = l[i];
        if (c.x_ < 0 || c.x_ >= 15 || c.y_ < 0 || c.y_ >= 15) {
            st->mark_invalid("child coordinate out of range");
        }
        if (c.visits_ < 0 || c.win_ < 0) st->mark_invalid("child visits/win negative");
        if (!(c.rate_ >= 0.0 && c.rate_ <= 1.0)) st->mark_invalid("child rate outside [0,1]");
        if (!(c.score_ == c.score_)) st->mark_invalid("child score is NaN");
    }
}

struct EngineCall {
    unsigned x = kNoMove;    // in: player move; kNoMove means "AI moves first"
    unsigned y = kNoMove;
    std::size_t visits = 0;  // out: five_calc_next return value (best child visits)
    long long wall_ms = 0;
    CallbackState cb{};
};

EngineCall call_engine(unsigned x, unsigned y, std::size_t limit, std::size_t timeout) {
    EngineCall call;
    call.x = x;
    call.y = y;
    call.cb.start = Clock::now();
    five_prepare(&on_progress, limit, timeout, &call.cb);
    const auto t0 = Clock::now();
    call.visits = five_calc_next(&call.x, &call.y);
    call.wall_ms =
        std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - t0).count();
    return call;
}

void print_call(const char* label, const EngineCall& c) {
    std::printf(
        "%s wall_ms=%lld visits=%zu result=(%u,%u) callbacks=%d last_total=%zu max_total=%zu "
        "children=%zu cb_first_ms=%lld cb_last_ms=%lld%s%s\n",
        label, c.wall_ms, c.visits, c.x, c.y, c.cb.callbacks, c.cb.last_total, c.cb.max_total,
        c.cb.last_children, c.cb.first_cb_ms, c.cb.last_cb_ms,
        c.cb.invalid ? " callback_invalid=" : "", c.cb.invalid ? c.cb.invalid_reason.c_str() : "");
}

struct Occupied {
    bool used[15][15]{};
    void add(unsigned x, unsigned y) { used[y][x] = true; }
    bool free(unsigned x, unsigned y) const { return !used[y][x]; }
};

bool check_call(const EngineCall& c, const char* label, bool& ok) {
    bool local = true;
    auto require = [&](bool cond, const char* what) {
        if (!cond) {
            local = false;
            ok = false;
            std::printf("[FAIL] %s: %s\n", label, what);
        }
    };
    require(!c.cb.invalid, "callback payload invalid");
    require(c.cb.callbacks >= 1, "expected at least one progress callback");
    require(c.visits > 0, "expected positive visit count from five_calc_next");
    require(c.x < 15 && c.y < 15, "expected a valid board coordinate");
    require(c.cb.last_total > 0, "expected rollouts > 0 in last callback");
    return local;
}

int run_smoke(int moves, std::size_t limit, std::size_t timeout) {
    bool ok = true;
    std::printf("== five_headless smoke: moves=%d limit=%s timeout=%s ==\n", moves,
                limit == kUnlimited ? "unlimited" : std::to_string(limit).c_str(),
                timeout == kUnlimited ? "unlimited" : std::to_string(timeout).c_str());

    // 1) AI first move on an empty board.
    five_start_game();
    Occupied occ;
    EngineCall first = call_engine(kNoMove, kNoMove, limit, timeout);
    print_call("ai-first", first);
    check_call(first, "ai-first", ok);
    if (first.x < 15 && first.y < 15) {
        if (!(first.x == 7 && first.y == 7)) {
            ok = false;
            std::printf("[FAIL] ai-first: expected legacy first move (7,7)\n");
        }
        occ.add(first.x, first.y);
    }

    // 2) Player moves and receives AI replies.
    for (int i = 0; i < moves; ++i) {
        unsigned px = kNoMove;
        unsigned py = kNoMove;
        for (unsigned p = 0; p < 225 && px == kNoMove; ++p) {
            const unsigned x = p % 15;
            const unsigned y = p / 15;
            if (occ.free(x, y)) {
                px = x;
                py = y;
            }
        }
        if (px == kNoMove) {
            ok = false;
            std::printf("[FAIL] player-move: no free cell left\n");
            break;
        }
        if (!occ.free(px, py)) {
            ok = false;
            std::printf("[FAIL] player-move: chosen cell already occupied\n");
            break;
        }
        EngineCall reply = call_engine(px, py, limit, timeout);
        print_call("player+ai", reply);
        check_call(reply, "player+ai", ok);
        if (reply.x < 15 && reply.y < 15) {
            if (reply.x == px && reply.y == py) {
                ok = false;
                std::printf("[FAIL] player+ai: AI returned the player's own cell\n");
            }
            if (!occ.free(reply.x, reply.y)) {
                ok = false;
                std::printf("[FAIL] player+ai: AI returned an occupied cell\n");
            }
            occ.add(px, py);
            occ.add(reply.x, reply.y);
        }
    }

    // 3) Restart and verify a fresh game: first move must be (7,7) again.
    five_start_game();
    EngineCall restarted = call_engine(kNoMove, kNoMove, limit, timeout);
    print_call("after-restart", restarted);
    check_call(restarted, "after-restart", ok);
    if (restarted.x < 15 && restarted.y < 15) {
        if (!(restarted.x == 7 && restarted.y == 7)) {
            ok = false;
            std::printf("[FAIL] after-restart: expected legacy first move (7,7)\n");
        }
    }

    std::printf("SMOKE %s\n", ok ? "PASS" : "FAIL");
    return ok ? 0 : 1;
}

int run_move(int in_x, int in_y, std::size_t limit, std::size_t timeout) {
    const bool valid_input =
        (in_x >= 0 && in_x < 15 && in_y >= 0 && in_y < 15);
    const unsigned x_in = valid_input ? unsigned(in_x) : kNoMove;
    const unsigned y_in = valid_input ? unsigned(in_y) : kNoMove;

    five_start_game();
    EngineCall c = call_engine(x_in, y_in, limit, timeout);
    print_call("move", c);
    const int bad = (c.cb.invalid || c.cb.callbacks < 1 || c.x >= 15 || c.y >= 15 || c.visits == 0) ? 1 : 0;
    std::printf("{\"command\":\"move\",\"input\":{\"x\":%s,\"y\":%s},\"output\":{\"x\":%u,\"y\":%u,"
                "\"visits\":%zu},\"wall_ms\":%lld,\"callbacks\":%d,\"last_total_rollouts\":%zu}\n",
                valid_input ? std::to_string(in_x).c_str() : "null",
                valid_input ? std::to_string(in_y).c_str() : "null",
                c.x, c.y, c.visits, c.wall_ms, c.cb.callbacks, c.cb.last_total);
    return bad;
}

void usage(const char* argv0) {
    std::printf(
        "five_headless - P0 headless driver for the legacy five engine\n"
        "\n"
        "Usage:\n"
        "  %s smoke [--moves N] [--timeout N|unlimited] [--limit N|unlimited]\n"
        "      Drive AI first move, N player-move/AI-reply pairs, restart and exit.\n"
        "      Defaults: moves=2 timeout=0 limit=unlimited. Prints SMOKE PASS/FAIL.\n"
        "  %s move [--x X --y Y] [--timeout N|unlimited] [--limit N|unlimited]\n"
        "      One blocking five_calc_next call on a fresh game. Without --x/--y the\n"
        "      AI moves first on an empty board.\n"
        "\n"
        "Legacy semantics: timeout=N runs N+1 loops (~N+1 s, N+1 callbacks);\n"
        "timeout=unlimited (-1) keeps the previously set timeout; limit is a rollout\n"
        "soft cap checked once per ~1 s loop.\n",
        argv0, argv0);
}

bool parse_count(const char* text, std::size_t& out) {
    if (text == nullptr) return false;
    if (std::strcmp(text, "unlimited") == 0 || std::strcmp(text, "-1") == 0) {
        out = kUnlimited;
        return true;
    }
    char* end = nullptr;
    const unsigned long long v = std::strtoull(text, &end, 10);
    if (end == text || *end != '\0') return false;
    out = static_cast<std::size_t>(v);
    return true;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        usage(argv[0]);
        return 2;
    }
    const std::string cmd = argv[1];
    if (cmd == "--help" || cmd == "-h" || cmd == "help") {
        usage(argv[0]);
        return 0;
    }

    int moves = 2;
    int in_x = -1;
    int in_y = -1;
    std::size_t limit = kUnlimited;
    std::size_t timeout = 0;

    for (int i = 2; i < argc; ++i) {
        const std::string arg = argv[i];
        auto value = [&]() -> const char* {
            if (i + 1 >= argc) {
                std::printf("missing value for %s\n", arg.c_str());
                std::exit(2);
            }
            return argv[++i];
        };
        if (arg == "--moves") {
            moves = std::atoi(value());
            if (moves < 0) {
                std::printf("--moves must be >= 0\n");
                return 2;
            }
        } else if (arg == "--x") {
            in_x = std::atoi(value());
        } else if (arg == "--y") {
            in_y = std::atoi(value());
        } else if (arg == "--timeout") {
            if (!parse_count(value(), timeout)) {
                std::printf("bad --timeout value\n");
                return 2;
            }
        } else if (arg == "--limit") {
            if (!parse_count(value(), limit)) {
                std::printf("bad --limit value\n");
                return 2;
            }
        } else {
            std::printf("unknown option: %s\n", arg.c_str());
            usage(argv[0]);
            return 2;
        }
    }

    if (cmd == "smoke") return run_smoke(moves, limit, timeout);
    if (cmd == "move") return run_move(in_x, in_y, limit, timeout);

    std::printf("unknown command: %s\n", cmd.c_str());
    usage(argv[0]);
    return 2;
}
