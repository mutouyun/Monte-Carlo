// P2 engine conformance, tactical fixed positions, reproducibility, registry
// and fallback tests (no network, deterministic seeds).
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cmath>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "five/core/position.hpp"
#include "five/core/rule_config.hpp"
#include "five/core/rule_plugin.hpp"
#include "five/core/ruleset.hpp"
#include "five/search/classic_mcts.hpp"
#include "five/search/engine_registry.hpp"
#include "five/search/mocks.hpp"
#include "five/service/game_service.hpp"
#include "five/service/model_registry.hpp"
#include "five/service/search_resolution.hpp"
#include "p2_test_client.hpp"

using namespace five;
using five::test::Json;
using five::test::JsonArray;
using five::test::JsonObject;

namespace {

std::shared_ptr<const core::RuleSet> make_ruleset() {
    auto result = core::RuleRegistry::builtin().create_ruleset("freestyle-gomoku", 1, core::RuleConfig{});
    if (result.is_err()) throw std::runtime_error("cannot create freestyle ruleset");
    return std::shared_ptr<const core::RuleSet>(std::move(result.value()));
}

core::Position play(const core::RuleSet& rules, std::initializer_list<std::pair<std::uint32_t, std::uint32_t>> coords) {
    core::Position position = rules.initial_position();
    for (const auto& [x, y] : coords) {
        const core::Move move = core::Move::from_xy(x, y, rules.geometry());
        auto applied = rules.apply(position, move);
        if (applied.is_err()) throw std::runtime_error("test position move illegal: " + applied.error().message);
        position = applied.value();
    }
    return position;
}

search::SearchConfig config_with_budget(std::uint64_t seed, std::uint64_t simulations, std::uint32_t threads) {
    search::SearchConfig config;
    config.schema_version = 1;
    config.engine_id = "classic-mcts";
    config.seed = seed;
    config.max_simulations = simulations;
    config.threads = threads;
    config.max_candidates = 8;
    return config;
}

search::SearchResult run_ok(const core::RuleSet& rules, const core::Position& root, const search::SearchConfig& config,
                            search::JobContext* context = nullptr, search::IProgressSink* sink = nullptr,
                            search::SearchDependencies* deps_override = nullptr) {
    search::ClassicMctsEngine engine;
    search::NullJobContext null_ctx;
    search::SearchDependencies deps;
    deps.rules = &rules;
    if (deps_override != nullptr) deps = *deps_override;
    auto result = engine.search(root, config, deps, context != nullptr ? *context : null_ctx, sink);
    if (result.is_err()) throw std::runtime_error("search failed: " + result.error().message);
    return result.value();
}

struct CancelAfterContext final : search::JobContext {
    std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
    int after_ms = 40;
    bool cancelled() const noexcept override {
        return std::chrono::steady_clock::now() - start >= std::chrono::milliseconds(after_ms);
    }
    std::optional<search::IClock::TimePoint> deadline() const noexcept override { return std::nullopt; }
};

struct DeadlineContext final : search::JobContext {
    search::IClock::TimePoint deadline_at = std::chrono::steady_clock::now() + std::chrono::milliseconds(40);
    bool cancelled() const noexcept override { return false; }
    std::optional<search::IClock::TimePoint> deadline() const noexcept override { return deadline_at; }
};

// Test engine that declares it consumes an evaluator (requires value) and
// delegates actual search to ClassicMctsEngine so it works without NN.
class UsesEvaluatorEngine final : public search::ISearchEngine {
public:
    search::EngineCapabilities capabilities() const override {
        search::EngineCapabilities caps;
        caps.engine_id = "uses-evaluator";
        caps.engine_version = "1.0.0";
        caps.api_version = five::kSearchApiVersion;
        caps.depth_semantics = "upper_bound";
        caps.uses_evaluator = true;
        caps.requires_value = true;
        caps.requires_policy = false;
        caps.supports_cancel = true;
        caps.supports_deadline = true;
        caps.supports_progress = true;
        caps.threads_supported = true;
        caps.determinism_profile = "threads=1;simulation_budget;delegates-classic";
        return caps;
    }
    five::Result<search::SearchResult, search::SearchError> search(
        const core::Position& root, const search::SearchConfig& config, const search::SearchDependencies& deps,
        search::JobContext& ctx, search::IProgressSink* sink) override {
        if (deps.rules == nullptr) {
            return five::Result<search::SearchResult, search::SearchError>::err(
                search::SearchError{search::search_error_code::kInvalidPosition, "rules missing", false});
        }
        if (deps.evaluator == nullptr) {
            return five::Result<search::SearchResult, search::SearchError>::err(
                search::SearchError{search::search_error_code::kInvalidConfig, "evaluator missing", false});
        }
        search::SearchConfig delegated = config;
        delegated.engine_id = "classic-mcts";
        search::ClassicMctsEngine classic;
        auto result = classic.search(root, delegated, deps, ctx, sink);
        if (result.is_err()) return result;
        search::SearchResult out = result.value();
        out.engine_id = "uses-evaluator";
        out.engine_version = "1.0.0";
        const search::EvaluatorCapabilities ec = deps.evaluator->capabilities();
        out.evaluator_id = ec.evaluator_id;
        out.evaluator_version = ec.evaluator_version;
        return five::Result<search::SearchResult, search::SearchError>::ok(std::move(out));
    }
};

class NoValueEvaluator final : public search::IEvaluator {
public:
    search::EvaluatorCapabilities capabilities() const override {
        search::EvaluatorCapabilities caps;
        caps.evaluator_id = "no-value";
        caps.evaluator_version = "0.1.0";
        caps.input_encoding_version = five::kInputEncodingVersion;
        caps.action_space_size = 225;
        caps.has_value = false;
        caps.has_policy = true;
        return caps;
    }
    five::Result<search::EvalBatchResult, search::EvalError> evaluate_batch(
        five::Span<const search::EvalRequest>, search::JobContext&) override {
        return five::Result<search::EvalBatchResult, search::EvalError>::err(
            search::EvalError{"not_implemented", "unused", false});
    }
};

void register_custom_engine(search::EngineRegistry& registry, const std::string& id) {
    search::EngineRegistration registration;
    if (id == "uses-evaluator") {
        UsesEvaluatorEngine engine;
        registration.capabilities = engine.capabilities();
        registration.display_name = "Uses evaluator (test)";
        registration.description = "test engine requiring an evaluator value";
        registration.factory = [] { return std::unique_ptr<search::ISearchEngine>(new UsesEvaluatorEngine()); };
    } else {
        search::MockSearchEngine engine;
        registration.capabilities = engine.capabilities();
        registration.display_name = "Mock P1 engine";
        registration.description = "P1 mock engine used for P2 registry selection tests";
        registration.factory = [] { return std::unique_ptr<search::ISearchEngine>(new search::MockSearchEngine()); };
    }
    std::string error;
    if (!registry.register_engine(std::move(registration), &error)) throw std::runtime_error(error);
}

void register_model(service::ModelRegistry& models, const std::string& id, bool available,
                    std::string unavailable_reason = {}) {
    service::ModelRegistration model;
    model.model_id = id;
    model.model_version = "1.0.0";
    model.display_name = "Test model " + id;
    model.available = available;
    model.unavailable_reason = std::move(unavailable_reason);
    model.evaluator_id = id == "no-value-model" ? "no-value" : "uniform-v1";
    model.evaluator_version = "1.0.0";
    model.input_encoding_version = five::kInputEncodingVersion;
    model.format = "builtin";
    model.backend_id = "test";
    if (id == "no-value-model") {
        model.evaluator_factory = [] { return std::unique_ptr<search::IEvaluator>(new NoValueEvaluator()); };
    } else if (available) {
        model.evaluator_factory = [] { return std::unique_ptr<search::IEvaluator>(new search::UniformEvaluator()); };
    }
    std::string error;
    if (!models.register_model(std::move(model), &error)) throw std::runtime_error(error);
}

service::SearchRequest base_request() {
    service::SearchRequest request;
    request.max_simulations = 20;
    request.threads = 1;
    request.seed = 1234;
    return request;
}

void test_capabilities_and_reproducibility() {
    auto rules = make_ruleset();
    const core::Position root = play(*rules, {{7, 7}, {8, 8}});
    search::ClassicMctsEngine engine;
    const search::EngineCapabilities caps = engine.capabilities();
    FIVE_CHECK(caps.engine_id == "classic-mcts");
    FIVE_CHECK(caps.engine_version == "1.0.0");
    FIVE_CHECK(caps.depth_semantics == "upper_bound");
    FIVE_CHECK(!caps.uses_evaluator);
    FIVE_CHECK(!caps.requires_value);
    FIVE_CHECK(caps.supports_cancel && caps.supports_deadline && caps.supports_progress);
    FIVE_CHECK(caps.max_simulations_overshoot_bound == 0);
    FIVE_CHECK(caps.threads_supported);

    const auto config = config_with_budget(424242, 300, 1);
    const search::SearchResult a = run_ok(*rules, root, config);
    const search::SearchResult b = run_ok(*rules, root, config);
    FIVE_CHECK(a.engine_id == "classic-mcts");
    FIVE_CHECK(a.stop_reason == search::StopReason::MaxSimulations);
    FIVE_CHECK(a.stats.simulations == 300);
    FIVE_CHECK(a.stats.seed_used == 424242);
    FIVE_CHECK(a.stats.threads_effective == 1);
    FIVE_CHECK(a.stats.nodes >= 1);
    FIVE_CHECK(a.stats.depth >= 1);
    FIVE_CHECK(a.best_move.has_value());
    FIVE_CHECK(a.root_value.has_value());
    FIVE_CHECK(a.pv.has_value() && a.pv->size() == 1 && a.best_move.has_value() &&
               a.pv->front().index == a.best_move->index);
    FIVE_CHECK(!a.candidates.empty());
    FIVE_CHECK(!a.candidates.empty() && a.best_move.has_value() &&
               a.candidates.front().move.index == a.best_move->index);
    for (std::size_t i = 0; i < a.candidates.size(); ++i) {
        auto legal = rules->is_legal(root, a.candidates[i].move);
        FIVE_CHECK(legal.is_ok() && legal.value());
        FIVE_CHECK(a.candidates[i].visits > 0);
        FIVE_CHECK(a.candidates[i].q >= -1.0f && a.candidates[i].q <= 1.0f);
        FIVE_CHECK(a.candidates[i].prior > 0.0f);
        if (i > 0) {
            const auto& prev = a.candidates[i - 1];
            FIVE_CHECK(prev.visits > a.candidates[i].visits ||
                       (prev.visits == a.candidates[i].visits && prev.move.index < a.candidates[i].move.index));
        }
    }
    FIVE_CHECK(a.best_move.has_value() && b.best_move.has_value() &&
               a.best_move->index == b.best_move->index);
    FIVE_CHECK(a.stats.simulations == b.stats.simulations && a.stats.nodes == b.stats.nodes &&
               a.stats.depth == b.stats.depth);
    FIVE_CHECK(a.candidates.size() == b.candidates.size());
    for (std::size_t i = 0; i < std::min(a.candidates.size(), b.candidates.size()); ++i) {
        FIVE_CHECK(a.candidates[i].move.index == b.candidates[i].move.index);
        FIVE_CHECK(a.candidates[i].visits == b.candidates[i].visits);
        FIVE_CHECK(a.candidates[i].q == b.candidates[i].q);
        FIVE_CHECK(a.candidates[i].score == b.candidates[i].score);
    }
    FIVE_CHECK(a.root_value.has_value() && b.root_value.has_value() && *a.root_value == *b.root_value);
}

void test_threads_and_budgets() {
    auto rules = make_ruleset();
    const core::Position root = play(*rules, {{7, 7}, {8, 8}, {6, 6}});
    for (const std::uint32_t threads : {1u, 2u, 4u}) {
        const auto config = config_with_budget(77, 150, threads);
        const search::SearchResult result = run_ok(*rules, root, config);
        FIVE_CHECK(result.stop_reason == search::StopReason::MaxSimulations);
        FIVE_CHECK(result.stats.simulations == 150);
        FIVE_CHECK(result.stats.threads_effective >= 1);
        FIVE_CHECK(result.stats.threads_effective <= threads);
        FIVE_CHECK(result.stats.threads_effective <= std::max(1u, std::thread::hardware_concurrency()));
        FIVE_CHECK(result.best_move.has_value());
        for (const auto& candidate : result.candidates) {
            auto legal = rules->is_legal(root, candidate.move);
            FIVE_CHECK(legal.is_ok() && legal.value());
        }
    }
    // max_depth is an upper bound and stops the search with stop_reason=max_depth.
    search::SearchConfig depth_config = config_with_budget(11, 500, 1);
    depth_config.max_depth = 2;
    const search::SearchResult depth_result = run_ok(*rules, root, depth_config);
    FIVE_CHECK(depth_result.stop_reason == search::StopReason::MaxDepth);
    FIVE_CHECK(depth_result.stats.depth <= 2);
    FIVE_CHECK(depth_result.stats.simulations <= 500);
    FIVE_CHECK(depth_result.stats.simulations >= 1);
    FIVE_CHECK(depth_result.best_move.has_value());
    // time_limit is a soft upper bound: stop_reason=time_limit, bounded overshoot.
    search::SearchConfig time_config = config_with_budget(99, 0, 1);
    time_config.max_simulations.reset();
    time_config.time_limit_ms = 80;
    const auto started = std::chrono::steady_clock::now();
    const search::SearchResult time_result = run_ok(*rules, root, time_config);
    const auto wall_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                             std::chrono::steady_clock::now() - started).count();
    FIVE_CHECK(time_result.stop_reason == search::StopReason::TimeLimit);
    FIVE_CHECK(time_result.stats.simulations > 0);
    FIVE_CHECK(time_result.stats.seed_used == 99);
    FIVE_CHECK(time_result.best_move.has_value());
    FIVE_CHECK(wall_ms < 3000);
    // Terminal root.
    const core::Position terminal_root = play(*rules, {{0, 0}, {0, 1}, {1, 0}, {1, 1}, {2, 0}, {2, 1},
                                                        {3, 0}, {3, 1}, {4, 0}});
    FIVE_CHECK(rules->terminal(terminal_root).is_terminal());
    const search::SearchResult terminal_result = run_ok(*rules, terminal_root, config_with_budget(1, 50, 1));
    FIVE_CHECK(terminal_result.stop_reason == search::StopReason::Terminal);
    FIVE_CHECK(!terminal_result.best_move.has_value());
    FIVE_CHECK(terminal_result.candidates.empty());
    FIVE_CHECK(terminal_result.stats.simulations == 0);
    FIVE_CHECK(terminal_result.stats.nodes == 1);
}

