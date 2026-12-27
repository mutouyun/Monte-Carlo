#include "five/core/game.hpp"

#include <utility>

namespace five::core {

Game::Game(const RuleSet& rules) : rules_(&rules), current_(rules.initial_position()) {}

Result<Position, RuleError> Game::play(Move move) {
    auto next = rules_->apply(current_, move);
    if (next.is_err()) return Result<Position, RuleError>::err(next.error());
    history_.push_back(current_);
    moves_.push_back(move);
    current_ = next.value();
    return Result<Position, RuleError>::ok(current_);
}

Result<Position, RuleError> Game::undo() {
    if (moves_.empty()) {
        return Result<Position, RuleError>::err(
            make_rule_error(rule_error_code::kInvalidRequest, "nothing to undo"));
    }
    current_ = history_.back();
    history_.pop_back();
    moves_.pop_back();
    return Result<Position, RuleError>::ok(current_);
}

}  // namespace five::core
