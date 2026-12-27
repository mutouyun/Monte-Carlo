#pragma once

#include <string>

namespace five::core {

struct RuleError {
    std::string code;
    std::string message;
    std::string field;  // optional: offending config field / key
};

// Stable P1 core error codes (strings on purpose: they cross the protocol boundary later).
namespace rule_error_code {
inline constexpr const char* kIllegalMove = "illegal_move";
inline constexpr const char* kGameOver = "game_over";
inline constexpr const char* kInvalidPosition = "invalid_position";
inline constexpr const char* kInvalidConfig = "invalid_config";
inline constexpr const char* kInvalidConfigValue = "invalid_config_value";
inline constexpr const char* kUnsupportedRuleFeature = "unsupported_rule_feature";
inline constexpr const char* kUnknownField = "unknown_field";
inline constexpr const char* kInvalidJson = "invalid_json";
inline constexpr const char* kRuleNotFound = "rule_not_found";
inline constexpr const char* kRuleVersionUnsupported = "rule_version_unsupported";
inline constexpr const char* kConfigRuleMismatch = "config_rule_mismatch";
inline constexpr const char* kInvalidRequest = "invalid_request";
inline constexpr const char* kInternal = "internal";
}  // namespace rule_error_code

inline RuleError make_rule_error(const char* code, std::string message, std::string field = {}) {
    return RuleError{code, std::move(message), std::move(field)};
}

}  // namespace five::core
