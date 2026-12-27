#pragma once

// Test-only RulePlugin ("mock-gomoku" v7) used to prove that a plugin which is
// merely registered through RuleRegistry passes the SAME rule contract suite as
// the built-in freestyle-gomoku plugin. It is an independent implementation
// (not a wrapper around the builtin RuleSet) and defaults to overline_win=true
// so config-driven behavior differences are observable.

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "five/core/position.hpp"
#include "five/core/result.hpp"
#include "five/core/rule_config.hpp"
#include "five/core/rule_error.hpp"
#include "five/core/rule_plugin.hpp"
#include "five/core/ruleset.hpp"
#include "five/version.hpp"

namespace five_test {

using namespace five::core;
using five::Result;

class MockGomokuRuleSet final : public RuleSet {
public:
    explicit MockGomokuRuleSet(const RuleConfig& config)
        : info_(make_rule_info("mock-gomoku", 7, config)), geometry_(config.board_size) {}

    RuleInfo info() const override { return info_; }
    BoardGeometry geometry() const override { return geometry_; }
    Position initial_position() const override { return Position::initial(geometry_); }

    Result<std::vector<Move>, RuleError> legal_moves(const Position& position) const override {
        if (position.geometry() != geometry_) {
            return Result<std::vector<Move>, RuleError>::err(make_rule_error(
                rule_error_code::kInvalidPosition, "mock-gomoku: position geometry mismatch"));
        }
        std::vector<Move> moves;
        if (terminal(position).is_terminal()) return Result<std::vector<Move>, RuleError>::ok(moves);
        for (std::uint32_t i = 0; i < geometry_.action_space_size(); ++i) {
            if (position.stone_at(i) == Stone::Empty) moves.emplace_back(i);
        }
        return Result<std::vector<Move>, RuleError>::ok(std::move(moves));
    }

    Result<bool, RuleError> is_legal(const Position& position, Move move) const override {
        if (position.geometry() != geometry_) {
            return Result<bool, RuleError>::err(make_rule_error(
                rule_error_code::kInvalidPosition, "mock-gomoku: position geometry mismatch"));
        }
        if (!move.valid_for(geometry_) || position.stone_at(move.index) != Stone::Empty) {
            return Result<bool, RuleError>::ok(false);
        }
        return Result<bool, RuleError>::ok(!terminal(position).is_terminal());
    }

    Result<Position, RuleError> apply(const Position& position, Move move) const override {
        if (position.geometry() != geometry_) {
            return Result<Position, RuleError>::err(make_rule_error(
                rule_error_code::kInvalidPosition, "mock-gomoku: position geometry mismatch"));
        }
        if (terminal(position).is_terminal()) {
            return Result<Position, RuleError>::err(
                make_rule_error(rule_error_code::kGameOver, "mock-gomoku: game over"));
        }
        if (!move.valid_for(geometry_) || position.stone_at(move.index) != Stone::Empty) {
            return Result<Position, RuleError>::err(
                make_rule_error(rule_error_code::kIllegalMove, "mock-gomoku: illegal move"));
        }
        return position.apply_raw(move);
    }

    TerminalState terminal(const Position& position) const override {
        if (position.geometry() != geometry_) return TerminalState{};
        const std::uint32_t n = geometry_.board_size();
        const std::uint32_t win_length = info_.config.win_length;
        const bool overline_win = info_.config.overline_win;
        bool black_win = false;
        bool white_win = false;
        static const int dx[4] = {1, 0, 1, 1};
        static const int dy[4] = {0, 1, 1, -1};
        for (std::uint32_t y = 0; y < n; ++y) {
            for (std::uint32_t x = 0; x < n; ++x) {
                const Stone stone = position.stone_at_xy(x, y);
                if (stone == Stone::Empty) continue;
                for (int d = 0; d < 4; ++d) {
                    // Skip cells that are not the start of a contiguous run.
                    bool has_preceding = false;
                    {
                        const std::int32_t px = static_cast<std::int32_t>(x) - dx[d];
                        const std::int32_t py = static_cast<std::int32_t>(y) - dy[d];
                        if (px >= 0 && py >= 0 && px < static_cast<std::int32_t>(n) &&
                            py < static_cast<std::int32_t>(n) &&
                            position.stone_at_xy(static_cast<std::uint32_t>(px),
                                                 static_cast<std::uint32_t>(py)) == stone) {
                            has_preceding = true;
                        }
                    }
                    if (has_preceding) continue;
                    std::uint32_t run = 0;
                    for (std::int32_t cx = static_cast<std::int32_t>(x), cy = static_cast<std::int32_t>(y);
                         cx >= 0 && cy >= 0 && cx < static_cast<std::int32_t>(n) &&
                         cy < static_cast<std::int32_t>(n) &&
                         position.stone_at_xy(static_cast<std::uint32_t>(cx), static_cast<std::uint32_t>(cy)) == stone;
                         cx += dx[d], cy += dy[d]) {
                        ++run;
                    }
                    const bool wins = overline_win ? (run >= win_length) : (run == win_length);
                    if (wins) {
                        if (stone == Stone::Black) black_win = true;
                        else white_win = true;
                    }
                }
            }
        }
        if (black_win || white_win) {
            Player winner = black_win && !white_win ? Player::Black : (white_win && !black_win ? Player::White : Player::Black);
            return TerminalState{GameStatus::Win, winner, TerminalReason::Five};
        }
        if (position.move_count() == geometry_.action_space_size()) {
            return TerminalState{GameStatus::Draw, std::nullopt, TerminalReason::DrawFullBoard};
        }
        return TerminalState{};
    }

