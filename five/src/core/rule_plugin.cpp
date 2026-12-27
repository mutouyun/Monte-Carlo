#include "five/core/rule_plugin.hpp"

#include <algorithm>
#include <string>
#include <utility>

#include "core/builtin_rules.hpp"

namespace five::core {

namespace {

struct BuiltinRuleRegistry final : RuleRegistry {
    BuiltinRuleRegistry() { register_builtin_rules(*this); }
};

}  // namespace

RuleRegistry& RuleRegistry::builtin() {
    static BuiltinRuleRegistry registry;
    return registry;
}

bool RuleRegistry::register_plugin(std::shared_ptr<RulePlugin> plugin, std::string* error) {
    if (!plugin) {
        if (error != nullptr) *error = "null rule plugin";
        return false;
    }
    RulePluginInfo info;
    try {
        info = plugin->info();
    } catch (...) {
        if (error != nullptr) *error = "rule plugin info() threw";
        return false;
    }
    if (info.rule_id.empty() || info.rule_version == 0) {
        if (error != nullptr) *error = "rule plugin requires non-empty rule_id and rule_version >= 1";
        return false;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    for (const auto& existing : plugins_) {
        const RulePluginInfo existing_info = existing->info();
        if (existing_info.rule_id == info.rule_id && existing_info.rule_version == info.rule_version) {
            if (error != nullptr) {
                *error = "duplicate rule plugin: " + info.rule_id + " v" + std::to_string(info.rule_version);
            }
            return false;
        }
    }
    plugins_.push_back(std::move(plugin));
    return true;
}

const RulePlugin* RuleRegistry::find(std::string_view rule_id, std::uint32_t rule_version) const {
    std::lock_guard<std::mutex> lock(mutex_);
    for (const auto& plugin : plugins_) {
        const RulePluginInfo info = plugin->info();
        if (info.rule_id == rule_id && info.rule_version == rule_version) return plugin.get();
    }
    return nullptr;
}

bool RuleRegistry::has_rule(std::string_view rule_id) const {
    std::lock_guard<std::mutex> lock(mutex_);
    for (const auto& plugin : plugins_) {
        if (plugin->info().rule_id == rule_id) return true;
    }
    return false;
}

std::vector<RulePluginInfo> RuleRegistry::list() const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<RulePluginInfo> result;
    result.reserve(plugins_.size());
    for (const auto& plugin : plugins_) result.push_back(plugin->info());
    std::sort(result.begin(), result.end(), [](const RulePluginInfo& a, const RulePluginInfo& b) {
        if (a.rule_id != b.rule_id) return a.rule_id < b.rule_id;
        return a.rule_version < b.rule_version;
    });
    return result;
}

Result<std::unique_ptr<RuleSet>, RuleError> RuleRegistry::create_ruleset(
    std::string_view rule_id, std::uint32_t rule_version, const RuleConfig& requested) const {
    const RulePlugin* plugin = find(rule_id, rule_version);
    if (plugin == nullptr) {
        if (has_rule(rule_id)) {
            return Result<std::unique_ptr<RuleSet>, RuleError>::err(make_rule_error(
                rule_error_code::kRuleVersionUnsupported,
                "rule " + std::string(rule_id) + " version " + std::to_string(rule_version) + " is not registered"));
        }
        return Result<std::unique_ptr<RuleSet>, RuleError>::err(make_rule_error(
            rule_error_code::kRuleNotFound, "rule " + std::string(rule_id) + " is not registered"));
    }
    auto validated = plugin->validate_config(requested);
    if (validated.is_err()) return Result<std::unique_ptr<RuleSet>, RuleError>::err(validated.error());
    return plugin->create(validated.value());
}

}  // namespace five::core