void test_cancel_deadline_and_invalid() {
    auto rules = make_ruleset();
    const core::Position root = play(*rules, {{7, 7}});
    search::SearchConfig cancel_config = config_with_budget(5, 10000000, 1);
    cancel_config.time_limit_ms = 30000;
    CancelAfterContext cancel_ctx;
    const auto started = std::chrono::steady_clock::now();
    const search::SearchResult cancelled = run_ok(*rules, root, cancel_config, &cancel_ctx);
    const auto wall_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                             std::chrono::steady_clock::now() - started).count();
    FIVE_CHECK(cancelled.stop_reason == search::StopReason::Cancelled);
    FIVE_CHECK(cancelled.best_move.has_value());
    FIVE_CHECK(wall_ms < 3000);

    DeadlineContext deadline_ctx;
    search::SearchConfig deadline_config = config_with_budget(6, 10000000, 1);
    deadline_config.time_limit_ms = 30000;
    const auto deadline_started = std::chrono::steady_clock::now();
    const search::SearchResult deadline_result = run_ok(*rules, root, deadline_config, &deadline_ctx);
    const auto deadline_wall = std::chrono::duration_cast<std::chrono::milliseconds>(
                                   std::chrono::steady_clock::now() - deadline_started).count();
    FIVE_CHECK(deadline_result.stop_reason == search::StopReason::Deadline);
    FIVE_CHECK(deadline_result.best_move.has_value());
    FIVE_CHECK(deadline_wall < 3000);

    search::ClassicMctsEngine engine;
    search::NullJobContext null_ctx;
    search::SearchDependencies deps;
    deps.rules = rules.get();
    search::SearchConfig empty_config;
    empty_config.schema_version = 1;
    auto no_budget = engine.search(root, empty_config, deps, null_ctx, nullptr);
    FIVE_CHECK(no_budget.is_err() && no_budget.error().code == search::search_error_code::kInvalidConfig);
    auto bad_threads = engine.search(root, config_with_budget(1, 10, 0), deps, null_ctx, nullptr);
    FIVE_CHECK(bad_threads.is_err());
    search::SearchConfig with_options = config_with_budget(1, 10, 1);
    with_options.engine_options["unknown"] = true;
    auto bad_options = engine.search(root, with_options, deps, null_ctx, nullptr);
    FIVE_CHECK(bad_options.is_err() && bad_options.error().code == search::search_error_code::kInvalidConfig);
    search::SearchConfig other_engine = config_with_budget(1, 10, 1);
    other_engine.engine_id = "something-else";
    auto wrong_engine = engine.search(root, other_engine, deps, null_ctx, nullptr);
    FIVE_CHECK(wrong_engine.is_err() && wrong_engine.error().code == search::search_error_code::kEngineNotFound);
    search::SearchDependencies no_rules;
    auto no_rules_result = engine.search(root, config_with_budget(1, 10, 1), no_rules, null_ctx, nullptr);
    FIVE_CHECK(no_rules_result.is_err() &&
               no_rules_result.error().code == search::search_error_code::kInvalidPosition);
    // Engine option validation (rollout_policy / rollout_depth) and uniform policy.
    {
        search::SearchConfig bad_policy = config_with_budget(1, 10, 1);
        bad_policy.engine_options["rollout_policy"] = std::string("bogus");
        auto r = engine.search(root, bad_policy, deps, null_ctx, nullptr);
        FIVE_CHECK(r.is_err() && r.error().code == search::search_error_code::kInvalidConfig);
        search::SearchConfig bad_depth = config_with_budget(1, 10, 1);
        bad_depth.engine_options["rollout_depth"] = std::uint64_t(65);
        r = engine.search(root, bad_depth, deps, null_ctx, nullptr);
        FIVE_CHECK(r.is_err() && r.error().code == search::search_error_code::kInvalidConfig);
        search::SearchConfig uniform = config_with_budget(9, 60, 1);
        uniform.engine_options["rollout_policy"] = std::string("uniform");
        auto u1 = engine.search(root, uniform, deps, null_ctx, nullptr);
        auto u2 = engine.search(root, uniform, deps, null_ctx, nullptr);
        FIVE_CHECK(u1.is_ok() && u2.is_ok());
        if (u1.is_ok() && u2.is_ok()) {
            FIVE_CHECK(u1.value().best_move.has_value() && u2.value().best_move.has_value() &&
                       u1.value().best_move->index == u2.value().best_move->index);
            FIVE_CHECK(u1.value().stats.simulations == 60 && u1.value().stats.seed_used == 9);
        }
        search::SearchConfig tactical_zero = config_with_budget(9, 60, 1);
        tactical_zero.engine_options["rollout_depth"] = std::uint64_t(0);
        auto t0 = engine.search(root, tactical_zero, deps, null_ctx, nullptr);
        FIVE_CHECK(t0.is_ok() && t0.value().stats.simulations == 60);
    }
}