    std::uint64_t position_hash(const Position& position) const override {
        return position.position_hash();
    }

private:
    RuleInfo info_;
    BoardGeometry geometry_;
};

class MockGomokuPlugin final : public RulePlugin {
public:
    RulePluginInfo info() const override {
        RulePluginInfo plugin;
        plugin.rule_id = "mock-gomoku";
        plugin.rule_version = 7;
        plugin.config_schema_version = 1;
        plugin.api_version = five::kCoreApiVersion;
        plugin.display_name = "Mock Gomoku (contract-test plugin)";
        plugin.description = "Test-only RulePlugin registered by users/tests; defaults to overline_win=true.";
        plugin.capabilities.min_board_size = 15;
        plugin.capabilities.max_board_size = 15;
        plugin.capabilities.min_win_length = 5;
        plugin.capabilities.max_win_length = 5;
        plugin.capabilities.draw_modes = {"full_board"};
        plugin.capabilities.first_players = {"black"};
        plugin.capabilities.forbidden_modes = {"none"};
        plugin.capabilities.openings = {"none"};
        plugin.capabilities.configurable_overline_win = true;
        plugin.capabilities.has_forbidden = false;
        plugin.capabilities.has_opening = false;
        plugin.capabilities.supports_draw = true;
        plugin.capabilities.symmetry_group = "D4";
        plugin.capabilities.action_kind = "place_stone";
        plugin.default_config = RuleConfig{};
        plugin.default_config.overline_win = true;
        plugin.default_config_hash = plugin.default_config.config_hash();
        return plugin;
    }

    Result<RuleConfig, RuleError> validate_config(const RuleConfig& requested) const override {
        RuleConfig config = requested;
        auto bad = [](const char* field, const std::string& message) {
            return Result<RuleConfig, RuleError>::err(
                make_rule_error(rule_error_code::kInvalidConfigValue, message, field));
        };
        if (config.schema_version != five::kRuleConfigSchemaVersion) return bad("schema_version", "mock: schema");
        if (config.four_terminal) {
            return Result<RuleConfig, RuleError>::err(make_rule_error(
                rule_error_code::kUnsupportedRuleFeature, "mock: four_terminal legacy-only", "four_terminal"));
        }
        if (config.board_size != 15) return bad("board_size", "mock: board_size must be 15");
        if (config.win_length != 5) return bad("win_length", "mock: win_length must be 5");
        if (config.first_player != "black") return bad("first_player", "mock: first_player must be black");
        if (config.draw != "full_board") return bad("draw", "mock: draw must be full_board");
        if (config.forbidden != "none") return bad("forbidden", "mock: forbidden must be none");
        if (config.opening != "none") return bad("opening", "mock: opening must be none");
        return Result<RuleConfig, RuleError>::ok(config);
    }

    Result<std::unique_ptr<RuleSet>, RuleError> create(const RuleConfig& effective) const override {
        auto validated = validate_config(effective);
        if (validated.is_err()) return Result<std::unique_ptr<RuleSet>, RuleError>::err(validated.error());
        std::unique_ptr<RuleSet> rules(new MockGomokuRuleSet(validated.value()));
        return Result<std::unique_ptr<RuleSet>, RuleError>::ok(std::move(rules));
    }
};

}  // namespace five_test
