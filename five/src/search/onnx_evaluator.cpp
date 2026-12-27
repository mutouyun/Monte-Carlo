#include "five/search/onnx_evaluator.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "five/core/encoding.hpp"
#include "five/version.hpp"

namespace five::search {
namespace {

constexpr std::uint32_t kEncoding1Board = 15;
constexpr std::uint32_t kEncoding1ActionSpace = 225;

EvalError eval_error(const char* code, std::string message, bool retryable = false) {
    return EvalError{code, std::move(message), retryable};
}

EvalError map_backend_error(const InferenceError& error) {
    std::string code = eval_error_code::kInferenceFailed;
    if (error.code == inference_error_code::kCancelled) code = eval_error_code::kCancelled;
    else if (error.code == inference_error_code::kInvalidRequest) code = eval_error_code::kInvalidRequest;
    else if (error.code == inference_error_code::kBackendUnavailable) code = eval_error_code::kBackendUnavailable;
    else if (error.code == inference_error_code::kOutOfMemory) code = eval_error_code::kOutOfMemory;
    else if (error.code == inference_error_code::kInternal) code = eval_error_code::kInternal;
    return EvalError{code, error.message, error.retryable};
}

}  // namespace

OnnxNNEvaluator::OnnxNNEvaluator(std::shared_ptr<InferenceBackend> backend, OnnxNNEvaluatorIdentity identity)
    : backend_(std::move(backend)), identity_(std::move(identity)) {
    if (!backend_) throw std::invalid_argument("OnnxNNEvaluator requires a non-null InferenceBackend");
    if (identity_.evaluator_id.empty()) identity_.evaluator_id = kOnnxNNEvaluatorId;
    if (identity_.evaluator_version.empty()) identity_.evaluator_version = kOnnxNNEvaluatorVersion;
    const InferenceBackendCapabilities bc = backend_->capabilities();
    capabilities_.evaluator_id = identity_.evaluator_id;
    capabilities_.evaluator_version = identity_.evaluator_version;
    capabilities_.api_version = kSearchApiVersion;
    capabilities_.has_policy = true;
    capabilities_.has_value = true;
    capabilities_.supports_batch = bc.supports_batch;
    capabilities_.max_batch_size = bc.max_batch_size;
    capabilities_.thread_safe = bc.thread_safe;
    capabilities_.deterministic = bc.deterministic;
    capabilities_.input_encoding_version = bc.input_encoding_version;
    capabilities_.action_space_size = bc.action_space_size;
    capabilities_.policy_semantics = "priors_masked_normalized";
    capabilities_.value_perspective = "side_to_move";
}

EvaluatorCapabilities OnnxNNEvaluator::capabilities() const { return capabilities_; }

Result<EvalBatchResult, EvalError> OnnxNNEvaluator::evaluate_batch(
    Span<const EvalRequest> requests, JobContext& ctx) {
    EvalBatchResult result;
    if (requests.empty()) return Result<EvalBatchResult, EvalError>::ok(std::move(result));
    if (ctx.cancelled()) {
        return Result<EvalBatchResult, EvalError>::err(
            eval_error(eval_error_code::kCancelled, "job cancelled before evaluation"));
    }
    const std::uint32_t batch = static_cast<std::uint32_t>(requests.size());
    if (batch > 0xFFFFFFFFu / core::kEncodingV1FeatureCount) {
        return Result<EvalBatchResult, EvalError>::err(
            eval_error(eval_error_code::kInvalidRequest, "batch too large"));
    }
    if (capabilities_.input_encoding_version != 1 || capabilities_.action_space_size != kEncoding1ActionSpace) {
        return Result<EvalBatchResult, EvalError>::err(
            eval_error(eval_error_code::kEncodingMismatch, "backend encoding/action space is not encoding v1 / 225"));
    }
    std::vector<float> features;
    features.reserve(static_cast<std::size_t>(batch) * core::kEncodingV1FeatureCount);
    for (const EvalRequest& request : requests) {
        if (request.position == nullptr || request.rules == nullptr) {
            return Result<EvalBatchResult, EvalError>::err(
                eval_error(eval_error_code::kInvalidRequest, "null position or rules in EvalRequest"));
        }
        const core::Position& position = *request.position;
        if (position.geometry().board_size() != kEncoding1Board ||
            position.geometry().action_space_size() != kEncoding1ActionSpace) {
            return Result<EvalBatchResult, EvalError>::err(
                eval_error(eval_error_code::kEncodingMismatch, "position is not 15x15 / action space 225"));
        }
        if (request.legal_moves.empty()) {
            return Result<EvalBatchResult, EvalError>::err(
                eval_error(eval_error_code::kInvalidRequest, "legal_moves must not be empty"));
        }
        if (request.legal_moves.size() > kEncoding1ActionSpace) {
            return Result<EvalBatchResult, EvalError>::err(
                eval_error(eval_error_code::kInvalidRequest, "legal_moves longer than action space"));
        }
        if (request.rules->terminal(position).is_terminal()) {
            return Result<EvalBatchResult, EvalError>::err(
                eval_error(eval_error_code::kInvalidRequest, "terminal position must not be evaluated"));
        }
        std::vector<std::uint32_t> seen;
        seen.reserve(request.legal_moves.size());
        for (const core::Move& move : request.legal_moves) {
            if (!move.valid() || !position.geometry().in_bounds(move.index)) {
                return Result<EvalBatchResult, EvalError>::err(
                    eval_error(eval_error_code::kInvalidRequest, "legal move out of range"));
            }
            if (position.stone_at(move.index) != core::Stone::Empty) {
                return Result<EvalBatchResult, EvalError>::err(
                    eval_error(eval_error_code::kInvalidRequest, "legal move points to an occupied cell"));
            }
            seen.push_back(move.index);
        }
        std::sort(seen.begin(), seen.end());
        if (std::adjacent_find(seen.begin(), seen.end()) != seen.end()) {
            return Result<EvalBatchResult, EvalError>::err(
                eval_error(eval_error_code::kInvalidRequest, "duplicate move in legal_moves"));
        }
        auto encoded = core::encode_features_v1(position);
        if (encoded.is_err()) {
            return Result<EvalBatchResult, EvalError>::err(
                eval_error(eval_error_code::kEncodingMismatch, encoded.error().message));
        }
        features.insert(features.end(), encoded.value().begin(), encoded.value().end());
    }
    if (ctx.cancelled()) {
        return Result<EvalBatchResult, EvalError>::err(
            eval_error(eval_error_code::kCancelled, "job cancelled before inference"));
    }
    auto inferred = backend_->infer(Span<const float>(features.data(), features.size()), batch, ctx);
    if (inferred.is_err()) {
        return Result<EvalBatchResult, EvalError>::err(map_backend_error(inferred.error()));
    }
    const InferenceOutput& output = inferred.value();
    const std::size_t logits_expected = static_cast<std::size_t>(batch) * kEncoding1ActionSpace;
    if (output.batch_size != batch || output.policy_logits.size() != logits_expected || output.value.size() != batch) {
        return Result<EvalBatchResult, EvalError>::err(
            eval_error(eval_error_code::kInferenceFailed, "backend returned an unexpected output shape"));
    }
    for (const float logit : output.policy_logits) {
        if (!std::isfinite(logit)) {
            return Result<EvalBatchResult, EvalError>::err(
                eval_error(eval_error_code::kInferenceFailed, "backend returned non-finite policy logits"));
        }
    }
    for (const float value : output.value) {
        if (!std::isfinite(value) || value < -1.0001f || value > 1.0001f) {
            return Result<EvalBatchResult, EvalError>::err(
                eval_error(eval_error_code::kInferenceFailed, "backend returned invalid value outside [-1,1]"));
        }
    }
    if (ctx.cancelled()) {
        return Result<EvalBatchResult, EvalError>::err(
            eval_error(eval_error_code::kCancelled, "job cancelled after inference"));
    }
    result.items.reserve(batch);
    for (std::uint32_t b = 0; b < batch; ++b) {
        const EvalRequest& request = requests[b];
        const float* logits = output.policy_logits.data() + static_cast<std::size_t>(b) * kEncoding1ActionSpace;
        float max_logit = -std::numeric_limits<float>::infinity();
        for (const core::Move& move : request.legal_moves) {
            max_logit = std::max(max_logit, logits[move.index]);
        }
        double sum = 0.0;
        std::vector<double> weights;
        weights.reserve(request.legal_moves.size());
        for (const core::Move& move : request.legal_moves) {
            const double w = std::exp(static_cast<double>(logits[move.index]) - static_cast<double>(max_logit));
            weights.push_back(w);
            sum += w;
        }
        if (!(sum > 0.0) || !std::isfinite(sum)) {
            return Result<EvalBatchResult, EvalError>::err(
                eval_error(eval_error_code::kInferenceFailed, "softmax normalization failed"));
        }
        EvalItem item;
        item.request_tag = request.request_tag;
        item.value = std::max(-1.0f, std::min(1.0f, output.value[b]));
        item.priors.assign(kEncoding1ActionSpace, 0.0f);
        double assigned = 0.0;
        for (std::size_t i = 0; i < request.legal_moves.size(); ++i) {
            const float p = static_cast<float>(weights[i] / sum);
            item.priors[request.legal_moves[i].index] = p;
            assigned += static_cast<double>(p);
        }
        // Renormalize the float-rounded probabilities so the legal sum is 1
        // within the contract tolerance; illegal actions stay exactly zero.
        if (assigned > 0.0) {
            for (const core::Move& move : request.legal_moves) {
                item.priors[move.index] = static_cast<float>(static_cast<double>(item.priors[move.index]) / assigned);
            }
        }
        result.items.push_back(std::move(item));
    }
    return Result<EvalBatchResult, EvalError>::ok(std::move(result));
}

}  // namespace five::search
