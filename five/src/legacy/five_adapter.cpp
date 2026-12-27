// P2 legacy C API adapter (include/five.h) over the new rule/search stack.
//
// This adapter implements five_prepare / five_start_game / five_calc_next by
// delegating all rules to five_core::RuleSet (freestyle-gomoku) and all search
// to the registered ClassicMctsEngine (five_search). It does NOT copy any rule
// logic and does not resurrect the legacy Qt/GDI UI or the old MCTS engine.
//
// Legacy parameter mapping (documented in docs/p2-service-protocol/legacy-adapter.md):
//   limit   : finite -> SearchConfig.max_simulations (hard budget; clamp >= 1)
//             size_t(-1) -> ignored (no simulation cap; time budget still applies)
//   timeout : finite seconds N -> time_limit_ms = min(60000, (N + 1) * 1000)
//             (N = 0 -> 1000 ms, matching the old "one ~1s loop" scale)
//             size_t(-1) -> sticky previous value (initial 30 s -> 31000 ms)
//   call    : progress callback is invoked once per five_calc_next with the
//             final candidates (the P2 engine is synchronous, no 1 s loop UI).
// Behavior differences from P0 (intentional, P0 is contrast baseline only):
//   - first AI move is the engine's best move, not a hard-coded center (7,7);
//   - limit is a hard simulation budget for the engine, not a soft 1s-check cap;
//   - timeout maps to a time budget, not N+1 one-second progress loops.
#include "five.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cmath>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "five/core/position.hpp"
#include "five/core/rule_config.hpp"
#include "five/core/rule_plugin.hpp"
#include "five/core/ruleset.hpp"
#include "five/search/classic_mcts.hpp"
#include "five/search/engine_registry.hpp"
#include "five/search/search_config.hpp"
#include "five/search/search_engine.hpp"

namespace {

struct AdapterJobContext final : five::search::JobContext {
    bool cancelled() const noexcept override { return false; }
    std::optional<five::search::IClock::TimePoint> deadline() const noexcept override { return std::nullopt; }
};

struct AdapterState {
    std::mutex mutex;
    call_t call = nullptr;
    void* user = nullptr;
    std::size_t limit = std::size_t(-1);
    std::size_t timeout_seconds = 30;
    std::shared_ptr<const five::core::RuleSet> ruleset;
    five::core::Position position;
    bool initialized = false;
};

AdapterState& adapter_state() {
    static AdapterState state;
    return state;
}

std::shared_ptr<const five::core::RuleSet> make_freestyle_ruleset() {
    auto result = five::core::RuleRegistry::builtin().create_ruleset("freestyle-gomoku", 1,
                                                                     five::core::RuleConfig{});
    if (result.is_err()) return nullptr;
    return std::shared_ptr<const five::core::RuleSet>(std::move(result.value()));
}

void ensure_initialized(AdapterState& state) {
    if (state.initialized) return;
    state.ruleset = make_freestyle_ruleset();
    if (state.ruleset) state.position = state.ruleset->initial_position();
    state.initialized = true;
}

}  // namespace

void five_prepare(call_t call, std::size_t limit, std::size_t timeout, void* p) {
    auto& state = adapter_state();
    std::lock_guard<std::mutex> lock(state.mutex);
    state.call = call;
    state.user = p;
    state.limit = limit;
    if (timeout < std::size_t(-1)) state.timeout_seconds = timeout;
    ensure_initialized(state);
}

void five_start_game() {
    auto& state = adapter_state();
    std::lock_guard<std::mutex> lock(state.mutex);
    ensure_initialized(state);
    if (state.ruleset) state.position = state.ruleset->initial_position();
}

std::size_t five_calc_next(unsigned* px, unsigned* py) {
    if (px == nullptr || py == nullptr) return 0;
    auto& state = adapter_state();
    std::lock_guard<std::mutex> lock(state.mutex);
    ensure_initialized(state);
    if (!state.ruleset) return 0;
    const five::core::RuleSet& ruleset = *state.ruleset;
    const five::core::BoardGeometry geometry = ruleset.geometry();
    // Optional human move in *px/*py (legacy convention: (15,15) means none).
    if (geometry.in_bounds_xy(*px, *py)) {
        const five::core::Move move = five::core::Move::from_xy(*px, *py, geometry);
        auto legal = ruleset.is_legal(state.position, move);
        if (legal.is_ok() && legal.value()) {
            auto applied = ruleset.apply(state.position, move);
            if (applied.is_ok()) state.position = applied.value();
        }
    }
    if (ruleset.terminal(state.position).is_terminal()) return 0;
    const auto* engine_registration = five::search::EngineRegistry::builtin().find("classic-mcts");
    if (engine_registration == nullptr || !engine_registration->factory) return 0;
    std::unique_ptr<five::search::ISearchEngine> engine = engine_registration->factory();
    if (!engine) return 0;

    five::search::SearchConfig config;
    config.schema_version = 1;
    config.engine_id = "classic-mcts";
    config.threads = 1;
    config.max_candidates = 64;
    if (state.limit != std::size_t(-1)) {
        config.max_simulations = std::max<std::uint64_t>(1, static_cast<std::uint64_t>(state.limit));
    }
    const std::uint64_t timeout_ms =
        std::min<std::uint64_t>(60000, (static_cast<std::uint64_t>(state.timeout_seconds) + 1) * 1000);
    config.time_limit_ms = static_cast<std::uint32_t>(std::max<std::uint64_t>(1, timeout_ms));

    five::search::SearchDependencies deps;
    deps.rules = &ruleset;
    deps.evaluator = nullptr;
    deps.clock = nullptr;
    AdapterJobContext ctx;
    auto result = engine->search(state.position, config, deps, ctx, nullptr);
    if (result.is_err()) return 0;
    const five::search::SearchResult& search_result = result.value();
    if (!search_result.best_move.has_value()) return 0;
    const five::core::Move best = *search_result.best_move;
    auto applied = ruleset.apply(state.position, best);
    if (applied.is_err()) return 0;
    state.position = applied.value();
    *px = geometry.x_of(best.index);
    *py = geometry.y_of(best.index);

    if (state.call != nullptr) {
        std::vector<st_info> list;
        list.reserve(search_result.candidates.size());
        for (const auto& candidate : search_result.candidates) {
            st_info info{};
            info.x_ = static_cast<int>(geometry.x_of(candidate.move.index));
            info.y_ = static_cast<int>(geometry.y_of(candidate.move.index));
            double rate = (static_cast<double>(candidate.q) + 1.0) * 0.5;
            rate = std::max(0.0, std::min(1.0, rate));
            info.rate_ = rate;
            info.score_ = static_cast<double>(candidate.score);
            info.win_ = static_cast<int>(rate * static_cast<double>(candidate.visits));
            info.visits_ = static_cast<int>(std::min<std::uint64_t>(
                candidate.visits, static_cast<std::uint64_t>(2147483647)));
            list.push_back(info);
        }
        state.call(state.user, static_cast<std::size_t>(search_result.stats.simulations), list.data(), list.size());
    }
    if (!search_result.candidates.empty()) {
        return static_cast<std::size_t>(search_result.candidates.front().visits);
    }
    return 1;
}