void test_tactics_and_selfplay() {
    auto rules = make_ruleset();
    // Immediate win: Black has an open four; either end wins.
    const core::Position win_root = play(*rules, {{1, 0}, {1, 1}, {2, 0}, {2, 1}, {3, 0}, {3, 1}, {4, 0}, {4, 1}});
    search::SearchConfig tactic = config_with_budget(7, 200, 1);
    tactic.max_depth = 8;
    const search::SearchResult win_result = run_ok(*rules, win_root, tactic);
    FIVE_CHECK(win_result.best_move.has_value());
    if (win_result.best_move.has_value()) {
        const auto applied = rules->apply(win_root, *win_result.best_move);
        FIVE_CHECK(applied.is_ok() && rules->terminal(applied.value()).status == core::GameStatus::Win);
        FIVE_CHECK(win_result.best_move->index == core::Move::from_xy(0, 0, rules->geometry()).index ||
                   win_result.best_move->index == core::Move::from_xy(5, 0, rules->geometry()).index);
    }
    // Block opponent's immediate five on a nearly-full board with exactly two
    // empty cells: White has four at (0..3,0) and (4,0) is the only winning
    // point (x=5 is Black, so it makes exactly five, not an overline); the
    // other empty cells are (8,0) and (6,0). Black to move: (4,0) blocks and
    // leads to a draw; any other move lets White win at (4,0). The periodic
    // pattern ((2x+y) mod 6 < 3, row 0 forced) leaves 111 Black + 111 White
    // stones and no five. Root has only 3 legal moves.
    std::vector<std::pair<std::uint32_t, std::uint32_t>> black_cells, white_cells;
    auto is_empty_cell = [](int x, int y) {
        return (x == 4 && y == 0) || (x == 6 && y == 0) || (x == 8 && y == 0);
    };
    for (int yy = 0; yy < 15; ++yy) {
        for (int xx = 0; xx < 15; ++xx) {
            if (is_empty_cell(xx, yy)) continue;
            char color = ((2 * xx + yy) % 6 < 3) ? 'B' : 'W';
            if (yy == 0 && xx <= 3) color = 'W';
            if (yy == 0 && xx == 5) color = 'B';
            if (color == 'B') black_cells.emplace_back(static_cast<std::uint32_t>(xx), static_cast<std::uint32_t>(yy));
            else white_cells.emplace_back(static_cast<std::uint32_t>(xx), static_cast<std::uint32_t>(yy));
        }
    }
    FIVE_CHECK(black_cells.size() == 111 && white_cells.size() == 111);
    core::Position block_root = rules->initial_position();
    for (std::size_t i = 0; i < black_cells.size(); ++i) {
        auto applied = rules->apply(block_root, core::Move::from_xy(black_cells[i].first, black_cells[i].second,
                                                                    rules->geometry()));
        FIVE_CHECK(applied.is_ok());
        if (applied.is_ok()) block_root = applied.value();
        applied = rules->apply(block_root, core::Move::from_xy(white_cells[i].first, white_cells[i].second,
                                                               rules->geometry()));
        FIVE_CHECK(applied.is_ok());
        if (applied.is_ok()) block_root = applied.value();
    }
    FIVE_CHECK(!rules->terminal(block_root).is_terminal());
    FIVE_CHECK(block_root.side_to_move() == core::Player::Black);
    FIVE_CHECK(rules->legal_moves(block_root).is_ok() && rules->legal_moves(block_root).value().size() == 3);
    search::SearchConfig block = config_with_budget(123, 200, 1);
    block.max_depth = 8;
    const search::SearchResult block_result = run_ok(*rules, block_root, block);
    FIVE_CHECK(block_result.best_move.has_value());
    if (block_result.best_move.has_value()) {
        FIVE_CHECK(block_result.best_move->index == core::Move::from_xy(4, 0, rules->geometry()).index);
    }
    // Fixed-seed small-budget self-play: full game, two runs identical.
    struct GameOutcome {
        std::vector<std::uint32_t> moves;
        std::uint64_t final_hash = 0;
        bool terminal = false;
        std::string result;
    };
    auto selfplay = [&]() {
        GameOutcome outcome;
        core::Position position = rules->initial_position();
        for (int ply = 0; ply < 225; ++ply) {
            if (rules->terminal(position).is_terminal()) break;
            search::SearchConfig step = config_with_budget(1000 + static_cast<std::uint64_t>(ply), 6, 1);
            step.max_depth = 8;
            step.max_candidates = 4;
            const search::SearchResult move_result = run_ok(*rules, position, step);
            if (!move_result.best_move.has_value()) break;
            auto applied = rules->apply(position, *move_result.best_move);
            if (applied.is_err()) break;
            outcome.moves.push_back(move_result.best_move->index);
            position = applied.value();
        }
        outcome.final_hash = position.position_hash();
        const auto terminal = rules->terminal(position);
        outcome.terminal = terminal.is_terminal();
        if (terminal.status == core::GameStatus::Win && terminal.winner.has_value()) {
            outcome.result = core::to_string(*terminal.winner);
        } else if (terminal.status == core::GameStatus::Draw) {
            outcome.result = "draw";
        } else {
            outcome.result = "ongoing";
        }
        return outcome;
    };
    const GameOutcome one = selfplay();
    const GameOutcome two = selfplay();
    FIVE_CHECK(!one.moves.empty());
    FIVE_CHECK(one.terminal);
    FIVE_CHECK(one.moves == two.moves);
    FIVE_CHECK(one.final_hash == two.final_hash);
    FIVE_CHECK(one.result == two.result);
    FIVE_CHECK(one.moves.size() <= 225);
    std::fprintf(stderr, "selfplay: plies=%zu result=%s hash=%016llx\n", one.moves.size(), one.result.c_str(),
                 static_cast<unsigned long long>(one.final_hash));
}

