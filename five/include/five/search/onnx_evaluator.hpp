#pragma once

#include <cstdint>
#include <memory>
#include <string>

#include "five/search/evaluator.hpp"
#include "five/search/inference_backend.hpp"

namespace five::search {

// Architectural evaluator identity (separate from the concrete model identity
// carried by ModelRegistration/OnnxNNEvaluatorIdentity).
inline constexpr const char* kOnnxNNEvaluatorId = "onnx-nn";
inline constexpr const char* kOnnxNNEvaluatorVersion = "1.0.0";

struct OnnxNNEvaluatorIdentity {
    std::string evaluator_id = kOnnxNNEvaluatorId;
    std::string evaluator_version = kOnnxNNEvaluatorVersion;
    std::string model_id;
    std::string model_version;
    std::string model_sha256;
    std::string format = "onnx";
    std::string backend_id;
    std::string backend_version;
    std::uint32_t opset = 0;
    std::uint32_t ir_version = 0;
};

// IEvaluator over an InferenceBackend (typically OnnxRuntimeBackend, but any
// backend can be injected for tests). It encodes positions with the frozen
// encoding v1, runs batched inference, applies the caller-provided legal-move
// mask and numerically stable softmax, and exposes the model's raw value
// (already side-to-move perspective). It never derives rules or legal moves.
class OnnxNNEvaluator final : public IEvaluator {
public:
    OnnxNNEvaluator(std::shared_ptr<InferenceBackend> backend, OnnxNNEvaluatorIdentity identity);

    EvaluatorCapabilities capabilities() const override;
    Result<EvalBatchResult, EvalError> evaluate_batch(
        Span<const EvalRequest> requests, JobContext& ctx) override;

    const OnnxNNEvaluatorIdentity& identity() const noexcept { return identity_; }
    const std::shared_ptr<InferenceBackend>& backend() const noexcept { return backend_; }

private:
    std::shared_ptr<InferenceBackend> backend_;
    OnnxNNEvaluatorIdentity identity_;
    EvaluatorCapabilities capabilities_;
};

}  // namespace five::search
