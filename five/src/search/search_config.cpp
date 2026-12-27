#include "five/search/search_config.hpp"

#include <optional>

namespace five::search {

std::optional<SearchError> validate_search_config(const SearchConfig& config) {
    auto invalid = [](std::string message) {
        return std::optional<SearchError>(
            SearchError{search_error_code::kInvalidConfig, std::move(message), false});
    };
    if (config.schema_version != 1) {
        return invalid("unsupported SearchConfig schema_version " + std::to_string(config.schema_version));
    }
    if (config.threads == 0) return invalid("threads must be >= 1");
    if (config.max_candidates == 0) return invalid("max_candidates must be >= 1");
    if (config.time_limit_ms.has_value() && *config.time_limit_ms == 0) {
        return invalid("time_limit_ms must be > 0 (omit it instead of passing 0)");
    }
    if (config.max_simulations.has_value() && *config.max_simulations == 0) {
        return invalid("max_simulations must be >= 1");
    }
    if (config.max_depth.has_value() && *config.max_depth == 0) {
        return invalid("max_depth must be >= 1 (root depth is 0; max_depth is an upper bound)");
    }
    if (!config.time_limit_ms.has_value() && !config.max_simulations.has_value()) {
        return invalid("SearchConfig requires at least one finite budget: time_limit_ms or max_simulations");
    }
    return std::nullopt;
}

}  // namespace five::search