// AI/算法 P2 fixed tactical suite (tactical_suite.json, 8 cases). Default
// engine options (rollout_policy=tactical) must pass all cases at the suite's
// min_simulations_hint with the suite master seed and threads=1.
struct TacticCase {
    const char* id;
    std::vector<std::uint32_t> moves;
    std::vector<std::uint32_t> expected;
    std::uint64_t min_simulations;
};

void test_ai_tactical_suite() {
    auto rules = make_ruleset();
    const std::vector<TacticCase> cases = {
        {"tac-001-win-in-1-black", {109, 0, 110, 2, 111, 4, 112, 6}, {108, 113}, 1000},
        {"tac-002-win-in-1-white", {210, 82, 212, 97, 214, 112, 216, 127, 218}, {67, 142}, 1000},
        {"tac-003-block-win-in-1-black", {0, 109, 2, 110, 4, 111, 108, 112}, {113}, 1000},
        {"tac-004-block-win-in-1-white", {210, 108, 109, 2, 110, 4, 111, 6, 112}, {113}, 1000},
        {"tac-005-create-open-four-black", {110, 210, 111, 212, 112, 214, 0, 216}, {109, 113}, 2000},
        {"tac-006-double-four-black", {109, 107, 110, 37, 111, 210, 67, 212, 82, 214, 97, 216}, {112}, 3000},
        {"tac-007-exact-five-over-overline-black", {107, 210, 108, 212, 109, 214, 110, 216, 112, 218, 113, 220},
         {106}, 2000},
        {"tac-008-win-now-over-block-black", {109, 214, 110, 215, 111, 216, 112, 217}, {108, 113}, 1000},
    };
    int passed = 0;
    for (const TacticCase& c : cases) {
        core::Position pos = rules->initial_position();
        bool legal = true;
        for (const std::uint32_t idx : c.moves) {
            auto applied = rules->apply(pos, core::Move{idx});
            if (applied.is_err()) {
                legal = false;
                break;
            }
            pos = applied.value();
        }
        FIVE_CHECK(legal);
        if (!legal) continue;
        FIVE_CHECK(!rules->terminal(pos).is_terminal());
        search::SearchConfig config = config_with_budget(20261227, c.min_simulations, 1);
        const search::SearchResult result = run_ok(*rules, pos, config);
        const bool ok = result.best_move.has_value() &&
                        std::find(c.expected.begin(), c.expected.end(), result.best_move->index) != c.expected.end();
        if (ok) ++passed;
        FIVE_CHECK(ok);
        std::fprintf(stderr, "[tactical] %s %s best=%u simulations=%llu\n", c.id, ok ? "PASS" : "FAIL",
                     result.best_move.has_value() ? result.best_move->index : 9999u,
                     static_cast<unsigned long long>(result.stats.simulations));
    }
    FIVE_CHECK(passed == static_cast<int>(cases.size()));
}

