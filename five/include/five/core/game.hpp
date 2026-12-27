#pragma once

#include <cstdint>
#include <vector>

#include "five/core/position.hpp"
#include "five/core/result.hpp"
#include "five/core/rule_error.hpp"
#include "five/core/ruleset.hpp"

namespace five::core {

// Thin game/history holder over an immutable RuleSet. Position stays a compact
// value type; undo restores the exact previous Position (including hash).
// The RuleSet must outlive the Game.
class Game {
public:
    explicit Game(const RuleSet& rules);

    const RuleSet& rules() const noexcept { return *rules_; }
    const Position& position() const noexcept { return current_; }
    const std::vector<Move>& moves() const noexcept { return moves_; }
    TerminalState terminal() const { return rules_->terminal(current_); }
    bool finished() const { return terminal().is_terminal(); }
    bool can_undo() const noexcept { return !moves_.empty(); }

    // On error the game state is unchanged.
    Result<Position, RuleError> play(Move move);
    // Pops the last move and restores the previous Position exactly.
    Result<Position, RuleError> undo();

private:
    const RuleSet* rules_ = nullptr;
    Position current_;
    std::vector<Position> history_;
    std::vector<Move> moves_;
};

}  // namespace five::core
