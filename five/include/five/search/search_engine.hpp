#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "five/core/position.hpp"
#include "five/core/result.hpp"
#include "five/core/ruleset.hpp"
#include "five/search/evaluator.hpp"
#include "five/search/job_context.hpp"
#include "five/search/search_config.hpp"
#include "five/search/search_result.hpp"
#include "five/version.hpp"

namespace five::search {

// Optional engine-specific option schema (machine-readable for the service/UI).
struct EngineOptionSchema {
    std::string name;
    std::string type;  // "bool" | "int64" | "uint64" | "double" | "string"
    std::string description;
    std::string default_value;
};

struct EngineCapabilities {
    std::string engine_id;
    std::string engine_version;
    std::uint32_t api_version = kSearchApiVersion;
    // "upper_bound" (MCTS/PUCT: max_depth is a tree-depth upper bound),
    // "exact" (future alpha-beta), "not_applicable".
    std::string depth_semantics = "upper_bound";
    bool uses_evaluator = false;
    bool requires_value = false;
    bool requires_policy = false;
    bool supports_cancel = true;
    bool supports_deadline = true;
    bool supports_progress = true;
    std::uint32_t max_simulations_overshoot_bound = 0;
    std::string selection_policy = "visits_desc_action_index_asc";
    std::vector<EngineOptionSchema> option_schema;
    bool threads_supported = true;
    std::string determinism_profile = "threads=1;simulation_budget;deterministic_evaluator";
};

// Dependencies are injected per call; the engine never reads files/models or
// keeps global state. Pointers must stay valid until search() returns.
struct SearchDependencies {
    const core::RuleSet* rules = nullptr;  // required
    IEvaluator* evaluator = nullptr;       // optional (classic rollout fallback)
    IClock* clock = nullptr;               // optional; null -> SystemClock
};

// Search engines validate their own options. search() must not throw; progress
// callbacks must not fire after search() returns and must not break the search
// if the sink throws.
class ISearchEngine {
public:
    virtual ~ISearchEngine() = default;
    virtual EngineCapabilities capabilities() const = 0;
    virtual Result<SearchResult, SearchError> search(
        const core::Position& root,
        const SearchConfig& config,
        const SearchDependencies& deps,
        JobContext& ctx,
        IProgressSink* sink) = 0;
};

}  // namespace five::search
