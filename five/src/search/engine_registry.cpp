#include "five/search/engine_registry.hpp"

#include <algorithm>
#include <utility>

#include "five/search/classic_mcts.hpp"

namespace five::search {
namespace {

struct BuiltinEngineRegistry final : EngineRegistry {
    BuiltinEngineRegistry() { register_builtin_engines(*this); }
};

}  // namespace

EngineRegistry& EngineRegistry::builtin() {
    static BuiltinEngineRegistry registry;
    return registry;
}

bool EngineRegistry::register_engine(EngineRegistration registration, std::string* error) {
    if (registration.capabilities.engine_id.empty() || registration.capabilities.engine_version.empty() ||
        !registration.factory) {
        if (error != nullptr) *error = "engine registration requires engine_id, engine_version and factory";
        return false;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    for (const auto& existing : engines_) {
        if (existing->capabilities.engine_id == registration.capabilities.engine_id &&
            existing->capabilities.engine_version == registration.capabilities.engine_version) {
            if (error != nullptr) {
                *error = "duplicate engine registration: " + registration.capabilities.engine_id + " " +
                         registration.capabilities.engine_version;
            }
            return false;
        }
    }
    engines_.push_back(std::make_shared<EngineRegistration>(std::move(registration)));
    return true;
}

const EngineRegistration* EngineRegistry::find(std::string_view engine_id, std::string_view version) const {
    std::lock_guard<std::mutex> lock(mutex_);
    const EngineRegistration* fallback = nullptr;
    for (const auto& engine : engines_) {
        if (engine->capabilities.engine_id != engine_id) continue;
        if (version.empty() || engine->capabilities.engine_version == version) return engine.get();
        if (fallback == nullptr) fallback = engine.get();
    }
    return version.empty() ? fallback : nullptr;
}

bool EngineRegistry::has_engine(std::string_view engine_id) const {
    std::lock_guard<std::mutex> lock(mutex_);
    for (const auto& engine : engines_) {
        if (engine->capabilities.engine_id == engine_id) return true;
    }
    return false;
}

std::vector<EngineRegistration> EngineRegistry::list() const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<EngineRegistration> result;
    result.reserve(engines_.size());
    for (const auto& engine : engines_) result.push_back(*engine);
    std::sort(result.begin(), result.end(), [](const EngineRegistration& a, const EngineRegistration& b) {
        if (a.capabilities.engine_id != b.capabilities.engine_id) {
            return a.capabilities.engine_id < b.capabilities.engine_id;
        }
        return a.capabilities.engine_version < b.capabilities.engine_version;
    });
    return result;
}

void register_builtin_engines(EngineRegistry& registry) {
    EngineRegistration classic;
    ClassicMctsEngine engine;
    classic.capabilities = engine.capabilities();
    classic.display_name = "Classic MCTS (UCT baseline)";
    classic.description =
        "P2 classic UCT MCTS over RuleSet legal moves/terminal state with deterministic random rollouts; "
        "bounded worker threads joined before return; no evaluator/NN required.";
    classic.factory = [] { return make_classic_mcts_engine(); };
    std::string error;
    registry.register_engine(std::move(classic), &error);
}

}  // namespace five::search
