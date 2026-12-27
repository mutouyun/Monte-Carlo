#pragma once

#include <cstdint>

#include "five/search/evaluator.hpp"
#include "five/search/search_engine.hpp"

namespace five::search {

// Minimal P1 heuristic/test evaluator: uniform legal priors + zero value.
// Deterministic, thread-safe, batch-capable. It is NOT a strength component;
// it exists to exercise the evaluator contract (and can be used by P2 tests).
class UniformEvaluator final : public IEvaluator {
public:
    explicit UniformEvaluator(std::uint32_t action_space_size = 225) noexcept;
    EvaluatorCapabilities capabilities() const override;
    Result<EvalBatchResult, EvalError> evaluate_batch(
        Span<const EvalRequest> requests, JobContext& ctx) override;

private:
    std::uint32_t action_space_size_;
};

// P1 contract test double for ISearchEngine: deterministic, stateless, returns
// the lowest-index legal move as best and enumerates up to max_candidates
// candidates with synthetic visits. It performs no real tree search; P2
// replaces it with ClassicMctsEngine (same interface).
class MockSearchEngine final : public ISearchEngine {
public:
    EngineCapabilities capabilities() const override;
    Result<SearchResult, SearchError> search(
        const core::Position& root,
        const SearchConfig& config,
        const SearchDependencies& deps,
        JobContext& ctx,
        IProgressSink* sink) override;
};

}  // namespace five::search
