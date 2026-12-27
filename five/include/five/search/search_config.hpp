#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <variant>

#include "five/version.hpp"

namespace five::search {

// Engine-specific options live in a namespaced map; their schema is declared
// by EngineCapabilities::option_schema and validated by the engine (unknown
// keys are rejected, never silently ignored).
using EngineOptionValue = std::variant<bool, std::int64_t, std::uint64_t, double, std::string>;

// Effective search configuration (difficulty presets / security caps are
// resolved by the service layer before reaching an engine).
struct SearchConfig {
    std::uint32_t schema_version = 1;
    std::optional<std::uint32_t> time_limit_ms;   // soft time budget; > 0
    std::optional<std::uint64_t> max_simulations; // >= 1
    std::optional<std::uint32_t> max_depth;       // tree-depth upper bound, root = 0; >= 1
    std::uint32_t threads = 1;                    // >= 1
    std::optional<std::uint64_t> seed;            // 0 is a valid deterministic seed; absent -> engine generates + reports seed_used
    std::string engine_id;                        // empty = engine chosen by caller; otherwise must match
    std::string evaluator_id;                     // audit / echo only
    std::string model_id;                         // audit / echo only (no model loading in the search layer)
    std::uint32_t max_candidates = 8;             // >= 1
    std::map<std::string, EngineOptionValue> engine_options;

    bool operator==(const SearchConfig& other) const {
        return schema_version == other.schema_version && time_limit_ms == other.time_limit_ms &&
               max_simulations == other.max_simulations && max_depth == other.max_depth &&
               threads == other.threads && seed == other.seed && engine_id == other.engine_id &&
               evaluator_id == other.evaluator_id && model_id == other.model_id &&
               max_candidates == other.max_candidates && engine_options == other.engine_options;
    }
    bool operator!=(const SearchConfig& other) const { return !(*this == other); }
};

struct SearchError {
    std::string code;
    std::string message;
    bool retryable = false;
};

namespace search_error_code {
inline constexpr const char* kInvalidConfig = "invalid_config";
inline constexpr const char* kInvalidPosition = "invalid_position";
inline constexpr const char* kEngineNotFound = "engine_not_found";
inline constexpr const char* kEngineVersionUnsupported = "engine_version_unsupported";
inline constexpr const char* kEvaluatorIncompatible = "evaluator_incompatible";
inline constexpr const char* kEvaluatorFailed = "evaluator_failed";
inline constexpr const char* kOutOfMemory = "out_of_memory";
inline constexpr const char* kInternal = "internal";
}  // namespace search_error_code

// Shared validation for P1 engines/services. Returns nullopt when valid.
// Rules: schema_version == 1; at least one finite budget (time_limit_ms or
// max_simulations); time > 0; simulations >= 1; max_depth >= 1; threads >= 1;
// max_candidates >= 1.
std::optional<SearchError> validate_search_config(const SearchConfig& config);

}  // namespace five::search
