#pragma once

#include <cstdint>
#include <string>
#include <string_view>

#include "five/core/result.hpp"
#include "five/core/rule_error.hpp"
#include "five/version.hpp"

namespace five::core {

inline constexpr const char* kConfigHashAlgorithm = "cjson-v1+sha256";
inline constexpr const char* kConfigHashPrefix = "sha256-cjson-v1:";

// Effective rule parameters. All fields carry defaults (so omitted fields and
// explicit defaults hash identically). No floating-point fields are allowed in
// v1: the canonical JSON is byte-stable across C++/Python.
struct RuleConfig {
    std::uint32_t schema_version = kRuleConfigSchemaVersion;
    std::uint32_t board_size = 15;
    std::uint32_t win_length = 5;
    bool overline_win = false;
    std::string first_player = "black";
    std::string draw = "full_board";
    std::string forbidden = "none";
    std::string opening = "none";

    // Legacy-only (P0 "open four wins") switch. It is deliberately NOT part of
    // the canonical v1 config (not serialized, does not enter config_hash) and
    // every built-in rule rejects it when true. Default false.
    bool four_terminal = false;

    // Canonical JSON: keys sorted (board_size, draw, first_player, forbidden,
    // opening, overline_win, schema_version, win_length), compact separators.
    std::string canonical_json() const;
    std::string config_hash() const;  // "sha256-cjson-v1:<64 lowercase hex>"

    // Parse strict JSON object: missing fields take defaults, unknown fields
    // and wrong types are rejected. Defaults are filled for further plugin
    // validation (RulePlugin::validate_config still owns semantic checks).
    static Result<RuleConfig, RuleError> from_json(std::string_view text);

    bool operator==(const RuleConfig& other) const;
    bool operator!=(const RuleConfig& other) const { return !(*this == other); }
};

// "sha256-cjson-v1:" + sha256(canonical bytes).
std::string sha256_cjson_v1(std::string_view canonical_json);

}  // namespace five::core
