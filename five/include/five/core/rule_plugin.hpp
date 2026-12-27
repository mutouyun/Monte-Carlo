#pragma once

#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

#include "five/core/result.hpp"
#include "five/core/rule_config.hpp"
#include "five/core/rule_error.hpp"
#include "five/core/ruleset.hpp"
#include "five/version.hpp"

namespace five::core {

// Machine-readable capability summary (drives registry listing, config
// validation and later UI/settings panels; no hard-coded rule assumptions).
struct RuleCapabilities {
    std::uint32_t min_board_size = 15;
    std::uint32_t max_board_size = 15;
    std::uint32_t min_win_length = 5;
    std::uint32_t max_win_length = 5;
    std::vector<std::string> draw_modes{"full_board"};
    std::vector<std::string> first_players{"black"};
    std::vector<std::string> forbidden_modes{"none"};
    std::vector<std::string> openings{"none"};
    bool configurable_overline_win = true;
    bool has_forbidden = false;
    bool has_opening = false;
    bool supports_draw = true;
    std::string symmetry_group = "D4";       // freestyle geometry: 8 dihedral transforms
    std::string action_kind = "place_stone";
};

struct RulePluginInfo {
    std::string rule_id;
    std::uint32_t rule_version = 0;
    std::uint32_t config_schema_version = kRuleConfigSchemaVersion;
    std::uint32_t api_version = kCoreApiVersion;
    std::string display_name;
    std::string description;
    RuleCapabilities capabilities;
    RuleConfig default_config;
    std::string default_config_hash;
};

// A registrable rule plugin: metadata + config validation (defaults resolved)
// + factory. New rules are added by implementing this interface and calling
// RuleRegistry::register_plugin; callers (CLI/tests/search/service) do not change.
class RulePlugin {
public:
    virtual ~RulePlugin() = default;
    virtual RulePluginInfo info() const = 0;
    // Returns the effective config (defaults filled + semantic validation).
    virtual Result<RuleConfig, RuleError> validate_config(const RuleConfig& requested) const = 0;
    virtual Result<std::unique_ptr<RuleSet>, RuleError> create(const RuleConfig& effective) const = 0;
};

// Built-in registry. Registration is explicit (no static-initialization-order
// tricks): the builtin() singleton calls register_builtin_rules() on first use.
class RuleRegistry {
public:
    static RuleRegistry& builtin();
    // true on success; false on null plugin, invalid metadata or duplicate
    // (rule_id, rule_version). On failure *error (if non-null) describes why.
    bool register_plugin(std::shared_ptr<RulePlugin> plugin, std::string* error = nullptr);

    const RulePlugin* find(std::string_view rule_id, std::uint32_t rule_version) const;
    bool has_rule(std::string_view rule_id) const;
    std::vector<RulePluginInfo> list() const;  // sorted by (rule_id, rule_version)

    // Unknown rule_id -> rule_not_found; known id with unknown version ->
    // rule_version_unsupported; invalid config -> the plugin's RuleError.
    Result<std::unique_ptr<RuleSet>, RuleError> create_ruleset(
        std::string_view rule_id, std::uint32_t rule_version, const RuleConfig& requested) const;

private:
    struct Entry;
    std::vector<std::shared_ptr<RulePlugin>> plugins_;
    mutable std::mutex mutex_;
};

// Explicit built-in registration (currently: freestyle-gomoku v1).
void register_builtin_rules(RuleRegistry& registry);

}  // namespace five::core
