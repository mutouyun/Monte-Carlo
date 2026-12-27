#include "five/service/search_resolution.hpp"

#include <algorithm>
#include <memory>
#include <string>
#include <thread>
#include <utility>

#include "five/version.hpp"

namespace five::service {
namespace {

five::Result<ResolvedSearch, ResolutionError> make_error(const char* code, std::string message, std::string field = {}) {
    return five::Result<ResolvedSearch, ResolutionError>::err(
        ResolutionError{code, std::move(message), std::move(field), false});
}

std::uint32_t hardware_threads() {
    const unsigned hw = std::thread::hardware_concurrency();
    return std::max<std::uint32_t>(1, hw == 0 ? 1u : static_cast<std::uint32_t>(hw));
}

bool check_range_u32(const std::optional<std::uint32_t>& value, const RangeU32& range, const char* field,
                     five::Result<ResolvedSearch, ResolutionError>& sink) {
    if (!value.has_value()) return true;
    if (*value < range.min || *value > range.max) {
        sink = make_error("out_of_range",
                          std::string(field) + "=" + std::to_string(*value) + " is outside limits [" +
                              std::to_string(range.min) + ", " + std::to_string(range.max) + "]",
                          field);
        return false;
    }
    return true;
}

}  // namespace

SearchLimits default_search_limits() {
    SearchLimits limits;
    limits.time_ms = RangeU32{1, 60000};
    limits.default_time_ms = 1000;
    limits.max_simulations = RangeU64{1, 5000000};
    limits.max_depth = RangeU32{1, 64};
    limits.threads = RangeU32{1, hardware_threads()};
    limits.max_candidates = RangeU32{1, 225};
    return limits;
}

std::vector<DifficultyPreset> default_difficulties() {
    const std::uint32_t hw = hardware_threads();
    std::vector<DifficultyPreset> presets;
    auto make = [&](const char* id, const char* name, const char* description, std::uint32_t time_ms,
                    std::uint64_t simulations, std::uint32_t depth, std::uint32_t threads) {
        DifficultyPreset preset;
        preset.difficulty_id = id;
        preset.display_name = name;
        preset.description = description;
        preset.engine_id = "classic-mcts";
        preset.search.schema_version = 1;
        preset.search.engine_id = "classic-mcts";
        preset.search.time_limit_ms = time_ms;
        preset.search.max_simulations = simulations;
        preset.search.max_depth = depth;
        preset.search.threads = std::min(threads, hw);
        preset.search.max_candidates = 8;
        presets.push_back(std::move(preset));
    };
    make("easy", "Easy", "Shallow, fast classic MCTS (small budget).", 200, 300, 16, 1);
    make("medium", "Medium", "Default classic MCTS baseline (balanced budget).", 800, 1500, 32, 2);
    make("hard", "Hard", "Stronger classic MCTS baseline (larger budget).", 2500, 6000, 64, 4);
    return presets;
}

const DifficultyPreset* find_difficulty(const std::vector<DifficultyPreset>& presets, const std::string& id) {
    for (const auto& preset : presets) {
        if (preset.difficulty_id == id) return &preset;
    }
    return nullptr;
}

SearchRequest merge_search_request(SearchRequest base, const SearchRequest& overlay) {
    if (overlay.schema_version) base.schema_version = overlay.schema_version;
    if (overlay.engine_id) base.engine_id = overlay.engine_id;
    if (overlay.evaluator_id) base.evaluator_id = overlay.evaluator_id;
    if (overlay.model_id) base.model_id = overlay.model_id;
    if (overlay.difficulty) base.difficulty = overlay.difficulty;
    if (overlay.time_limit_ms) base.time_limit_ms = overlay.time_limit_ms;
    if (overlay.max_simulations) base.max_simulations = overlay.max_simulations;
    if (overlay.max_depth) base.max_depth = overlay.max_depth;
    if (overlay.threads) base.threads = overlay.threads;
    if (overlay.seed) base.seed = overlay.seed;
    if (overlay.max_candidates) base.max_candidates = overlay.max_candidates;
    if (overlay.engine_options_present) {
        base.engine_options_present = true;
        for (const auto& kv : overlay.engine_options) base.engine_options[kv.first] = kv.second;
    }
    return base;
}

five::Result<ResolvedSearch, ResolutionError> resolve_search(
    const SearchRequest& request, const SearchLimits& limits,
    const search::EngineRegistry& engines, const ModelRegistry& models,
    const std::vector<DifficultyPreset>& difficulties,
    const RuleCompatibility* expected_rule) {
    if (request.schema_version.has_value() && *request.schema_version != 1) {
        return make_error("invalid_config", "unsupported SearchConfig schema_version", "schema_version");
    }
    search::SearchConfig config;
    config.schema_version = 1;
    config.engine_id = "classic-mcts";
    config.threads = 1;
    config.max_candidates = 8;
    std::string preset_model;
    if (request.difficulty.has_value()) {
        const DifficultyPreset* preset = find_difficulty(difficulties, *request.difficulty);
        if (preset == nullptr) {
            return make_error("invalid_config", "unknown difficulty preset: " + *request.difficulty, "difficulty");
        }
        config = preset->search;
        config.schema_version = 1;
        preset_model = preset->model_id;
    }
    if (request.engine_id) config.engine_id = *request.engine_id;
    if (request.time_limit_ms) config.time_limit_ms = *request.time_limit_ms;
    if (request.max_simulations) config.max_simulations = *request.max_simulations;
    if (request.max_depth) config.max_depth = *request.max_depth;
    if (request.threads) config.threads = *request.threads;
    if (request.seed) config.seed = *request.seed;
    if (request.max_candidates) config.max_candidates = *request.max_candidates;
    if (request.engine_options_present) {
        for (const auto& kv : request.engine_options) config.engine_options[kv.first] = kv.second;
    }
    if (config.engine_id.empty()) config.engine_id = "classic-mcts";
    if (!config.time_limit_ms.has_value() && !config.max_simulations.has_value()) {
        config.time_limit_ms = limits.default_time_ms;
    }
    if (config.schema_version != 1) {
        return make_error("invalid_config", "unsupported SearchConfig schema_version", "schema_version");
    }
    five::Result<ResolvedSearch, ResolutionError> sink = make_error("internal", "unreachable");
    if (!check_range_u32(config.time_limit_ms, limits.time_ms, "time_limit_ms", sink)) return sink;
    if (config.max_simulations.has_value() &&
        (*config.max_simulations < limits.max_simulations.min || *config.max_simulations > limits.max_simulations.max)) {
        return make_error("out_of_range",
                          "max_simulations is outside limits [" + std::to_string(limits.max_simulations.min) + ", " +
                              std::to_string(limits.max_simulations.max) + "]",
                          "max_simulations");
    }
    if (!check_range_u32(config.max_depth, limits.max_depth, "max_depth", sink)) return sink;
    {
        const std::optional<std::uint32_t> threads_value = config.threads;
        if (!check_range_u32(threads_value, limits.threads, "threads", sink)) return sink;
    }
    {
        const std::optional<std::uint32_t> candidates_value = config.max_candidates;
        if (!check_range_u32(candidates_value, limits.max_candidates, "max_candidates", sink)) return sink;
    }

    const search::EngineRegistration* engine = engines.find(config.engine_id);
    if (engine == nullptr || !engine->factory) {
        return make_error("unknown_engine", "engine is not registered: " + config.engine_id, "engine_id");
    }
    const std::string wanted_model = request.model_id.has_value() ? *request.model_id : preset_model;

    std::unique_ptr<search::IEvaluator> evaluator;
    std::string evaluator_id;
    std::string evaluator_version;
    std::string model_id;
    std::string model_version;
    std::string model_sha256;
    bool fallback = false;
    std::string fallback_reason;

    if (!wanted_model.empty()) {
        const std::shared_ptr<const ModelRegistration> model = models.find(wanted_model);
        if (model == nullptr) {
            fallback = true;
            fallback_reason = "model_not_found";
        } else if (!model->available) {
            fallback = true;
            fallback_reason = model->unavailable_reason.empty() ? "model_unavailable" : model->unavailable_reason;
        } else if (!model->evaluator_factory) {
            fallback = true;
            fallback_reason = "evaluator_unavailable";
        } else {
            bool compatible = true;
            if (expected_rule != nullptr && !model->rule_id.empty()) {
                compatible = model->rule_id == expected_rule->rule_id &&
                             (model->rule_version == 0 || model->rule_version == expected_rule->rule_version) &&
                             (model->rule_config_hash.empty() || model->rule_config_hash == expected_rule->config_hash) &&
                             (model->action_space_size == 0 ||
                              model->action_space_size == expected_rule->action_space_size) &&
                             (model->input_encoding_version == expected_rule->input_encoding_version);
            }
            if (!compatible) {
                fallback = true;
                fallback_reason = "model_incompatible";
            } else {
                try {
                    evaluator = model->evaluator_factory();
                } catch (...) {
                    evaluator.reset();
                }
                if (!evaluator) {
                    fallback = true;
                    fallback_reason = "evaluator_unavailable";
                } else {
                    const search::EvaluatorCapabilities caps = evaluator->capabilities();
                    if (caps.input_encoding_version != five::kInputEncodingVersion || caps.action_space_size != 225) {
                        fallback = true;
                        fallback_reason = "evaluator_incompatible";
                    } else if (engine->capabilities.requires_value && !caps.has_value) {
                        fallback = true;
                        fallback_reason = "evaluator_incompatible";
                    } else if (engine->capabilities.requires_policy && !caps.has_policy) {
                        fallback = true;
                        fallback_reason = "evaluator_incompatible";
                    } else if (!engine->capabilities.uses_evaluator && !engine->capabilities.requires_value &&
                               !engine->capabilities.requires_policy) {
                        // The requested engine does not consume evaluators at all.
                        fallback = true;
                        fallback_reason = "evaluator_not_used";
                    } else {
                        evaluator_id = caps.evaluator_id;
                        evaluator_version = caps.evaluator_version;
                        model_id = model->model_id;
                        model_version = model->model_version;
                        model_sha256 = model->model_sha256;
                    }
                }
            }
        }
    }
    if (fallback) {
        evaluator.reset();
        evaluator_id.clear();
        evaluator_version.clear();
        model_id.clear();
        model_version.clear();
        model_sha256.clear();
        const search::EngineRegistration* classic = engines.find("classic-mcts");
        if (classic == nullptr || !classic->factory) {
            return make_error("unknown_engine", "fallback engine classic-mcts is not registered", "engine_id");
        }
        engine = classic;
    }
    if (!fallback && (engine->capabilities.requires_value || engine->capabilities.requires_policy)) {
        bool compatible = evaluator != nullptr;
        if (compatible) {
            const search::EvaluatorCapabilities caps = evaluator->capabilities();
            compatible = (!engine->capabilities.requires_value || caps.has_value) &&
                         (!engine->capabilities.requires_policy || caps.has_policy);
        }
        if (!compatible) {
            fallback = true;
            fallback_reason = "evaluator_incompatible";
            evaluator.reset();
            evaluator_id.clear();
            evaluator_version.clear();
            model_id.clear();
            model_version.clear();
            model_sha256.clear();
            const search::EngineRegistration* classic = engines.find("classic-mcts");
            if (classic == nullptr || !classic->factory) {
                return make_error("unknown_engine", "fallback engine classic-mcts is not registered", "engine_id");
            }
            engine = classic;
        }
    }

    ResolvedSearch resolved;
    resolved.engine = *engine;
    resolved.engine_id = engine->capabilities.engine_id;
    resolved.engine_version = engine->capabilities.engine_version;
    resolved.evaluator_id = evaluator_id;
    resolved.evaluator_version = evaluator_version;
    resolved.model_id = model_id;
    resolved.model_version = model_version;
    resolved.model_sha256 = model_sha256;
    resolved.uses_evaluator = evaluator != nullptr;
    resolved.fallback_used = fallback;
    resolved.fallback_reason = fallback_reason;
    resolved.evaluator = std::move(evaluator);
    config.engine_id = resolved.engine_id;
    config.evaluator_id = resolved.evaluator_id;
    config.model_id = resolved.model_id;
    resolved.config = config;
    return five::Result<ResolvedSearch, ResolutionError>::ok(std::move(resolved));
}

}  // namespace five::service