void test_resolution_and_registries() {
    search::EngineRegistry engines;
    search::register_builtin_engines(engines);
    register_custom_engine(engines, "uses-evaluator");
    register_custom_engine(engines, "mock-p1");
    service::ModelRegistry models;
    register_model(models, "mock-model", true);
    register_model(models, "broken-model", false, "model_unavailable");
    register_model(models, "no-value-model", true);
    const service::SearchLimits limits = service::default_search_limits();
    const service::SearchRequest defaults = base_request();

    auto resolve = [&](const service::SearchRequest& request) {
        return service::resolve_search(request, limits, engines, models, service::default_difficulties());
    };
    {
        auto resolved = resolve(defaults);
        FIVE_CHECK(resolved.is_ok());
        if (resolved.is_ok()) {
            FIVE_CHECK(resolved.value().engine_id == "classic-mcts");
            FIVE_CHECK(resolved.value().config.max_simulations == 20);
            FIVE_CHECK(resolved.value().config.threads == 1);
            FIVE_CHECK(!resolved.value().fallback_used);
            FIVE_CHECK(!resolved.value().uses_evaluator);
        }
    }
    {
        service::SearchRequest request = base_request();
        request.difficulty = "easy";
        request.time_limit_ms = 50;
        request.max_simulations = 10;
        request.seed = 9;
        auto resolved = resolve(request);
        FIVE_CHECK(resolved.is_ok());
        if (resolved.is_ok()) {
            FIVE_CHECK(resolved.value().config.time_limit_ms == 50);
            FIVE_CHECK(resolved.value().config.max_simulations == 10);
            FIVE_CHECK(resolved.value().config.max_depth == 16);
            FIVE_CHECK(resolved.value().config.threads == 1);
            FIVE_CHECK(resolved.value().config.seed == 9);
            FIVE_CHECK(resolved.value().config.max_candidates == 8);
        }
    }
    {
        service::SearchRequest request = base_request();
        request.max_simulations.reset();
        request.threads.reset();
        request.seed.reset();
        auto resolved = resolve(request);
        FIVE_CHECK(resolved.is_ok());
        if (resolved.is_ok()) {
            FIVE_CHECK(resolved.value().config.time_limit_ms == limits.default_time_ms);
        }
    }
    {
        service::SearchRequest request = base_request();
        request.engine_id = "nope";
        auto resolved = resolve(request);
        FIVE_CHECK(resolved.is_err() && resolved.error().code == "unknown_engine");
    }
    {
        service::SearchRequest request = base_request();
        request.difficulty = "impossible";
        auto resolved = resolve(request);
        FIVE_CHECK(resolved.is_err() && resolved.error().code == "invalid_config");
    }
    {
        service::SearchRequest request = base_request();
        request.schema_version = 2;
        auto resolved = resolve(request);
        FIVE_CHECK(resolved.is_err() && resolved.error().code == "invalid_config");
    }
    for (const auto& mutate : std::vector<std::function<void(service::SearchRequest&)>>{
             [](service::SearchRequest& r) { r.time_limit_ms = 60001; },
             [](service::SearchRequest& r) { r.max_simulations = 0; },
             [](service::SearchRequest& r) { r.max_depth = 65; },
             [](service::SearchRequest& r) { r.threads = 9999; },
             [](service::SearchRequest& r) { r.max_candidates = 0; }}) {
        service::SearchRequest request = base_request();
        mutate(request);
        auto resolved = resolve(request);
        FIVE_CHECK(resolved.is_err() && resolved.error().code == "out_of_range" && !resolved.error().field.empty());
    }
    {
        service::SearchRequest request = base_request();
        request.model_id = "mock-model";
        auto resolved = resolve(request);
        FIVE_CHECK(resolved.is_ok());
        if (resolved.is_ok()) {
            FIVE_CHECK(resolved.value().engine_id == "classic-mcts");
            FIVE_CHECK(resolved.value().fallback_used);
            FIVE_CHECK(resolved.value().fallback_reason == "evaluator_not_used");
            FIVE_CHECK(resolved.value().model_id.empty());
            FIVE_CHECK(resolved.value().config.model_id.empty());
        }
    }
    {
        service::SearchRequest request = base_request();
        request.model_id = "missing-model";
        auto resolved = resolve(request);
        FIVE_CHECK(resolved.is_ok());
        if (resolved.is_ok()) {
            FIVE_CHECK(resolved.value().engine_id == "classic-mcts");
            FIVE_CHECK(resolved.value().fallback_used);
            FIVE_CHECK(resolved.value().fallback_reason == "model_not_found");
            FIVE_CHECK(resolved.value().model_id.empty());
        }
    }
    {
        service::SearchRequest request = base_request();
        request.model_id = "broken-model";
        auto resolved = resolve(request);
        FIVE_CHECK(resolved.is_ok());
        if (resolved.is_ok()) {
            FIVE_CHECK(resolved.value().fallback_used);
            FIVE_CHECK(resolved.value().fallback_reason == "model_unavailable");
        }
    }
    {
        service::SearchRequest request = base_request();
        request.engine_id = "uses-evaluator";
        request.model_id = "mock-model";
        auto resolved = resolve(request);
        FIVE_CHECK(resolved.is_ok());
        if (resolved.is_ok()) {
            FIVE_CHECK(resolved.value().engine_id == "uses-evaluator");
            FIVE_CHECK(resolved.value().uses_evaluator);
            FIVE_CHECK(resolved.value().evaluator_id == "uniform-v1");
            FIVE_CHECK(resolved.value().model_id == "mock-model");
            FIVE_CHECK(!resolved.value().fallback_used);
            FIVE_CHECK(resolved.value().evaluator != nullptr);
            auto engine = resolved.value().engine.factory();
            FIVE_CHECK(engine != nullptr);
            auto rules = make_ruleset();
            search::SearchDependencies deps;
            deps.rules = rules.get();
            deps.evaluator = resolved.value().evaluator.get();
            search::SearchConfig config = resolved.value().config;
            search::NullJobContext ctx;
            auto result = engine->search(rules->initial_position(), config, deps, ctx, nullptr);
            FIVE_CHECK(result.is_ok());
            if (result.is_ok()) {
                FIVE_CHECK(result.value().engine_id == "uses-evaluator");
                FIVE_CHECK(result.value().evaluator_id == "uniform-v1");
                FIVE_CHECK(result.value().stats.simulations == 20);
            }
        }
    }
    {
        service::SearchRequest request = base_request();
        request.engine_id = "uses-evaluator";
        auto resolved = resolve(request);
        FIVE_CHECK(resolved.is_ok());
        if (resolved.is_ok()) {
            FIVE_CHECK(resolved.value().engine_id == "classic-mcts");
            FIVE_CHECK(resolved.value().fallback_used);
            FIVE_CHECK(resolved.value().fallback_reason == "evaluator_incompatible");
        }
    }
    {
        service::SearchRequest request = base_request();
        request.engine_id = "uses-evaluator";
        request.model_id = "no-value-model";
        auto resolved = resolve(request);
        FIVE_CHECK(resolved.is_ok());
        if (resolved.is_ok()) {
            FIVE_CHECK(resolved.value().engine_id == "classic-mcts");
            FIVE_CHECK(resolved.value().fallback_used);
            FIVE_CHECK(resolved.value().fallback_reason == "evaluator_incompatible");
        }
    }
}

