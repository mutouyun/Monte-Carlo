#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "five/core/position.hpp"
#include "five/core/result.hpp"
#include "five/core/ruleset.hpp"
#include "five/core/span.hpp"
#include "five/search/job_context.hpp"
#include "five/version.hpp"

namespace five::search {

struct EvalRequest {
    const core::Position* position = nullptr;  // non-null, valid for the duration of the call
    const core::RuleSet* rules = nullptr;      // non-null, same rule semantics as position
    Span<const core::Move> legal_moves{};  // computed by the caller; non-empty for non-terminal positions
    std::uint32_t request_tag = 0;             // echoed back in EvalItem::request_tag
};

struct EvalItem {
    std::uint32_t request_tag = 0;
    // Side-to-move perspective in [-1, 1]; only valid when has_value == true.
    float value = 0.0f;
    // Length == action_space_size when has_policy == true: illegal/unspecified
    // actions are exactly 0, legal actions are non-negative and sum to 1 (±1e-5).
    std::vector<float> priors;
};

struct EvalBatchResult {
    std::vector<EvalItem> items;  // same order and length as requests
};

struct EvalError {
    std::string code;
    std::string message;
    bool retryable = false;
};

namespace eval_error_code {
inline constexpr const char* kInvalidRequest = "invalid_request";
inline constexpr const char* kEncodingMismatch = "encoding_mismatch";
inline constexpr const char* kModelNotFound = "model_not_found";
inline constexpr const char* kModelHashMismatch = "model_hash_mismatch";
inline constexpr const char* kBackendUnavailable = "backend_unavailable";
inline constexpr const char* kInferenceFailed = "inference_failed";
inline constexpr const char* kOutOfMemory = "out_of_memory";
inline constexpr const char* kCancelled = "cancelled";
inline constexpr const char* kInternal = "internal";
}  // namespace eval_error_code

struct EvaluatorCapabilities {
    std::string evaluator_id;
    std::string evaluator_version;
    std::uint32_t api_version = kSearchApiVersion;
    bool has_policy = false;
    bool has_value = false;
    bool supports_batch = true;
    std::uint32_t max_batch_size = 0;  // hint only; evaluate_batch must accept any N >= 1
    bool thread_safe = false;
    bool deterministic = false;
    std::uint32_t input_encoding_version = kInputEncodingVersion;
    std::uint32_t action_space_size = 0;
    std::string policy_semantics = "priors_masked_normalized";  // fixed for v1
    std::string value_perspective = "side_to_move";              // fixed for v1
};

// The ONLY evaluation entry point is evaluate_batch (single evaluation =
// span of length 1). Implementations must not implement rules; they consume
// the caller-provided Position + RuleSet + legal_moves.
class IEvaluator {
public:
    virtual ~IEvaluator() = default;
    virtual EvaluatorCapabilities capabilities() const = 0;
    virtual Result<EvalBatchResult, EvalError> evaluate_batch(
        Span<const EvalRequest> requests, JobContext& ctx) = 0;
};

}  // namespace five::search
