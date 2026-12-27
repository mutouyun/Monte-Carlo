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
    // P4A A3: compatibility + provenance metadata used by resolve_search and
    // hello.models. Empty rule_id/rule_config_hash mean "rules-agnostic"
    // (used by the builtin uniform test evaluator and legacy P2 tests).
    std::string rule_id;
    std::uint32_t rule_version = 0;
    std::string rule_config_hash;
    std::uint32_t action_space_size = 225;
    std::string backend_version;
    std::uint32_t opset = 0;
    std::uint32_t ir_version = 0;
    std::uint64_t artifact_bytes = 0;
    std::string artifact_path;
    std::string manifest_path;
};

class ModelRegistry {
public:
    bool register_model(ModelRegistration registration, std::string* error = nullptr);
    // Returns a snapshot of the active registration; safe against concurrent
    // activate_model/rollback_model swaps (the snapshot keeps it alive).
    std::shared_ptr<const ModelRegistration> find(std::string_view model_id) const;
    std::vector<ModelRegistration> list() const;
    // Atomically replace (or insert) the active registration for model_id.
    // The previous active registration is pushed onto that model's rollback
    // history; in-flight evaluators created from the old snapshot stay valid.
    bool activate_model(ModelRegistration registration, std::string* error = nullptr);
    // Restore the previous active registration for model_id (LIFO, bounded
    // history). Returns false when there is no history entry.
    bool rollback_model(std::string_view model_id, std::string* error = nullptr);
    std::size_t history_depth(std::string_view model_id) const;

private:
    struct Entry {
        std::shared_ptr<const ModelRegistration> active;
        std::vector<std::shared_ptr<const ModelRegistration>> history;
    };
    std::vector<Entry> models_;
    mutable std::mutex mutex_;
};

// Built-in P2 models: "uniform-v1" (available UniformEvaluator test/heuristic
// evaluator) and "nn-preview" (unavailable placeholder for the P4 NN slot;
// listed greyed-out with unavailable_reason="model_not_found").
const ModelRegistry& builtin_model_registry();

}  // namespace five::service