void test_service_selects_registered_mock_engine_and_model() {
    search::EngineRegistry engines;
    search::register_builtin_engines(engines);
    register_custom_engine(engines, "uses-evaluator");
    register_custom_engine(engines, "mock-p1");
    service::ModelRegistry models;
    register_model(models, "mock-model", true);
    service::ServiceOptions options;
    options.engine_registry = &engines;
    options.model_registry = &models;
    service::GameService service(options);
    test::Client client(service);
    Json resp = client.hello();
    FIVE_CHECK(test::resp_ok(resp));
    // hello must list the injected registry contents.
    {
        const Json data = test::resp_data(resp);
        bool has_mock = false, has_uses = false, has_model = false;
        for (const Json& engine : test::field(data, "engines").as_array()) {
            if (test::str(engine, "engine_id") == "mock-p1") has_mock = true;
            if (test::str(engine, "engine_id") == "uses-evaluator") has_uses = true;
        }
        for (const Json& model : test::field(data, "models").as_array()) {
            if (test::str(model, "model_id") == "mock-model") has_model = true;
        }
        FIVE_CHECK(has_mock && has_uses && has_model);
    }
    {
        JsonObject search;
        search["engine_id"] = Json("uses-evaluator");
        search["model_id"] = Json("mock-model");
        search["max_simulations"] = Json(12);
        search["threads"] = Json(1);
        search["seed"] = Json("5");
        Json game = test::make_game_spec(true, Json(std::move(search)));
        JsonObject payload;
        payload["game"] = std::move(game);
        Json new_game = client.request(2, "new_game", Json(std::move(payload)));
        FIVE_CHECK(test::resp_ok(new_game));
        const Json state = test::field(test::resp_data(new_game), "state");
        const std::string session = test::str(state, "session");
        FIVE_CHECK(test::u64(state, "state_version") == 1);
        JsonObject move;
        move["x"] = Json(7);
        move["y"] = Json(7);
        move["expected_version"] = Json(1);
        Json move_resp = client.request(3, "make_move", Json(std::move(move)), session);
        FIVE_CHECK(test::resp_ok(move_resp));
        const std::size_t mark = client.mark();
        JsonObject request_ai;
        request_ai["expected_version"] = Json(2);
        Json ai_resp = client.request(4, "request_ai", Json(std::move(request_ai)), session);
        FIVE_CHECK(test::resp_ok(ai_resp));
        Json finished;
        FIVE_CHECK(client.wait_event_after("search_finished", mark, &finished));
        {
            const Json payload = test::field(finished, "payload");
            FIVE_CHECK(test::str(payload, "outcome") == "completed");
            FIVE_CHECK(test::str(payload, "stop_reason") == "max_simulations");
            const Json stats = test::field(payload, "stats");
            FIVE_CHECK(test::str(stats, "engine_id") == "uses-evaluator");
            FIVE_CHECK(test::str(stats, "evaluator_id") == "uniform-v1");
            FIVE_CHECK(test::str(stats, "model_id") == "mock-model");
            FIVE_CHECK(!test::boolean(stats, "fallback_used"));
            FIVE_CHECK(test::field(stats, "fallback_reason").is_null());
            FIVE_CHECK(test::u64(stats, "simulations") == 12);
            FIVE_CHECK(test::str(stats, "seed_used") == "5");
        }
        Json moved;
        FIVE_CHECK(client.wait_event_after("move_made", mark, &moved));
        FIVE_CHECK(test::str(test::field(test::field(moved, "payload"), "move"), "source") == "ai");
    }
    {
        // mock-p1 (uses_evaluator=false) selectable by engine_id only.
        JsonObject search;
        search["engine_id"] = Json("mock-p1");
        search["seed"] = Json("8");
        Json game = test::make_game_spec(true, Json(std::move(search)));
        JsonObject payload;
        payload["game"] = std::move(game);
        Json new_game = client.request(5, "new_game", Json(std::move(payload)));
        FIVE_CHECK(test::resp_ok(new_game));
        const std::string session = test::str(test::field(test::resp_data(new_game), "state"), "session");
        JsonObject move;
        move["x"] = Json(7);
        move["y"] = Json(7);
        move["expected_version"] = Json(1);
        FIVE_CHECK(test::resp_ok(client.request(6, "make_move", Json(std::move(move)), session)));
        const std::size_t mark = client.mark();
        JsonObject request_ai;
        request_ai["expected_version"] = Json(2);
        FIVE_CHECK(test::resp_ok(client.request(7, "request_ai", Json(std::move(request_ai)), session)));
        Json finished;
        FIVE_CHECK(client.wait_event_after("search_finished", mark, &finished));
        const Json stats = test::field(test::field(finished, "payload"), "stats");
        FIVE_CHECK(test::str(stats, "engine_id") == "mock-p1");
        FIVE_CHECK(!test::boolean(stats, "fallback_used"));
    }
}

