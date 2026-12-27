#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

#include "five/search/evaluator.hpp"
#include "five/version.hpp"

namespace five::service {

// P2 model/evaluator registration. For P2 this is a lightweight capability and
// availability registry (no real NN). Models with available=false are still
// listed in hello.models[] with unavailable_reason; requesting one causes the
// service to fall back to ClassicMctsEngine and report fallback_used/reason.
struct ModelRegistration {
    std::string model_id;
    std::string model_version;
    std::string display_name;
    bool available = true;
    std::string unavailable_reason;
    std::string evaluator_id;
    std::string evaluator_version;
    std::uint32_t input_encoding_version = five::kInputEncodingVersion;
    std::string model_sha256;
    std::string format = "builtin";
    std::string backend_id = "builtin";
    std::function<std::unique_ptr<search::IEvaluator>()> evaluator_factory;
};

class ModelRegistry {
public:
    bool register_model(ModelRegistration registration, std::string* error = nullptr);
    const ModelRegistration* find(std::string_view model_id) const;
    std::vector<ModelRegistration> list() const;

private:
    std::vector<std::shared_ptr<ModelRegistration>> models_;
    mutable std::mutex mutex_;
};

// Built-in P2 models: "uniform-v1" (available UniformEvaluator test/heuristic
// evaluator) and "nn-preview" (unavailable placeholder for the P4 NN slot;
// listed greyed-out with unavailable_reason="model_not_found").
const ModelRegistry& builtin_model_registry();

}  // namespace five::service
