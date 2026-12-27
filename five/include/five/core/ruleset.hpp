#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "five/core/position.hpp"
#include "five/core/result.hpp"
#include "five/core/rule_config.hpp"
#include "five/core/rule_error.hpp"
#include "five/version.hpp"

namespace five::core {

enum class GameStatus : std::uint8_t { Ongoing = 0, Win = 1, Draw = 2 };
enum class TerminalReason : std::uint8_t { None = 0, Five = 1, DrawFullBoard = 2 };

inline const char* to_string(GameStatus status) noexcept {
    switch (status) {
    case GameStatus::Win: return "win";
    case GameStatus::Draw: return "draw";
    default: return "ongoing";
    }
}
inline const char* to_string(TerminalReason reason) noexcept {
    switch (reason) {
    case TerminalReason::Five: return "five";
    case TerminalReason::DrawFullBoard: return "draw_full_board";
    default: return "";
    }
}

struct TerminalState {
    GameStatus status = GameStatus::Ongoing;
    std::optional<Player> winner;
    TerminalReason reason = TerminalReason::None;

    bool is_terminal() const noexcept { return status != GameStatus::Ongoing; }
    bool operator==(const TerminalState& other) const noexcept {
        return status == other.status && winner == other.winner && reason == other.reason;
    }
    bool operator!=(const TerminalState& other) const noexcept { return !(*this == other); }
};

// Identity + effective configuration of a concrete RuleSet instance.
struct RuleInfo {
    std::string rule_id;
    std::uint32_t rule_version = 0;
    std::uint32_t config_schema_version = kRuleConfigSchemaVersion;
    RuleConfig config;
    std::string config_hash;
    std::string config_hash_alg = kConfigHashAlgorithm;
    std::uint32_t hash_version = kHashVersion;
    std::uint32_t api_version = kCoreApiVersion;

    bool operator==(const RuleInfo& other) const {
        return rule_id == other.rule_id && rule_version == other.rule_version &&
               config_schema_version == other.config_schema_version && config == other.config &&
               config_hash == other.config_hash && config_hash_alg == other.config_hash_alg &&
               hash_version == other.hash_version && api_version == other.api_version;
    }
    bool operator!=(const RuleInfo& other) const { return !(*this == other); }
};

// The single source of truth for legal moves, turn order, terminal state and
// position hash. Implementations are immutable after construction and
// thread-safe for concurrent reads.
//
// Position is a compact value type without history; undo is provided by Game
// (history stack of Positions) so Position copies stay small.
class RuleSet {
public:
    virtual ~RuleSet() = default;

    virtual RuleInfo info() const = 0;
    virtual BoardGeometry geometry() const = 0;
    virtual Position initial_position() const = 0;

    // Returns all legal moves in ascending action-index order; empty when the
    // position is terminal.
    virtual Result<std::vector<Move>, RuleError> legal_moves(const Position& position) const = 0;
    virtual Result<bool, RuleError> is_legal(const Position& position, Move move) const = 0;
    // Rejects terminal positions with game_over, occupied/out-of-range moves
    // with illegal_move and mismatched positions with invalid_position.
    virtual Result<Position, RuleError> apply(const Position& position, Move move) const = 0;
    virtual TerminalState terminal(const Position& position) const = 0;
    virtual std::uint64_t position_hash(const Position& position) const = 0;
};

// Helper used by built-in and plugin RuleSets to build a consistent RuleInfo.
inline RuleInfo make_rule_info(std::string rule_id, std::uint32_t rule_version,
                               const RuleConfig& effective_config) {
    RuleInfo info;
    info.rule_id = std::move(rule_id);
    info.rule_version = rule_version;
    info.config_schema_version = effective_config.schema_version;
    info.config = effective_config;
    info.config_hash = effective_config.config_hash();
    info.config_hash_alg = kConfigHashAlgorithm;
    info.hash_version = kHashVersion;
    info.api_version = kCoreApiVersion;
    return info;
}

}  // namespace five::core
