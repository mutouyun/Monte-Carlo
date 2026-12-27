#include "five/service/model_registry.hpp"

#include <algorithm>
#include <memory>
#include <utility>

#include "five/search/mocks.hpp"

namespace five::service {

bool ModelRegistry::register_model(ModelRegistration registration, std::string* error) {
    if (registration.model_id.empty() || registration.model_version.empty()) {
        if (error != nullptr) *error = "model registration requires model_id and model_version";
        return false;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    for (const auto& existing : models_) {
        if (existing.active->model_id == registration.model_id) {
            if (error != nullptr) *error = "duplicate model registration: " + registration.model_id;
            return false;
        }
    }
    Entry entry;
    entry.active = std::make_shared<const ModelRegistration>(std::move(registration));
    models_.push_back(std::move(entry));
    return true;
}

std::shared_ptr<const ModelRegistration> ModelRegistry::find(std::string_view model_id) const {
    std::lock_guard<std::mutex> lock(mutex_);
    for (const auto& model : models_) {
        if (model.active->model_id == model_id) return model.active;
    }
    return nullptr;
}

std::vector<ModelRegistration> ModelRegistry::list() const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<ModelRegistration> result;
    result.reserve(models_.size());
    for (const auto& model : models_) result.push_back(*model.active);
    std::sort(result.begin(), result.end(), [](const ModelRegistration& a, const ModelRegistration& b) {
        return a.model_id < b.model_id;
    });
    return result;
}

bool ModelRegistry::activate_model(ModelRegistration registration, std::string* error) {
    if (registration.model_id.empty() || registration.model_version.empty()) {
        if (error != nullptr) *error = "model activation requires model_id and model_version";
        return false;
    }
    constexpr std::size_t kMaxHistory = 8;
    auto next = std::make_shared<const ModelRegistration>(std::move(registration));
    std::lock_guard<std::mutex> lock(mutex_);
    for (auto& entry : models_) {
        if (entry.active->model_id == next->model_id) {
            entry.history.push_back(entry.active);
            if (entry.history.size() > kMaxHistory) entry.history.erase(entry.history.begin());
            entry.active = std::move(next);
            return true;
        }
    }
    Entry entry;
    entry.active = std::move(next);
    models_.push_back(std::move(entry));
    return true;
}

bool ModelRegistry::rollback_model(std::string_view model_id, std::string* error) {
    std::lock_guard<std::mutex> lock(mutex_);
    for (auto& entry : models_) {
        if (entry.active->model_id == model_id) {
            if (entry.history.empty()) {
                if (error != nullptr) *error = "no rollback history for model: " + std::string(model_id);
                return false;
            }
            entry.active = entry.history.back();
            entry.history.pop_back();
            return true;
        }
    }
    if (error != nullptr) *error = "model not registered: " + std::string(model_id);
    return false;
}

std::size_t ModelRegistry::history_depth(std::string_view model_id) const {
    std::lock_guard<std::mutex> lock(mutex_);
    for (const auto& entry : models_) {
        if (entry.active->model_id == model_id) return entry.history.size();
    }
    return 0;
}

namespace {

void initialize_builtin_models(ModelRegistry& registry) {
    ModelRegistration uniform;
    uniform.model_id = "uniform-v1";
    uniform.model_version = "1.0.0";
    uniform.display_name = "Uniform Evaluator (builtin P2 test/heuristic model)";
    uniform.available = true;
    uniform.evaluator_id = "uniform-v1";
    uniform.evaluator_version = "1.0.0";
    uniform.input_encoding_version = five::kInputEncodingVersion;
    uniform.format = "builtin";
    uniform.backend_id = "uniform-evaluator";
    uniform.evaluator_factory = [] { return std::unique_ptr<search::IEvaluator>(new search::UniformEvaluator()); };
    registry.register_model(std::move(uniform));

    ModelRegistration preview;
    preview.model_id = "nn-preview";
    preview.model_version = "0.0.0";
    preview.display_name = "NN model slot (reserved for P4; not installed)";
    preview.available = false;
    preview.unavailable_reason = "model_not_found";
    preview.evaluator_id = "onnx-nn";
    preview.evaluator_version = "0.0.0";
    preview.input_encoding_version = five::kInputEncodingVersion;
    preview.format = "onnx";
    preview.backend_id = "onnxruntime";
    registry.register_model(std::move(preview));
}

}  // namespace

const ModelRegistry& builtin_model_registry() {
    static ModelRegistry registry;
    static const bool initialized = (initialize_builtin_models(registry), true);
    (void)initialized;
    return registry;
}

}  // namespace five::service
