// P1 search/evaluator contract tests with the built-in P1 mocks
// (ctest: search.contract_mock).
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "five/core/game.hpp"
#include "five/core/rule_plugin.hpp"
#include "five/search/mocks.hpp"
#include "support/test_harness.hpp"
#include "support/test_util.hpp"

using namespace five::core;
using namespace five::search;
using five::Result;
using five::Span;
using five_test::check;
using five_test::idx;

namespace {

struct TestJobContext final : JobContext {
    bool cancel_flag = false;
    std::optional<IClock::TimePoint> deadline_value;
    bool cancelled() const noexcept override { return cancel_flag; }
    std::optional<IClock::TimePoint> deadline() const noexcept override { return deadline_value; }
};

struct FakeClock final : IClock {
    TimePoint now_value = TimePoint{};
    TimePoint now() const noexcept override { return now_value; }
};

struct RecordingSink final : IProgressSink {
    std::vector<SearchProgress> events;
    bool should_throw = false;
    void on_progress(const SearchProgress& progress) override {
        events.push_back(progress);
        if (should_throw) throw std::runtime_error("sink failure");
    }
};

bool finite(float v) { return std::isfinite(v); }

SearchConfig valid_config() {
    SearchConfig config;
    config.max_simulations = 100;
    config.threads = 4;
    config.seed = 42;
    config.max_candidates = 5;
    return config;
}

Position terminal_position(const RuleSet& rules) {
    const std::uint32_t moves[] = {idx(1, 7), idx(0, 14), idx(2, 7), idx(1, 14), idx(3, 7),
                                   idx(2, 14), idx(4, 7), idx(3, 14), idx(5, 7)};
    Position position = rules.initial_position();
    for (const std::uint32_t index : moves) {
        auto next = rules.apply(position, Move{index});
        if (next.is_ok()) position = next.value();
    }
    return position;
}

void test_uniform_evaluator(const RuleSet& rules) {
    std::printf("== UniformEvaluator contract ==\n");
    UniformEvaluator evaluator;
    const EvaluatorCapabilities caps = evaluator.capabilities();
    check(caps.evaluator_id == "uniform-v1" && !caps.evaluator_version.empty() &&
              caps.api_version == five::kSearchApiVersion,
          "capabilities: evaluator_id/version/api_version");
    check(caps.has_policy && caps.has_value && caps.supports_batch && caps.thread_safe && caps.deterministic,
          "capabilities: policy/value/batch/thread_safe/deterministic");
    check(caps.input_encoding_version == five::kInputEncodingVersion && caps.action_space_size == 225 &&
              caps.policy_semantics == "priors_masked_normalized" && caps.value_perspective == "side_to_move",
          "capabilities: encoding version, action space, policy/value semantics constants");

    TestJobContext ctx;
    const Position p0 = rules.initial_position();
    const Position p1 = rules.apply(p0, Move{112}).value();
    const Position p2 = rules.apply(p1, Move{0}).value();
    auto l0 = rules.legal_moves(p0).value();
    auto l1 = rules.legal_moves(p1).value();
    auto l2 = rules.legal_moves(p2).value();

    // EVAL-01: empty batch + ordered tags.
    {
        Span<const EvalRequest> empty;
        auto result = evaluator.evaluate_batch(empty, ctx);
        check(result.is_ok() && result.value().items.empty(), "empty batch -> empty result (no error)");
    }
    std::vector<EvalRequest> requests;
    requests.push_back(EvalRequest{&p0, &rules, Span<const Move>(l0), 0});
    requests.push_back(EvalRequest{&p1, &rules, Span<const Move>(l1), 7});
    requests.push_back(EvalRequest{&p2, &rules, Span<const Move>(l2), 42});
    EvalBatchResult batch0;
    {
        auto result = evaluator.evaluate_batch(Span<const EvalRequest>(requests), ctx);
        check(result.is_ok(), "batch of 3 requests accepted");
        if (result.is_ok()) {
            batch0 = result.value();
            check(batch0.items.size() == 3 && batch0.items[0].request_tag == 0 &&
                      batch0.items[1].request_tag == 7 && batch0.items[2].request_tag == 42,
                  "EVAL-01: same order/length, request_tag echoed");
            check(batch0.items[0].priors.size() == 225 && batch0.items[1].priors.size() == 225 &&
                      batch0.items[2].priors.size() == 225,
                  "EVAL-02: priors length == action_space_size (225)");
            bool shapes = true;
            for (std::size_t i = 0; i < batch0.items.size(); ++i) {
                const auto& item = batch0.items[i];
                const auto& legal = i == 0 ? l0 : (i == 1 ? l1 : l2);
                std::vector<bool> legal_mask(225, false);
                for (const Move& m : legal) legal_mask[m.index] = true;
                double sum = 0.0;
                bool illegal_zero = true;
                bool finite_ok = finite(item.value) && item.value >= -1.0f && item.value <= 1.0f;
                for (std::uint32_t k = 0; k < 225; ++k) {
                    const float v = item.priors[k];
                    finite_ok = finite_ok && finite(v) && v >= 0.0f;
                    if (v > 0.0f) sum += static_cast<double>(v);
                    if (!legal_mask[k] && v != 0.0f) illegal_zero = false;
                }
                shapes = shapes && illegal_zero && std::fabs(sum - 1.0) <= 1e-5 && finite_ok &&
                         item.value == 0.0f;
            }
            check(shapes, "EVAL-02/03: illegal priors exactly 0, legal sum == 1±1e-5, finite, value in [-1,1] (side-to-move 0.0)");
        }
    }
    // EVAL-04: single vs batch same item; shuffled order does not change results.
    if (batch0.items.size() == 3) {
        std::vector<EvalRequest> single_requests{requests[1]};
        auto single = evaluator.evaluate_batch(Span<const EvalRequest>(single_requests), ctx);
        check(single.is_ok() && single.value().items.size() == 1 &&
                  single.value().items[0].request_tag == 7 &&
                  single.value().items[0].value == batch0.items[1].value &&
                  single.value().items[0].priors == batch0.items[1].priors,
              "EVAL-04: single evaluation equals the same item inside a batch");
        std::vector<EvalRequest> shuffled{requests[2], requests[0], requests[1]};
        auto permuted = evaluator.evaluate_batch(Span<const EvalRequest>(shuffled), ctx);
        bool same = permuted.is_ok() && permuted.value().items.size() == 3;
        if (same) {
            same = permuted.value().items[0].request_tag == 42 &&
                   permuted.value().items[0].priors == batch0.items[2].priors &&
                   permuted.value().items[1].request_tag == 0 &&
                   permuted.value().items[1].priors == batch0.items[0].priors &&
                   permuted.value().items[2].request_tag == 7 &&
                   permuted.value().items[2].priors == batch0.items[1].priors;
        }
        check(same, "EVAL-04: shuffled batch order maps results by request order, values identical");
    }
    // EVAL-05: concurrent evaluate_batch calls give identical results.
    {
        std::vector<TestJobContext> contexts(4);
        std::vector<Result<EvalBatchResult, EvalError>> results(4,
            Result<EvalBatchResult, EvalError>::err(EvalError{"none", "", false}));
        std::vector<std::thread> threads;
        for (int t = 0; t < 4; ++t) {
            threads.emplace_back([&, t] {
                for (int i = 0; i < 50; ++i) {
                    results[static_cast<std::size_t>(t)] =
                        evaluator.evaluate_batch(Span<const EvalRequest>(requests), contexts[static_cast<std::size_t>(t)]);
                }
            });
        }
        for (auto& thread : threads) thread.join();
        bool all_same = true;
        for (auto& result : results) {
            all_same = all_same && result.is_ok() && result.value().items.size() == 3 &&
                       result.value().items[1].priors == batch0.items[1].priors;
        }
        check(all_same, "EVAL-05: 4 threads x 50 concurrent batches produce identical results");
    }
    // EVAL-07: invalid requests.
    {
        std::vector<EvalRequest> bad;
        bad.push_back(EvalRequest{nullptr, &rules, Span<const Move>(l0), 1});
        auto r1 = evaluator.evaluate_batch(Span<const EvalRequest>(bad), ctx);
        check(r1.is_err() && r1.error().code == eval_error_code::kInvalidRequest, "null position -> invalid_request");
        bad.clear();
        bad.push_back(EvalRequest{&p0, nullptr, Span<const Move>(l0), 1});
        auto r2 = evaluator.evaluate_batch(Span<const EvalRequest>(bad), ctx);
        check(r2.is_err() && r2.error().code == eval_error_code::kInvalidRequest, "null rules -> invalid_request");
        bad.clear();
        bad.push_back(EvalRequest{&p0, &rules, Span<const Move>(), 1});
        auto r3 = evaluator.evaluate_batch(Span<const EvalRequest>(bad), ctx);
        check(r3.is_err() && r3.error().code == eval_error_code::kInvalidRequest, "empty legal_moves -> invalid_request");
        const Position terminal = terminal_position(rules);
        std::vector<Move> any_move{Move{0}};
        bad.clear();
        bad.push_back(EvalRequest{&terminal, &rules, Span<const Move>(any_move), 1});
        auto r4 = evaluator.evaluate_batch(Span<const EvalRequest>(bad), ctx);
        check(r4.is_err() && r4.error().code == eval_error_code::kInvalidRequest,
              "terminal position -> invalid_request");
        std::vector<Move> out_of_range{Move{225}};
        bad.clear();
        bad.push_back(EvalRequest{&p0, &rules, Span<const Move>(out_of_range), 1});
        auto r5 = evaluator.evaluate_batch(Span<const EvalRequest>(bad), ctx);
        check(r5.is_err() && r5.error().code == eval_error_code::kInvalidRequest,
              "out-of-range legal move -> invalid_request");
        std::vector<Move> duplicate{Move{0}, Move{0}};
        bad.clear();
        bad.push_back(EvalRequest{&p0, &rules, Span<const Move>(duplicate), 1});
        auto r6 = evaluator.evaluate_batch(Span<const EvalRequest>(bad), ctx);
        check(r6.is_err() && r6.error().code == eval_error_code::kInvalidRequest,
              "duplicate legal move -> invalid_request");
        const Position big = Position::initial(BoardGeometry(19));
        bad.clear();
        bad.push_back(EvalRequest{&big, &rules, Span<const Move>(any_move), 1});
        auto r7 = evaluator.evaluate_batch(Span<const EvalRequest>(bad), ctx);
        check(r7.is_err() && r7.error().code == eval_error_code::kEncodingMismatch,
              "action-space/encoding mismatch -> encoding_mismatch");
        TestJobContext cancelled;
        cancelled.cancel_flag = true;
        auto r8 = evaluator.evaluate_batch(Span<const EvalRequest>(requests), cancelled);
        check(r8.is_err() && r8.error().code == eval_error_code::kCancelled,
              "pre-cancelled job -> error cancelled (evaluator contract)");
    }
}

void test_search_config_validation() {
    std::printf("== SearchConfig validation ==\n");
    check(!validate_search_config(valid_config()).has_value(), "valid config passes");
    {
        SearchConfig c;
        auto e = validate_search_config(c);
        check(e.has_value() && e->code == search_error_code::kInvalidConfig,
              "no finite budget -> invalid_config");
    }
    {
        SearchConfig c = valid_config();
        c.time_limit_ms = 0;
        auto e = validate_search_config(c);
        check(e.has_value() && e->code == search_error_code::kInvalidConfig, "time_limit_ms=0 rejected");
    }
    {
        SearchConfig c = valid_config();
        c.max_simulations = 0;
        check(validate_search_config(c).has_value(), "max_simulations=0 rejected");
    }
    {
        SearchConfig c = valid_config();
        c.max_depth = 0;
        check(validate_search_config(c).has_value(), "max_depth=0 rejected (root=0, upper bound >=1)");
    }
    {
        SearchConfig c = valid_config();
        c.threads = 0;
        check(validate_search_config(c).has_value(), "threads=0 rejected");
    }
    {
        SearchConfig c = valid_config();
        c.max_candidates = 0;
        check(validate_search_config(c).has_value(), "max_candidates=0 rejected");
    }
    {
        SearchConfig c = valid_config();
        c.schema_version = 2;
        check(validate_search_config(c).has_value(), "schema_version=2 rejected");
    }
    {
        SearchConfig c;
        c.max_depth = 4;
        c.max_simulations = 1;
        check(!validate_search_config(c).has_value(), "single max_simulations budget is enough");
    }
    {
        SearchConfig c;
        c.time_limit_ms = 100;
        check(!validate_search_config(c).has_value(), "single time_limit_ms budget is enough");
    }
}

void test_mock_search_engine(const RuleSet& rules, IEvaluator& evaluator) {
    std::printf("== MockSearchEngine contract ==\n");
    MockSearchEngine engine;
    const EngineCapabilities caps = engine.capabilities();
    check(caps.engine_id == "mock-p1" && !caps.engine_version.empty() &&
              caps.api_version == five::kSearchApiVersion,
          "engine capabilities: id/version/api_version");
    check(caps.depth_semantics == "upper_bound" && caps.supports_cancel && caps.supports_deadline &&
              caps.supports_progress && caps.threads_supported &&
              caps.selection_policy == "visits_desc_action_index_asc" &&
              caps.max_simulations_overshoot_bound == 0 && !caps.determinism_profile.empty(),
          "engine capabilities: depth_semantics/supports_*/selection/determinism");

    const Position root = rules.apply(rules.initial_position(), Move{112}).value();
    auto legal = rules.legal_moves(root).value();
    TestJobContext ctx;
    SearchDependencies deps;
    deps.rules = &rules;
    deps.evaluator = &evaluator;

    // SRCH-01 + stats + identity.
    {
        SearchConfig config = valid_config();
        RecordingSink sink;
        auto result = engine.search(root, config, deps, ctx, &sink);
        check(result.is_ok(), "normal search on non-terminal root succeeds");
        if (result.is_ok()) {
            const SearchResult& r = result.value();
            check(r.best_move.has_value() && r.best_move->valid_for(root.geometry()) &&
                      rules.is_legal(root, *r.best_move).value(),
                  "SRCH-01: best_move exists and is legal");
            check(!r.candidates.empty() && r.candidates.size() <= config.max_candidates,
                  "SRCH-01: candidates non-empty and capped by max_candidates");
            bool sorted = true;
            bool all_legal = true;
            for (std::size_t i = 0; i < r.candidates.size(); ++i) {
                all_legal = all_legal && std::find(legal.begin(), legal.end(), r.candidates[i].move) != legal.end();
                if (i > 0) {
                    const auto& prev = r.candidates[i - 1];
                    const auto& cur = r.candidates[i];
                    sorted = sorted && (cur.visits < prev.visits ||
                                        (cur.visits == prev.visits && cur.move.index > prev.move.index));
                }
            }
            check(sorted, "SRCH-01: candidates sorted by visits desc, move index asc");
            check(all_legal, "SRCH-01: all candidates legal");
            check(r.candidates[0].move == *r.best_move, "best_move is the first candidate in the mock");
            bool stats_ok = r.stats.nodes >= 1 && r.stats.depth <= 1 && r.stats.simulations == 1 &&
                            r.stats.threads_effective >= 1 && r.stats.threads_effective <= config.threads &&
                            r.stats.seed_used == 42 && r.stats.nps >= 0.0;
            bool stats_math = r.stats.elapsed_ms == 0
                                  ? r.stats.nps == 0.0
                                  : std::fabs(r.stats.nps - static_cast<double>(r.stats.simulations) * 1000.0 /
                                                                    static_cast<double>(r.stats.elapsed_ms)) <= 1e-6;
            bool finite_ok = true;
            for (const auto& c : r.candidates) {
                finite_ok = finite_ok && finite(c.q) && finite(c.prior) && finite(c.score) &&
                            c.prior >= 0.0f && c.prior <= 1.0f && c.q >= -1.0f && c.q <= 1.0f;
            }
            check(stats_ok && stats_math && finite_ok,
                  "SRCH-12: stats nodes/depth/simulations/threads/seed/nps self-consistent; candidate floats finite");
            check(r.stop_reason == StopReason::MaxSimulations, "SRCH-04 (mock): stop_reason=max_simulations");
            check(r.engine_id == "mock-p1" && !r.engine_version.empty() &&
                      r.evaluator_id == "uniform-v1" && !r.evaluator_version.empty(),
                  "result identity: engine + evaluator id/version echoed");
            check(r.root_value.has_value() && r.root_value.value() == 0.0f &&
                      r.pv.has_value() && r.pv->size() == 1 && r.pv->front() == *r.best_move,
                  "root_value/pv consistency for the mock");
            check(sink.events.size() == 1 && sink.events[0].best_move.has_value() &&
                      sink.events[0].candidates.size() == r.candidates.size() &&
                      sink.events[0].stats.simulations == r.stats.simulations,
                  "SRCH-13 (mock): one progress snapshot with consistent best/candidates/stats");
        }
    }
    // Throwing progress sink must not break the search.
    {
        SearchConfig config = valid_config();
        RecordingSink sink;
        sink.should_throw = true;
        auto result = engine.search(root, config, deps, ctx, &sink);
        check(result.is_ok() && result.value().best_move.has_value() && sink.events.size() == 1,
              "progress sink exception swallowed; search still returns a result");
    }
    // SRCH-03: terminal root.
    {
        const Position terminal = terminal_position(rules);
        SearchConfig config = valid_config();
        RecordingSink sink;
        auto result = engine.search(terminal, config, deps, ctx, &sink);
        check(result.is_ok(), "terminal root returns a normal SearchResult");
        if (result.is_ok()) {
            const SearchResult& r = result.value();
            check(!r.best_move.has_value() && r.candidates.empty() &&
                      r.stop_reason == StopReason::Terminal && r.stats.nodes >= 1 &&
                      r.stats.simulations == 0 && sink.events.empty(),
                  "SRCH-03: terminal root -> no best_move, candidates empty, stop_reason=terminal, nodes>=1");
        }
    }
    // Cancellation / expired deadline: legal best still returned.
    {
        TestJobContext cancelled;
        cancelled.cancel_flag = true;
        auto result = engine.search(root, valid_config(), deps, cancelled, nullptr);
        check(result.is_ok() && result.value().stop_reason == StopReason::Cancelled &&
                  result.value().best_move.has_value() &&
                  rules.is_legal(root, *result.value().best_move).value() &&
                  result.value().stats.simulations == 0,
              "SRCH-02 (mock): cancelled before search still returns legal best_move + cancelled");
    }
    {
        FakeClock clock;
        clock.now_value = IClock::TimePoint{} + std::chrono::milliseconds(1000);
        SearchDependencies timely = deps;
        timely.clock = &clock;
        TestJobContext expired;
        expired.deadline_value = clock.now_value - std::chrono::milliseconds(1);
        auto result = engine.search(root, valid_config(), timely, expired, nullptr);
        check(result.is_ok() && result.value().stop_reason == StopReason::Deadline &&
                  result.value().best_move.has_value() &&
                  rules.is_legal(root, *result.value().best_move).value(),
              "expired hard deadline -> stop_reason=deadline + legal best_move");
    }
    // Deterministic seed (including 0) + seed_used.
    {
        SearchConfig c = valid_config();
        c.seed = 0;
        auto a = engine.search(root, c, deps, ctx, nullptr);
        auto b = engine.search(root, c, deps, ctx, nullptr);
        bool same = a.is_ok() && b.is_ok() && a.value().best_move == b.value().best_move &&
                    a.value().stats.seed_used == 0 && b.value().stats.seed_used == 0 &&
                    a.value().stats.simulations == b.value().stats.simulations &&
                    a.value().stats.nodes == b.value().stats.nodes &&
                    a.value().stats.depth == b.value().stats.depth &&
                    a.value().candidates.size() == b.value().candidates.size();
        for (std::size_t i = 0; same && i < a.value().candidates.size(); ++i) {
            same = a.value().candidates[i].move == b.value().candidates[i].move &&
                   a.value().candidates[i].visits == b.value().candidates[i].visits;
        }
        check(same, "seed=0 is a valid deterministic seed; repeated mock searches match (except elapsed/nps)");
        SearchConfig no_seed = valid_config();
        no_seed.seed = std::nullopt;
        auto c1 = engine.search(root, no_seed, deps, ctx, nullptr);
        check(c1.is_ok(), "search without seed returns a result");
    }
    // Invalid requests/errors.
    {
        auto run = [&](const SearchConfig& config, const SearchDependencies& d, bool expect_ok) {
            auto r = engine.search(root, config, d, ctx, nullptr);
            return expect_ok ? r.is_ok() : r.is_err();
        };
        SearchConfig no_budget;
        auto r = engine.search(root, no_budget, deps, ctx, nullptr);
        check(r.is_err() && r.error().code == search_error_code::kInvalidConfig,
              "SRCH-11: no finite budget -> invalid_config");
        SearchConfig bad_threads = valid_config();
        bad_threads.threads = 0;
        r = engine.search(root, bad_threads, deps, ctx, nullptr);
        check(r.is_err() && r.error().code == search_error_code::kInvalidConfig, "threads=0 -> invalid_config");
        SearchConfig unknown_option = valid_config();
        unknown_option.engine_options["unknown_option"] = true;
        r = engine.search(root, unknown_option, deps, ctx, nullptr);
        check(r.is_err() && r.error().code == search_error_code::kInvalidConfig,
              "unknown engine option -> invalid_config (never silently ignored)");
        SearchConfig wrong_engine = valid_config();
        wrong_engine.engine_id = "some-other-engine";
        r = engine.search(root, wrong_engine, deps, ctx, nullptr);
        check(r.is_err() && r.error().code == search_error_code::kEngineNotFound,
              "engine_id mismatch -> engine_not_found");
        SearchDependencies no_rules = deps;
        no_rules.rules = nullptr;
        r = engine.search(root, valid_config(), no_rules, ctx, nullptr);
        check(r.is_err() && r.error().code == search_error_code::kInvalidPosition,
              "null rules dependency -> invalid_position");
        const Position big_root = Position::initial(BoardGeometry(19));
        r = engine.search(big_root, valid_config(), deps, ctx, nullptr);
        check(r.is_err() && r.error().code == search_error_code::kInvalidPosition,
              "root geometry mismatch -> invalid_position");
        (void)run;
    }
    // max_depth upper-bound semantics and max_candidates cap.
    {
        SearchConfig c = valid_config();
        c.max_depth = 1;
        c.max_candidates = 3;
        auto r = engine.search(root, c, deps, ctx, nullptr);
        check(r.is_ok() && r.value().stats.depth <= c.max_depth.value() &&
                  r.value().stop_reason == StopReason::MaxDepth && r.value().candidates.size() == 3,
              "max_depth=1 caps depth and reports max_depth; max_candidates=3 caps candidates");
    }
}

}  // namespace

int main() {
    std::printf("five_search_contract_test api_version=%u\n", five::kSearchApiVersion);
    auto rules_result = RuleRegistry::builtin().create_ruleset("freestyle-gomoku", 1, RuleConfig{});
    check(rules_result.is_ok(), "create default ruleset");
    if (rules_result.is_err()) return five_test::summary("five_search_contract_test");
    const RuleSet& rules = *rules_result.value();
    UniformEvaluator evaluator;
    test_uniform_evaluator(rules);
    test_search_config_validation();
    test_mock_search_engine(rules, evaluator);
    return five_test::summary("five_search_contract_test");
}
