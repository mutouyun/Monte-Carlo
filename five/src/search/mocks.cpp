#include "five/search/mocks.hpp"

#include <algorithm>
#include <chrono>
#include <string>
#include <utility>
#include <vector>

#include "five/version.hpp"

namespace five::search {
namespace {

EvalError make_eval_error(const char* code, std::string message, bool retryable = false) {
    return EvalError{code, std::move(message), retryable};
}

SearchError make_search_error(const char* code, std::string message, bool retryable = false) {
    return SearchError{code, std::move(message), retryable};
}

}  // namespace

UniformEvaluator::UniformEvaluator(std::uint32_t action_space_size) noexcept
    : action_space_size_(action_space_size) {}

EvaluatorCapabilities UniformEvaluator::capabilities() const {
    EvaluatorCapabilities caps;
    caps.evaluator_id = "uniform-v1";
    caps.evaluator_version = "1.0.0";
    caps.api_version = kSearchApiVersion;
    caps.has_policy = true;
    caps.has_value = true;
    caps.supports_batch = true;
    caps.max_batch_size = 1024;
    caps.thread_safe = true;
    caps.deterministic = true;
    caps.input_encoding_version = kInputEncodingVersion;
    caps.action_space_size = action_space_size_;
    caps.policy_semantics = "priors_masked_normalized";
    caps.value_perspective = "side_to_move";
    return caps;
}

Result<EvalBatchResult, EvalError> UniformEvaluator::evaluate_batch(
    Span<const EvalRequest> requests, JobContext& ctx) {
    EvalBatchResult result;
    if (requests.empty()) return Result<EvalBatchResult, EvalError>::ok(std::move(result));
    if (ctx.cancelled()) {
        return Result<EvalBatchResult, EvalError>::err(
            make_eval_error(eval_error_code::kCancelled, "job cancelled before evaluation"));
    }
    result.items.reserve(requests.size());
    for (const EvalRequest& request : requests) {
        if (request.position == nullptr || request.rules == nullptr) {
            return Result<EvalBatchResult, EvalError>::err(
                make_eval_error(eval_error_code::kInvalidRequest, "null position or rules in EvalRequest"));
        }
        const core::Position& position = *request.position;
        if (position.geometry().action_space_size() != action_space_size_) {
            return Result<EvalBatchResult, EvalError>::err(
                make_eval_error(eval_error_code::kEncodingMismatch,
                                "position action space does not match evaluator action_space_size"));
        }
        if (request.legal_moves.empty()) {
            return Result<EvalBatchResult, EvalError>::err(
                make_eval_error(eval_error_code::kInvalidRequest, "legal_moves must not be empty"));
        }
        if (request.legal_moves.size() > action_space_size_) {
            return Result<EvalBatchResult, EvalError>::err(
                make_eval_error(eval_error_code::kInvalidRequest, "legal_moves longer than action space"));
        }
        if (request.rules->terminal(position).is_terminal()) {
            return Result<EvalBatchResult, EvalError>::err(
                make_eval_error(eval_error_code::kInvalidRequest, "terminal position must not be evaluated"));
        }
        std::vector<std::uint32_t> seen;
        seen.reserve(request.legal_moves.size());
        for (const core::Move& move : request.legal_moves) {
            if (!move.valid() || !position.geometry().in_bounds(move.index)) {
                return Result<EvalBatchResult, EvalError>::err(
                    make_eval_error(eval_error_code::kInvalidRequest, "legal move out of range"));
            }
            seen.push_back(move.index);
        }
        std::sort(seen.begin(), seen.end());
        if (std::adjacent_find(seen.begin(), seen.end()) != seen.end()) {
            return Result<EvalBatchResult, EvalError>::err(
                make_eval_error(eval_error_code::kInvalidRequest, "duplicate move in legal_moves"));
        }
        EvalItem item;
        item.request_tag = request.request_tag;
        item.value = 0.0f;
        item.priors.assign(action_space_size_, 0.0f);
        const float probability = 1.0f / static_cast<float>(request.legal_moves.size());
        for (const core::Move& move : request.legal_moves) item.priors[move.index] = probability;
        result.items.push_back(std::move(item));
    }
    return Result<EvalBatchResult, EvalError>::ok(std::move(result));
}

EngineCapabilities MockSearchEngine::capabilities() const {
    EngineCapabilities caps;
    caps.engine_id = "mock-p1";
    caps.engine_version = "1.0.0";
    caps.api_version = kSearchApiVersion;
    caps.depth_semantics = "upper_bound";
    caps.uses_evaluator = false;
    caps.requires_value = false;
    caps.requires_policy = false;
    caps.supports_cancel = true;
    caps.supports_deadline = true;
    caps.supports_progress = true;
    caps.max_simulations_overshoot_bound = 0;
    caps.selection_policy = "visits_desc_action_index_asc";
    caps.threads_supported = true;
    caps.option_schema.clear();
    caps.determinism_profile = "threads=1;simulation_budget;deterministic_mock";
    return caps;
}

Result<SearchResult, SearchError> MockSearchEngine::search(
    const core::Position& root, const SearchConfig& config, const SearchDependencies& deps,
    JobContext& ctx, IProgressSink* sink) {
    static const SystemClock fallback_clock;
    const IClock* clock = deps.clock != nullptr ? deps.clock : &fallback_clock;
    const IClock::TimePoint start = clock->now();

    if (deps.rules == nullptr) {
        return Result<SearchResult, SearchError>::err(
            make_search_error(search_error_code::kInvalidPosition, "SearchDependencies::rules is null"));
    }
    if (const auto invalid = validate_search_config(config)) {
        return Result<SearchResult, SearchError>::err(*invalid);
    }
    if (!config.engine_id.empty() && config.engine_id != "mock-p1") {
        return Result<SearchResult, SearchError>::err(make_search_error(
            search_error_code::kEngineNotFound,
            "mock-p1 cannot serve engine_id \"" + config.engine_id + "\""));
    }
    if (!config.engine_options.empty()) {
        return Result<SearchResult, SearchError>::err(make_search_error(
            search_error_code::kInvalidConfig, "mock-p1 declares no engine_options; unknown options are rejected"));
    }
    if (root.geometry() != deps.rules->geometry()) {
        return Result<SearchResult, SearchError>::err(make_search_error(
            search_error_code::kInvalidPosition, "root geometry does not match RuleSet geometry"));
    }

    SearchResult result;
    const EngineCapabilities caps = capabilities();
    result.engine_id = caps.engine_id;
    result.engine_version = caps.engine_version;
    if (deps.evaluator != nullptr) {
        const EvaluatorCapabilities eval_caps = deps.evaluator->capabilities();
        result.evaluator_id = eval_caps.evaluator_id;
        result.evaluator_version = eval_caps.evaluator_version;
    }
    result.stats.threads_effective = 1;
    result.stats.seed_used = config.seed.has_value()
                                 ? *config.seed
                                 : (static_cast<std::uint64_t>(start.time_since_epoch().count()) ^ 0x5EED1234ULL);

    auto legal = deps.rules->legal_moves(root);
    if (legal.is_err()) {
        return Result<SearchResult, SearchError>::err(make_search_error(
            search_error_code::kInvalidPosition, legal.error().message));
    }

    auto finish = [&](StopReason reason) -> Result<SearchResult, SearchError> {
        const IClock::TimePoint end = clock->now();
        const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(end - start).count();
        result.stats.elapsed_ms = elapsed > 0 ? static_cast<std::uint64_t>(elapsed) : 0;
        result.stats.nps = result.stats.elapsed_ms > 0
                               ? static_cast<double>(result.stats.simulations) * 1000.0 /
                                     static_cast<double>(result.stats.elapsed_ms)
                               : 0.0;
        result.stop_reason = reason;
        if (sink != nullptr && reason != StopReason::Terminal) {
            SearchProgress progress;
            progress.best_move = result.best_move;
            progress.candidates = result.candidates;
            progress.stats = result.stats;
            progress.engine_id = result.engine_id;
            progress.engine_version = result.engine_version;
            try {
                sink->on_progress(progress);
            } catch (...) {
                // A throwing progress sink must never break the search.
            }
        }
        return Result<SearchResult, SearchError>::ok(std::move(result));
    };

    const std::vector<core::Move>& moves = legal.value();
    if (moves.empty()) {
        result.best_move = std::nullopt;
        result.candidates.clear();
        result.stats.simulations = 0;
        result.stats.nodes = 1;
        result.stats.depth = 0;
        return finish(StopReason::Terminal);
    }

    // Any non-terminal position with legal moves must yield a legal best move,
    // even for zero simulations / cancellation / expired deadline.
    result.best_move = moves.front();
    if (ctx.cancelled()) {
        result.stats.simulations = 0;
        result.stats.nodes = 1;
        result.stats.depth = 0;
        return finish(StopReason::Cancelled);
    }
    if (const auto deadline = ctx.deadline(); deadline.has_value() && *deadline <= clock->now()) {
        result.stats.simulations = 0;
        result.stats.nodes = 1;
        result.stats.depth = 0;
        return finish(StopReason::Deadline);
    }

    const std::uint32_t count = std::min<std::uint32_t>(
        config.max_candidates, static_cast<std::uint32_t>(moves.size()));
    result.candidates.reserve(count);
    for (std::uint32_t i = 0; i < count; ++i) {
        MoveStat stat;
        stat.move = moves[i];
        stat.visits = static_cast<std::uint64_t>(count - i);
        stat.q = 0.0f;
        stat.prior = 1.0f / static_cast<float>(moves.size());
        stat.score = 0.0f;
        result.candidates.push_back(stat);
    }
    result.root_value = 0.0f;
    result.pv = std::vector<core::Move>{moves.front()};
    result.stats.simulations = 1;
    result.stats.nodes = 1 + count;
    result.stats.depth = 1;
    StopReason reason = StopReason::MaxSimulations;
    if (config.max_depth.has_value() && *config.max_depth <= 1) reason = StopReason::MaxDepth;
    else if (!config.max_simulations.has_value() && config.time_limit_ms.has_value()) reason = StopReason::TimeLimit;
    return finish(reason);
}

}  // namespace five::search
