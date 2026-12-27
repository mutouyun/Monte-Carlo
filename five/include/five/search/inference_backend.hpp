#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "five/core/result.hpp"
#include "five/core/span.hpp"
#include "five/search/job_context.hpp"
#include "five/version.hpp"

namespace five::search {

// P4A A3: backend-neutral neural inference interface. Backends know nothing
// about game rules; they consume already-encoded v1 features and return raw
// policy logits + side-to-move value. Masking/softmax belongs to the evaluator.
struct InferenceError {
    std::string code;
    std::string message;
    bool retryable = false;
};

namespace inference_error_code {
inline constexpr const char* kInvalidRequest = "invalid_request";
inline constexpr const char* kModelNotFound = "model_not_found";
inline constexpr const char* kModelHashMismatch = "model_hash_mismatch";
inline constexpr const char* kModelInvalid = "model_invalid";
inline constexpr const char* kModelIncompatible = "model_incompatible";
inline constexpr const char* kBackendUnavailable = "backend_unavailable";
inline constexpr const char* kInferenceFailed = "inference_failed";
inline constexpr const char* kOutOfMemory = "out_of_memory";
inline constexpr const char* kCancelled = "cancelled";
inline constexpr const char* kInternal = "internal";
}  // namespace inference_error_code

struct InferenceBackendCapabilities {
    std::string backend_id;
    std::string backend_version;
    std::string execution_provider = "CPUExecutionProvider";
    std::vector<std::string> available_providers;
    std::uint32_t input_encoding_version = kInputEncodingVersion;
    std::uint32_t action_space_size = 225;
    std::uint32_t input_planes = 4;
    std::uint32_t input_board_size = 15;
    std::string input_name = "features";
    std::string policy_output_name = "policy_logits";
    std::string value_output_name = "value";
    bool supports_batch = true;
    std::uint32_t max_batch_size = 0;  // hint only; 0 = dynamic/unbounded
    bool thread_safe = true;
    bool deterministic = true;
    std::uint32_t opset = 0;
    std::uint32_t ir_version = 0;
};

struct InferenceOutput {
    std::uint32_t batch_size = 0;
    std::vector<float> policy_logits;  // batch_size * action_space_size (raw)
    std::vector<float> value;          // batch_size, side-to-move perspective in [-1,1]
};

// Thread-safety contract: implementations advertising thread_safe=true must
// allow concurrent infer() calls (including with distinct batch sizes); the
// backend never mutates the caller's feature buffer.
class InferenceBackend {
public:
    virtual ~InferenceBackend() = default;
    virtual InferenceBackendCapabilities capabilities() const = 0;
    virtual Result<InferenceOutput, InferenceError> infer(
        Span<const float> features, std::uint32_t batch_size, JobContext& ctx) = 0;
};

}  // namespace five::search
