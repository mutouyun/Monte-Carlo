#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "five/core/result.hpp"
#include "five/search/engine_registry.hpp"
#include "five/search/search_config.hpp"
#include "five/service/model_registry.hpp"

namespace five::service {

struct RangeU32 {
    std::uint32_t min = 0;
    std::uint32_t max = 0;
};
struct RangeU64 {
    std::uint64_t min = 0;
    std::uint64_t max = 0;
};

// Server-enforced safety limits (advertised via hello.limits). Requests above
// max or below min are rejected with out_of_range (never silently clamped).
struct SearchLimits {
    RangeU32 time_ms{1, 60000};
    std::uint32_t default_time_ms = 1000;
    RangeU64 max_simulations{1, 5000000};
    RangeU32 max_depth{1, 64};
    RangeU32 threads{1, 1};
    RangeU32 max_candidates{1, 225};
};

SearchLimits default_search_limits();

// Difficulty = service-layer preset (engine/model/search defaults) + safety
// limits. It is never passed into an engine's effective SearchConfig.
struct DifficultyPreset {
    std::string difficulty_id;
    std::string display_name;
    std::string description;
    std::string engine_id = "classic-mcts";
    std::string model_id;
    search::SearchConfig search;
};

std::vector<DifficultyPreset> default_difficulties();
const DifficultyPreset* find_difficulty(const std::vector<DifficultyPreset>& presets, const std::string& id);

// Protocol-side search request (all fields optional; senders may omit fields).
// seed is a uint64 carried as a decimal string on the wire.
struct SearchRequest {
    std::optional<std::uint32_t> schema_version;
    std::optional<std::string> engine_id;
    std::optional<std::string> evaluator_id;
    std::optional<std::string> model_id;  // empty string means "no model"
    std::optional<std::string> difficulty;
    std::optional<std::uint32_t> time_limit_ms;
    std::optional<std::uint64_t> max_simulations;
    std::optional<std::uint32_t> max_depth;
    std::optional<std::uint32_t> threads;
    std::optional<std::uint64_t> seed;
    std::optional<std::uint32_t> max_candidates;
    bool engine_options_present = false;
    std::map<std::string, search::EngineOptionValue> engine_options;
};

// Session rule/encoding identity used to validate a model registration before
// an evaluator-consuming engine is resolved. Real ONNX models carry exact
// rule_id/rule_version/config_hash; rules-agnostic builtin/test models leave
// rule_id empty and skip the rule check.
struct RuleCompatibility {
    std::string rule_id;
    std::uint32_t rule_version = 0;
    std::string config_hash;
    std::uint32_t input_encoding_version = 1;
    std::uint32_t action_space_size = 225;
};

SearchRequest merge_search_request(SearchRequest base, const SearchRequest& overlay);

struct ResolutionError {
    std::string code;  // protocol error codes: invalid_config / out_of_range / unknown_engine / unknown_model / internal
    std::string message;
    std::string field;
    bool retryable = false;
};

struct ResolvedSearch {
    // Effective engine config (no difficulty field; engine_id/model_id/evaluator_id
    // reflect the actual resolved implementation).
    search::SearchConfig config;
    std::string engine_id;
    std::string engine_version;
    std::string evaluator_id;
    std::string evaluator_version;
    std::string model_id;
    std::string model_version;
    std::string model_sha256;
    bool uses_evaluator = false;
    bool fallback_used = false;
    std::string fallback_reason;
    std::unique_ptr<search::IEvaluator> evaluator;
    search::EngineRegistration engine;
};

// Resolves difficulty preset + explicit overrides + limits + engine/model
// registries into an effective SearchConfig and concrete engine/evaluator.
// - unknown engine -> ResolutionError{unknown_engine}
// - unknown/unavailable/incompatible model/evaluator -> fallback to classic-mcts
//   with fallback_used=true and fallback_reason (model_not_found / model_unavailable /
//   evaluator_unavailable / evaluator_incompatible / evaluator_not_used)
// - out-of-range values -> out_of_range with field
// - semantic errors (schema_version, unknown difficulty, engine options...) -> invalid_config
five::Result<ResolvedSearch, ResolutionError> resolve_search(
    const SearchRequest& request, const SearchLimits& limits,
    const search::EngineRegistry& engines, const ModelRegistry& models,
    const std::vector<DifficultyPreset>& difficulties,
    const RuleCompatibility* expected_rule = nullptr);

}  // namespace five::service
