#include "five/core/game_record.hpp"

#include <cstdio>
#include <string>
#include <utility>

#include "core/json.hpp"
#include "five/core/game.hpp"

namespace five::core {
namespace {

std::string hash_hex(std::uint64_t value) {
    char buffer[17];
    std::snprintf(buffer, sizeof(buffer), "%016llx", static_cast<unsigned long long>(value));
    return std::string(buffer);
}

bool parse_hash_hex(const std::string& text, std::uint64_t& out) {
    if (text.size() != 16) return false;
    std::uint64_t value = 0;
    for (const char c : text) {
        value <<= 4;
        if (c >= '0' && c <= '9') value |= static_cast<std::uint64_t>(c - '0');
        else if (c >= 'a' && c <= 'f') value |= static_cast<std::uint64_t>(c - 'a' + 10);
        else return false;
    }
    out = value;
    return true;
}

bool get_string(const detail::Json& obj, const char* key, std::string& out, RuleError& error) {
    const detail::Json* value = obj.find(key);
    if (value == nullptr || !value->is_string()) {
        error = make_rule_error(rule_error_code::kInvalidConfigValue,
                                std::string("missing or non-string field: ") + key, key);
        return false;
    }
    out = value->as_string();
    return true;
}

bool get_u32(const detail::Json& obj, const char* key, std::uint32_t& out, RuleError& error) {
    const detail::Json* value = obj.find(key);
    if (value == nullptr || !value->is_integer() || (value->is_signed_integer() && value->as_int64() < 0)) {
        error = make_rule_error(rule_error_code::kInvalidConfigValue,
                                std::string("missing or non-integer field: ") + key, key);
        return false;
    }
    try {
        const std::uint64_t v = value->as_uint64();
        if (v > 0xFFFFFFFFull) {
            error = make_rule_error(rule_error_code::kInvalidConfigValue,
                                    std::string("field out of range: ") + key, key);
            return false;
        }
        out = static_cast<std::uint32_t>(v);
        return true;
    } catch (...) {
        error = make_rule_error(rule_error_code::kInvalidConfigValue,
                                std::string("bad integer field: ") + key, key);
        return false;
    }
}

bool get_u64(const detail::Json& obj, const char* key, std::uint64_t& out, RuleError& error) {
    const detail::Json* value = obj.find(key);
    if (value == nullptr || !value->is_integer() || (value->is_signed_integer() && value->as_int64() < 0)) {
        error = make_rule_error(rule_error_code::kInvalidConfigValue,
                                std::string("missing or non-integer field: ") + key, key);
        return false;
    }
    try {
        out = value->as_uint64();
        return true;
    } catch (...) {
        error = make_rule_error(rule_error_code::kInvalidConfigValue,
                                std::string("bad integer field: ") + key, key);
        return false;
    }
}

void get_optional_string(const detail::Json& obj, const char* key, std::string& out) {
    const detail::Json* value = obj.find(key);
    if (value != nullptr && value->is_string()) out = value->as_string();
}

detail::Json rule_config_json(const RuleConfig& config) {
    detail::Json value;
    std::string error;
    detail::Json::parse(config.canonical_json(), value, error);
    return value;
}

}  // namespace

GameSpec GameSpec::from_rule(const RuleSet& rules) {
    const RuleInfo info = rules.info();
    GameSpec spec;
    spec.schema_version = kGameSpecSchemaVersion;
    spec.rule_id = info.rule_id;
    spec.rule_version = info.rule_version;
    spec.rule_config = info.config;
    spec.config_hash = info.config_hash;
    spec.config_hash_alg = info.config_hash_alg;
    spec.hash_version = info.hash_version;
    spec.input_encoding_version = kInputEncodingVersion;
    spec.api_version = info.api_version;
    return spec;
}

std::string GameSpec::to_json() const {
    detail::Json::Object obj;
    obj["api_version"] = detail::Json(api_version);
    obj["config_hash"] = detail::Json(config_hash);
    obj["config_hash_alg"] = detail::Json(config_hash_alg);
    obj["hash_version"] = detail::Json(hash_version);
    obj["input_encoding_version"] = detail::Json(input_encoding_version);
    obj["rule_config"] = rule_config_json(rule_config);
    obj["rule_id"] = detail::Json(rule_id);
    obj["rule_version"] = detail::Json(rule_version);
    obj["schema_version"] = detail::Json(schema_version);
    return detail::Json(std::move(obj)).dump();
}

Result<GameSpec, RuleError> GameSpec::from_json(std::string_view text) {
    try {
        detail::Json root;
        std::string parse_error;
        if (!detail::Json::parse(text, root, parse_error) || !root.is_object()) {
            return Result<GameSpec, RuleError>::err(make_rule_error(
                rule_error_code::kInvalidJson,
                "invalid GameSpec JSON: " + (parse_error.empty() ? std::string("not an object") : parse_error)));
        }
        GameSpec spec;
        RuleError error;
        if (!get_u32(root, "schema_version", spec.schema_version, error)) return Result<GameSpec, RuleError>::err(error);
        if (!get_string(root, "rule_id", spec.rule_id, error)) return Result<GameSpec, RuleError>::err(error);
        if (!get_u32(root, "rule_version", spec.rule_version, error)) return Result<GameSpec, RuleError>::err(error);
        if (!get_string(root, "config_hash", spec.config_hash, error)) return Result<GameSpec, RuleError>::err(error);
        if (!get_string(root, "config_hash_alg", spec.config_hash_alg, error)) return Result<GameSpec, RuleError>::err(error);
        if (!get_u32(root, "hash_version", spec.hash_version, error)) return Result<GameSpec, RuleError>::err(error);
        if (!get_u32(root, "input_encoding_version", spec.input_encoding_version, error)) {
            return Result<GameSpec, RuleError>::err(error);
        }
        if (!get_u32(root, "api_version", spec.api_version, error)) return Result<GameSpec, RuleError>::err(error);
        const detail::Json* rc = root.find("rule_config");
        if (rc == nullptr) {
            return Result<GameSpec, RuleError>::err(make_rule_error(
                rule_error_code::kInvalidConfigValue, "missing field: rule_config", "rule_config"));
        }
        auto parsed_config = RuleConfig::from_json(rc->dump());
        if (parsed_config.is_err()) return Result<GameSpec, RuleError>::err(parsed_config.error());
        spec.rule_config = parsed_config.value();

        if (spec.schema_version != kGameSpecSchemaVersion || spec.api_version != kCoreApiVersion ||
            spec.hash_version != kHashVersion || spec.input_encoding_version != kInputEncodingVersion) {
            return Result<GameSpec, RuleError>::err(make_rule_error(
                rule_error_code::kConfigRuleMismatch, "unsupported GameSpec schema/api/hash/encoding version"));
        }
        const std::string expected_hash = spec.rule_config.config_hash();
        if (spec.config_hash != expected_hash) {
            return Result<GameSpec, RuleError>::err(make_rule_error(
                rule_error_code::kConfigRuleMismatch,
                "GameSpec config_hash does not match canonical rule_config hash", "config_hash"));
        }
        if (spec.config_hash_alg != kConfigHashAlgorithm) {
            return Result<GameSpec, RuleError>::err(make_rule_error(
                rule_error_code::kConfigRuleMismatch, "unsupported config_hash_alg", "config_hash_alg"));
        }
        return Result<GameSpec, RuleError>::ok(spec);
    } catch (const std::exception& e) {
        return Result<GameSpec, RuleError>::err(make_rule_error(
            rule_error_code::kInvalidConfigValue, std::string("invalid GameSpec JSON: ") + e.what()));
    }
}

bool GameSpec::operator==(const GameSpec& other) const {
    return schema_version == other.schema_version && rule_id == other.rule_id &&
           rule_version == other.rule_version && rule_config == other.rule_config &&
           config_hash == other.config_hash && config_hash_alg == other.config_hash_alg &&
           hash_version == other.hash_version &&
           input_encoding_version == other.input_encoding_version && api_version == other.api_version;
}

std::string GameRecord::to_json() const {
    detail::Json::Object obj;
    obj["dataset_id"] = detail::Json(dataset_id);
    obj["engine_id"] = detail::Json(engine_id);
    obj["engine_version"] = detail::Json(engine_version);
    obj["evaluator_id"] = detail::Json(evaluator_id);
    obj["evaluator_version"] = detail::Json(evaluator_version);
    obj["final_hash"] = detail::Json(hash_hex(final_hash));
    obj["game_id"] = detail::Json(game_id);
    obj["game_index"] = detail::Json(game_index);
    obj["hash_version"] = detail::Json(hash_version);
    obj["model_id"] = detail::Json(model_id);
    obj["model_sha256"] = detail::Json(model_sha256);
    obj["model_version"] = detail::Json(model_version);
    detail::Json::Array moves_json;
    moves_json.reserve(moves.size());
    for (const Move& move : moves) {
        detail::Json::Object entry;
        entry["move"] = detail::Json(move.index);
        moves_json.emplace_back(std::move(entry));
    }
    obj["moves"] = detail::Json(std::move(moves_json));
    detail::Json::Object result_json;
    result_json["plies"] = detail::Json(result.plies);
    result_json["reason"] = detail::Json(result.reason);
    result_json["status"] = detail::Json(result.status);
    result_json["winner"] = detail::Json(result.winner);
    obj["result"] = detail::Json(std::move(result_json));
    obj["schema_version"] = detail::Json(schema_version);
    if (seed.has_value()) obj["seed"] = detail::Json(*seed);
    else obj["seed"] = detail::Json(nullptr);
    detail::Json spec_json;
    std::string spec_error;
    detail::Json::parse(spec.to_json(), spec_json, spec_error);
    obj["spec"] = std::move(spec_json);
    return detail::Json(std::move(obj)).dump();
}

Result<GameRecord, RuleError> GameRecord::from_json(std::string_view text) {
    try {
        detail::Json root;
        std::string parse_error;
        if (!detail::Json::parse(text, root, parse_error) || !root.is_object()) {
            return Result<GameRecord, RuleError>::err(make_rule_error(
                rule_error_code::kInvalidJson,
                "invalid GameRecord JSON: " + (parse_error.empty() ? std::string("not an object") : parse_error)));
        }
        GameRecord record;
        RuleError error;
        if (!get_u32(root, "schema_version", record.schema_version, error)) {
            return Result<GameRecord, RuleError>::err(error);
        }
        get_optional_string(root, "game_id", record.game_id);
        get_optional_string(root, "dataset_id", record.dataset_id);
        const detail::Json* gi = root.find("game_index");
        if (gi != nullptr && gi->is_integer() && !(gi->is_signed_integer() && gi->as_int64() < 0)) {
            record.game_index = gi->as_uint64();
        }
        const detail::Json* seed = root.find("seed");
        if (seed != nullptr && !seed->is_null()) {
            if (!seed->is_integer() || (seed->is_signed_integer() && seed->as_int64() < 0)) {
                return Result<GameRecord, RuleError>::err(make_rule_error(
                    rule_error_code::kInvalidConfigValue, "seed must be null or a uint64", "seed"));
            }
            record.seed = seed->as_uint64();
        }
        const detail::Json* spec_json = root.find("spec");
        if (spec_json == nullptr || !spec_json->is_object()) {
            return Result<GameRecord, RuleError>::err(make_rule_error(
                rule_error_code::kInvalidConfigValue, "missing object field: spec", "spec"));
        }
        auto parsed_spec = GameSpec::from_json(spec_json->dump());
        if (parsed_spec.is_err()) return Result<GameRecord, RuleError>::err(parsed_spec.error());
        record.spec = parsed_spec.value();

        if (record.schema_version != kGameRecordSchemaVersion || record.spec.hash_version != kHashVersion ||
            record.spec.input_encoding_version != kInputEncodingVersion) {
            return Result<GameRecord, RuleError>::err(make_rule_error(
                rule_error_code::kConfigRuleMismatch, "unsupported GameRecord schema/encoding version"));
        }

        const detail::Json* moves_json = root.find("moves");
        if (moves_json == nullptr || !moves_json->is_array()) {
            return Result<GameRecord, RuleError>::err(make_rule_error(
                rule_error_code::kInvalidConfigValue, "missing array field: moves", "moves"));
        }
        const BoardGeometry geometry(record.spec.rule_config.board_size);
        if (!geometry.valid()) {
            return Result<GameRecord, RuleError>::err(make_rule_error(
                rule_error_code::kInvalidConfigValue, "record has invalid board_size"));
        }
        record.moves.reserve(moves_json->as_array().size());
        for (const detail::Json& item : moves_json->as_array()) {
            if (!item.is_object()) {
                return Result<GameRecord, RuleError>::err(make_rule_error(
                    rule_error_code::kInvalidConfigValue, "each move entry must be an object like {\"move\": idx}"));
            }
            const detail::Json* mv = item.find("move");
            if (mv == nullptr || !mv->is_integer() || (mv->is_signed_integer() && mv->as_int64() < 0)) {
                return Result<GameRecord, RuleError>::err(make_rule_error(
                    rule_error_code::kInvalidConfigValue, "move entry requires an integer 'move' field", "moves"));
            }
            const std::uint64_t idx = mv->as_uint64();
            if (!geometry.in_bounds(static_cast<std::uint32_t>(idx))) {
                return Result<GameRecord, RuleError>::err(make_rule_error(
                    rule_error_code::kInvalidConfigValue, "move index out of range", "moves"));
            }
            record.moves.emplace_back(static_cast<std::uint32_t>(idx));
        }
        const detail::Json* result_json = root.find("result");
        if (result_json == nullptr || !result_json->is_object()) {
            return Result<GameRecord, RuleError>::err(make_rule_error(
                rule_error_code::kInvalidConfigValue, "missing object field: result", "result"));
        }
        if (!get_u32(*result_json, "plies", record.result.plies, error)) {
            return Result<GameRecord, RuleError>::err(error);
        }
        if (!get_string(*result_json, "status", record.result.status, error) ||
            !get_string(*result_json, "winner", record.result.winner, error) ||
            !get_string(*result_json, "reason", record.result.reason, error)) {
            return Result<GameRecord, RuleError>::err(error);
        }
        if (record.result.status != "finished" && record.result.status != "unfinished") {
            return Result<GameRecord, RuleError>::err(make_rule_error(
                rule_error_code::kInvalidConfigValue, "result.status must be finished or unfinished", "result.status"));
        }
        const detail::Json* final_hash = root.find("final_hash");
        if (final_hash == nullptr || !final_hash->is_string() ||
            !parse_hash_hex(final_hash->as_string(), record.final_hash)) {
            return Result<GameRecord, RuleError>::err(make_rule_error(
                rule_error_code::kInvalidConfigValue, "final_hash must be 16 lowercase hex chars", "final_hash"));
        }
        if (!get_u32(root, "hash_version", record.hash_version, error)) {
            return Result<GameRecord, RuleError>::err(error);
        }
        if (record.hash_version != record.spec.hash_version) {
            return Result<GameRecord, RuleError>::err(make_rule_error(
                rule_error_code::kConfigRuleMismatch, "record hash_version differs from spec hash_version"));
        }
        get_optional_string(root, "engine_id", record.engine_id);
        get_optional_string(root, "engine_version", record.engine_version);
        get_optional_string(root, "evaluator_id", record.evaluator_id);
        get_optional_string(root, "evaluator_version", record.evaluator_version);
        get_optional_string(root, "model_id", record.model_id);
        get_optional_string(root, "model_version", record.model_version);
        get_optional_string(root, "model_sha256", record.model_sha256);
        return Result<GameRecord, RuleError>::ok(record);
    } catch (const std::exception& e) {
        return Result<GameRecord, RuleError>::err(make_rule_error(
            rule_error_code::kInvalidConfigValue, std::string("invalid GameRecord JSON: ") + e.what()));
    }
}

GameRecord make_game_record(const RuleSet& rules, const Game& game, const GameRecordMeta& meta) {
    GameRecord record;
    record.schema_version = kGameRecordSchemaVersion;
    record.game_id = meta.game_id;
    record.dataset_id = meta.dataset_id;
    record.game_index = meta.game_index;
    record.seed = meta.seed;
    record.spec = GameSpec::from_rule(rules);
    record.moves = game.moves();
    record.final_hash = game.position().position_hash();
    record.hash_version = rules.info().hash_version;
    const TerminalState terminal = rules.terminal(game.position());
    record.result.plies = static_cast<std::uint32_t>(record.moves.size());
    if (!terminal.is_terminal()) {
        record.result.status = "unfinished";
        record.result.winner.clear();
        record.result.reason.clear();
    } else {
        record.result.status = "finished";
        if (terminal.status == GameStatus::Draw) {
            record.result.winner = "draw";
        } else {
            record.result.winner = terminal.winner.has_value() ? to_string(*terminal.winner) : "draw";
        }
        record.result.reason = to_string(terminal.reason);
    }
    record.engine_id = meta.engine_id;
    record.engine_version = meta.engine_version;
    record.evaluator_id = meta.evaluator_id;
    record.evaluator_version = meta.evaluator_version;
    record.model_id = meta.model_id;
    record.model_version = meta.model_version;
    record.model_sha256 = meta.model_sha256;
    return record;
}

Result<Position, RuleError> replay_game_record(const RuleSet& rules, const GameRecord& record) {
    const RuleInfo info = rules.info();
    if (record.spec.rule_id != info.rule_id) {
        return Result<Position, RuleError>::err(make_rule_error(
            rule_error_code::kRuleNotFound,
            "record rule_id " + record.spec.rule_id + " does not match ruleset " + info.rule_id));
    }
    if (record.spec.rule_version != info.rule_version) {
        return Result<Position, RuleError>::err(make_rule_error(
            rule_error_code::kRuleVersionUnsupported,
            "record rule_version " + std::to_string(record.spec.rule_version) +
                " does not match ruleset version " + std::to_string(info.rule_version)));
    }
    if (record.spec.config_hash != info.config_hash || record.spec.rule_config != info.config ||
        record.spec.hash_version != info.hash_version || record.hash_version != info.hash_version) {
        return Result<Position, RuleError>::err(make_rule_error(
            rule_error_code::kConfigRuleMismatch,
            "record rule config/hash_version does not match the ruleset"));
    }
    Position position = rules.initial_position();
    for (std::size_t i = 0; i < record.moves.size(); ++i) {
        auto next = rules.apply(position, record.moves[i]);
        if (next.is_err()) {
            RuleError error = next.error();
            error.message = "move " + std::to_string(i) + ": " + error.message;
            return Result<Position, RuleError>::err(error);
        }
        position = next.value();
    }
    const TerminalState terminal = rules.terminal(position);
    std::string expected_status;
    std::string expected_winner;
    std::string expected_reason;
    if (!terminal.is_terminal()) {
        expected_status = "unfinished";
    } else {
        expected_status = "finished";
        expected_winner = terminal.status == GameStatus::Draw
                              ? "draw"
                              : (terminal.winner.has_value() ? to_string(*terminal.winner) : "draw");
        expected_reason = to_string(terminal.reason);
    }
    if (record.result.status != expected_status || record.result.winner != expected_winner ||
        record.result.reason != expected_reason || record.result.plies != record.moves.size()) {
        return Result<Position, RuleError>::err(make_rule_error(
            rule_error_code::kInvalidPosition, "record result does not match replayed terminal state"));
    }
    if (record.final_hash != position.position_hash()) {
        return Result<Position, RuleError>::err(make_rule_error(
            rule_error_code::kInvalidPosition, "record final_hash does not match replayed position hash"));
    }
    return Result<Position, RuleError>::ok(position);
}

}  // namespace five::core
