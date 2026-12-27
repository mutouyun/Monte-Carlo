#pragma once

#include <cstdint>
#include <string>

#include "five/core/result.hpp"
#include "five/service/model_registry.hpp"

namespace five::service {

struct OnnxModelLoadOptions {
    std::int32_t intra_op_threads = 0;  // 0 = ORT default
    std::int32_t inter_op_threads = 1;
    bool enable_cpu_mem_arena = true;
    std::string graph_optimization = "all";  // all | extended | basic | disabled
};

struct ModelLoadError {
    // One of: model_not_found, model_hash_mismatch, model_invalid,
    // model_incompatible, backend_unavailable.
    std::string code;
    std::string message;
};

// Loads and validates the AI P4A model manifest (T0) + its ONNX artifact:
// manifest schema fields, model sha256/bytes, ONNX file opset/IR, runtime IO
// names/shapes/dtypes, encoding v1 / action space 225, and rule compatibility
// metadata. Returns a ModelRegistration whose evaluator_factory creates
// OnnxNNEvaluator instances sharing one validated ORT CPU backend.
Result<ModelRegistration, ModelLoadError> load_onnx_model_registration(
    const std::string& manifest_path, const OnnxModelLoadOptions& options = {});

// Loads a model and atomically activates it in the registry. On failure the
// existing active registration (if any) is left untouched; when no model with
// this id exists and the manifest could be read enough to identify it, an
// unavailable placeholder (available=false, unavailable_reason=error.code) is
// registered so service fallback reports the concrete reason.
bool load_or_activate_onnx_model(
    ModelRegistry& registry, const std::string& manifest_path, const OnnxModelLoadOptions& options = {},
    ModelLoadError* error = nullptr);

}  // namespace five::service
