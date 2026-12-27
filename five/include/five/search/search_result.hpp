#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "five/core/position.hpp"

namespace five::search {

enum class StopReason {
    Terminal,
    TimeLimit,
    MaxSimulations,
    MaxDepth,
    Cancelled,
    Deadline,
};

inline const char* to_string(StopReason reason) noexcept {
    switch (reason) {
    case StopReason::Terminal: return "terminal";
    case StopReason::TimeLimit: return "time_limit";
    case StopReason::MaxSimulations: return "max_simulations";
    case StopReason::MaxDepth: return "max_depth";
    case StopReason::Cancelled: return "cancelled";
    case StopReason::Deadline: return "deadline";
    }
    return "unknown";
}

struct MoveStat {
    core::Move move;
    std::uint64_t visits = 0;
    float q = 0.0f;      // root side-to-move perspective, [-1, 1]
    float prior = 0.0f;  // masked & normalized prior before root noise, [0, 1]
    float score = 0.0f;  // engine-specific root selection score
};

struct SearchStats {
    std::uint64_t elapsed_ms = 0;
    std::uint64_t simulations = 0;
    std::optional<std::uint64_t> evaluations;  // evaluator items requested (absent = no evaluator)
    std::uint64_t nodes = 1;                   // including root
    std::uint32_t depth = 0;                   // actual reached tree depth, root = 0
    double nps = 0.0;                          // simulations * 1000 / elapsed_ms (0 when elapsed_ms == 0)
    std::uint32_t threads_effective = 1;
    std::uint64_t seed_used = 0;
};

struct SearchResult {
    std::optional<core::Move> best_move;
    std::vector<MoveStat> candidates;  // visits desc, move index asc; capped by max_candidates
    std::optional<float> root_value;   // root side-to-move perspective
    std::optional<std::vector<core::Move>> pv;
    SearchStats stats;
    StopReason stop_reason = StopReason::Terminal;

    // Actual identity (set by engine / service adapter).
    std::string engine_id;
    std::string engine_version;
    std::string evaluator_id;
    std::string evaluator_version;
    std::string model_id;
    std::string model_version;
    std::string model_sha256;
    bool fallback_used = false;
    std::string fallback_reason;
};

// Progress snapshot: no stop_reason; monotonically non-decreasing counters
// within one search. Delivered serially from at most one thread.
struct SearchProgress {
    std::optional<core::Move> best_move;
    std::vector<MoveStat> candidates;
    SearchStats stats;
    std::string engine_id;
    std::string engine_version;
};

class IProgressSink {
public:
    virtual ~IProgressSink() = default;
    // Must return quickly and must not throw across the engine boundary.
    virtual void on_progress(const SearchProgress& progress) = 0;
};

}  // namespace five::search
