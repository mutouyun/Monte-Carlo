#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "five/core/position.hpp"
#include "five/core/result.hpp"
#include "five/core/rule_config.hpp"
#include "five/core/rule_error.hpp"
#include "five/core/ruleset.hpp"
#include "five/version.hpp"

namespace five::core {

class Game;

// Rule metadata frozen into GameSpec / GameRecord / future training headers.
struct GameSpec {
    std::uint32_t schema_version = kGameSpecSchemaVersion;
    std::string rule_id;
    std::uint32_t rule_version = 0;
    RuleConfig rule_config;
    std::string config_hash;
    std::string config_hash_alg = kConfigHashAlgorithm;
    std::uint32_t hash_version = kHashVersion;
    std::uint32_t input_encoding_version = kInputEncodingVersion;
    std::uint32_t api_version = kCoreApiVersion;

    static GameSpec from_rule(const RuleSet& rules);
    std::string to_json() const;
    static Result<GameSpec, RuleError> from_json(std::string_view text);
    bool operator==(const GameSpec& other) const;
    bool operator!=(const GameSpec& other) const { return !(*this == other); }
};

struct GameResult {
    // "finished" | "unfinished"
    std::string status = "finished";
    // "black" | "white" | "draw" | "" (unfinished)
    std::string winner;
    // "five" | "draw_full_board" | "" (unfinished/ongoing)
    std::string reason;
    std::uint32_t plies = 0;

    bool operator==(const GameResult& other) const {
        return status == other.status && winner == other.winner && reason == other.reason &&
               plies == other.plies;
    }
    bool operator!=(const GameResult& other) const { return !(*this == other); }
};

struct GameRecordMeta {
    std::string game_id;
    std::string dataset_id;
    std::uint64_t game_index = 0;
    std::optional<std::uint64_t> seed;
    std::string engine_id;
    std::string engine_version;
    std::string evaluator_id;
    std::string evaluator_version;
    std::string model_id;
    std::string model_version;
    std::string model_sha256;
};

// P1 game record: rules/version metadata, move list, result, final hash and
// engine/evaluator/model identity. Per-move search traces are P2 additions (the
// schema is versioned so optional fields can be appended compatibly).
struct GameRecord {
    std::uint32_t schema_version = kGameRecordSchemaVersion;
    std::string game_id;
    std::string dataset_id;
    std::uint64_t game_index = 0;
    std::optional<std::uint64_t> seed;
    GameSpec spec;
    std::vector<Move> moves;
    GameResult result;
    std::uint64_t final_hash = 0;
    std::uint32_t hash_version = kHashVersion;
    std::string engine_id;
    std::string engine_version;
    std::string evaluator_id;
    std::string evaluator_version;
    std::string model_id;
    std::string model_version;
    std::string model_sha256;

    std::string to_json() const;
    static Result<GameRecord, RuleError> from_json(std::string_view text);
};

GameRecord make_game_record(const RuleSet& rules, const Game& game, const GameRecordMeta& meta);

// Replays the recorded moves through the given RuleSet and verifies: rule
// identity/config hash, every move legality, result consistency, final hash.
// Returns the final position or an error.
Result<Position, RuleError> replay_game_record(const RuleSet& rules, const GameRecord& record);

}  // namespace five::core