class ThreadSafeProgressSink final : public search::IProgressSink {
public:
    void on_progress(const search::SearchProgress& progress) override {
        std::lock_guard<std::mutex> lock(mutex_);
        events_.push_back(progress);
    }
    std::vector<search::SearchProgress> snapshot() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return events_;
    }
    std::size_t count() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return events_.size();
    }

private:
    mutable std::mutex mutex_;
    std::vector<search::SearchProgress> events_;
};

// P3a M1: multi-threaded search must emit periodic aggregated progress (not
// just one final snapshot), with monotonic/self-consistent statistics and no
// callbacks after search() returns. threads=1 keeps its existing path.
void test_multithread_progress() {
    auto rules = make_ruleset();
    const core::Position root = rules->initial_position();
    for (const std::uint32_t threads : {1u, 2u, 4u}) {
        search::SearchConfig config;
        config.schema_version = 1;
        config.engine_id = "classic-mcts";
        config.seed = 12345;
        config.time_limit_ms = 500;
        config.max_simulations = 5000000;
        config.max_depth = 64;
        config.threads = threads;
        config.max_candidates = 3;
        ThreadSafeProgressSink sink;
        const search::SearchResult result = run_ok(*rules, root, config, nullptr, &sink);
        const std::vector<search::SearchProgress> events = sink.snapshot();
        std::printf("[M1] requested_threads=%u events=%zu threads_effective=%u simulations=%llu\n", threads,
                    events.size(), result.stats.threads_effective,
                    static_cast<unsigned long long>(result.stats.simulations));
        FIVE_CHECK(events.size() > 1);
        FIVE_CHECK(result.stats.threads_effective >= 1 && result.stats.threads_effective <= threads);
        std::uint64_t prev_sims = 0;
        std::uint64_t prev_nodes = 0;
        std::uint32_t prev_depth = 0;
        std::uint64_t prev_elapsed = 0;
        for (const search::SearchProgress& event : events) {
            FIVE_CHECK(event.engine_id == "classic-mcts");
            FIVE_CHECK(event.stats.elapsed_ms >= prev_elapsed);
            FIVE_CHECK(event.stats.simulations >= prev_sims);
            FIVE_CHECK(event.stats.nodes >= prev_nodes);
            FIVE_CHECK(event.stats.nodes >= 1 && event.stats.nodes <= event.stats.simulations + 1);
            FIVE_CHECK(event.stats.depth >= prev_depth && event.stats.depth <= 64);
            FIVE_CHECK(event.stats.threads_effective == result.stats.threads_effective);
            FIVE_CHECK(event.stats.seed_used == result.stats.seed_used);
            FIVE_CHECK(!event.stats.evaluations.has_value());
            FIVE_CHECK(!event.candidates.empty() && event.candidates.size() <= 3);
            std::uint64_t candidate_visits = 0;
            for (std::size_t i = 0; i < event.candidates.size(); ++i) {
                const search::MoveStat& candidate = event.candidates[i];
                FIVE_CHECK(candidate.visits > 0 && candidate.visits <= event.stats.simulations);
                FIVE_CHECK(candidate.move.valid() && candidate.move.index < 225);
                if (i > 0) {
                    const search::MoveStat& prev = event.candidates[i - 1];
                    FIVE_CHECK(prev.visits > candidate.visits ||
                               (prev.visits == candidate.visits && prev.move.index < candidate.move.index));
                }
                candidate_visits += candidate.visits;
            }
            FIVE_CHECK(candidate_visits <= event.stats.simulations);
            FIVE_CHECK(event.best_move.has_value() && event.best_move->index == event.candidates[0].move.index);
            if (event.stats.elapsed_ms > 0) {
                const double expected_nps = static_cast<double>(event.stats.simulations) * 1000.0 /
                                            static_cast<double>(event.stats.elapsed_ms);
                FIVE_CHECK(std::fabs(event.stats.nps - expected_nps) <= 1e-6 * std::max(1.0, expected_nps));
            }
            prev_sims = event.stats.simulations;
            prev_nodes = event.stats.nodes;
            prev_depth = event.stats.depth;
            prev_elapsed = event.stats.elapsed_ms;
        }
        FIVE_CHECK(prev_sims <= result.stats.simulations);
        // No late callbacks after search() has returned (workers are joined).
        const std::size_t count_after_return = sink.count();
        std::this_thread::sleep_for(std::chrono::milliseconds(250));
        FIVE_CHECK(sink.count() == count_after_return);
    }
}

}  // namespace

int main() {
    try {
        test_capabilities_and_reproducibility();
        test_threads_and_budgets();
        test_cancel_deadline_and_invalid();
        test_tactics_and_selfplay();
        test_ai_tactical_suite();
        test_resolution_and_registries();
        test_service_selects_registered_mock_engine_and_model();
        test_multithread_progress();
    } catch (const std::exception& e) {
        std::fprintf(stderr, "FATAL: %s\n", e.what());
        return 2;
    }
    if (five::test::failures != 0) {
        std::fprintf(stderr, "classic_mcts_test FAILED: %d check(s)\n", five::test::failures);
        return 1;
    }
    std::printf("classic_mcts_test PASS\n");
    return 0;
}
