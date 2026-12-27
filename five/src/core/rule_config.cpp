#include "five/core/rule_config.hpp"

#include <algorithm>
#include <limits>
#include <string>

#include "core/json.hpp"
#include "five/core/geometry.hpp"
#include "five/core/sha256.hpp"

namespace five::core {
namespace {

void append_string(std::string& out, const std::string& value) {
    detail::json_detail::dump_string(value, out);
}

bool read_uint32(const detail::Json& obj, const char* key, std::uint32_t& out,
                 Result<RuleConfig, RuleError>& error_sink) {
    const detail::Json* value = obj.find(key);
    if (value == nullptr) return true;  // missing -> keep default
    if (!value->is_integer() || (value->is_signed_integer() && value->as_int64() < 0)) {
        error_sink = Result<RuleConfig, RuleError>::err(make_rule_error(
            rule_error_code::kInvalidConfigValue, std::string(key) + " must be a non-negative integer", key));
        return false;
    }
    const std::uint64_t v = value->as_uint64();
    if (v > std::numeric_limits<std::uint32_t>::max()) {
        error_sink = Result<RuleConfig, RuleError>::err(make_rule_error(
            rule_error_code::kInvalidConfigValue, std::string(key) + " is out of range", key));
        return false;
    }
    out = static_cast<std::uint32_t>(v);
    return true;
}

bool read_bool(const detail::Json& obj, const char* key, bool& out,
               Result<RuleConfig, RuleError>& error_sink) {
    const detail::Json* value = obj.find(key);
    if (value == nullptr) return true;
    if (!value->is_bool()) {
        error_sink = Result<RuleConfig, RuleError>::err(make_rule_error(
            rule_error_code::kInvalidConfigValue, std::string(key) + " must be a boolean", key));
        return false;
    }
    out = value->as_bool();
    return true;
}

bool read_string(const detail::Json& obj, const char* key, std::string& out,
                 Result<RuleConfig, RuleError>& error_sink) {
    const detail::Json* value = obj.find(key);
    if (value == nullptr) return true;
    if (!value->is_string()) {
        error_sink = Result<RuleConfig, RuleError>::err(make_rule_error(
            rule_error_code::kInvalidConfigValue, std::string(key) + " must be a string", key));
        return false;
    }
    out = value->as_string();
    return true;
}

}  // namespace

std::string RuleConfig::canonical_json() const {
    std::string out;
    out += "{\"board_size\":";
    out += std::to_string(board_size);
    out += ",\"draw\":";
    append_string(out, draw);
    out += ",\"first_player\":";
    append_string(out, first_player);
    out += ",\"forbidden\":";
    append_string(out, forbidden);
    out += ",\"opening\":";
    append_string(out, opening);
    out += ",\"overline_win\":";
    out += overline_win ? "true" : "false";
    out += ",\"schema_version\":";
    out += std::to_string(schema_version);
    out += ",\"win_length\":";
    out += std::to_string(win_length);
    out += '}';
    return out;
}

std::string sha256_cjson_v1(std::string_view canonical_json) {
    return std::string(kConfigHashPrefix) + sha256_hex(canonical_json);
}

std::string RuleConfig::config_hash() const {
    return sha256_cjson_v1(canonical_json());
}

Result<RuleConfig, RuleError> RuleConfig::from_json(std::string_view text) {
    detail::Json root;
    std::string parse_error;
    if (!detail::Json::parse(text, root, parse_error)) {
        return Result<RuleConfig, RuleError>::err(
            make_rule_error(rule_error_code::kInvalidJson, "invalid RuleConfig JSON: " + parse_error));
    }
    if (!root.is_object()) {
        return Result<RuleConfig, RuleError>::err(
            make_rule_error(rule_error_code::kInvalidJson, "RuleConfig JSON must be an object"));
    }
    const auto& obj = root.as_object();
    static const char* allowed[] = {"board_size", "draw", "first_player", "forbidden",
                                    "opening", "overline_win", "schema_version", "win_length"};
    for (const auto& kv : obj) {
        bool known = false;
        for (const char* key : allowed) known = known || (kv.first == key);
        if (!known) {
            return Result<RuleConfig, RuleError>::err(make_rule_error(
                rule_error_code::kUnknownField, "unknown RuleConfig field: " + kv.first, kv.first));
        }
    }

    RuleConfig config;
    Result<RuleConfig, RuleError> sink = Result<RuleConfig, RuleError>::ok(config);
    if (!read_uint32(root, "schema_version", config.schema_version, sink)) return sink;
    if (!read_uint32(root, "board_size", config.board_size, sink)) return sink;
    if (!read_uint32(root, "win_length", config.win_length, sink)) return sink;
    if (!read_bool(root, "overline_win", config.overline_win, sink)) return sink;
    if (!read_string(root, "first_player", config.first_player, sink)) return sink;
    if (!read_string(root, "draw", config.draw, sink)) return sink;
    if (!read_string(root, "forbidden", config.forbidden, sink)) return sink;
    if (!read_string(root, "opening", config.opening, sink)) return sink;

    if (config.schema_version != kRuleConfigSchemaVersion) {
        return Result<RuleConfig, RuleError>::err(make_rule_error(
            rule_error_code::kInvalidConfigValue,
            "unsupported RuleConfig schema_version " + std::to_string(config.schema_version), "schema_version"));
    }
    if (config.board_size < kMinBoardSize || config.board_size > kMaxBoardSize) {
        return Result<RuleConfig, RuleError>::err(make_rule_error(
            rule_error_code::kInvalidConfigValue, "board_size out of supported range [5,19]", "board_size"));
    }
    if (config.win_length < 1 || config.win_length > config.board_size) {
        return Result<RuleConfig, RuleError>::err(make_rule_error(
            rule_error_code::kInvalidConfigValue, "win_length must be in [1, board_size]", "win_length"));
    }
    return Result<RuleConfig, RuleError>::ok(config);
}

bool RuleConfig::operator==(const RuleConfig& other) const {
    return schema_version == other.schema_version && board_size == other.board_size &&
           win_length == other.win_length && overline_win == other.overline_win &&
           first_player == other.first_player && draw == other.draw &&
           forbidden == other.forbidden && opening == other.opening &&
           four_terminal == other.four_terminal;
}

}  // namespace five::core
