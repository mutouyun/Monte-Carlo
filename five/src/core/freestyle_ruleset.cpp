#include <algorithm>
#include <memory>
#include <string>
#include <vector>

#include "core/builtin_rules.hpp"
#include "five/core/position.hpp"
#include "five/core/result.hpp"
#include "five/core/rule_config.hpp"
#include "five/core/rule_error.hpp"
#include "five/core/ruleset.hpp"
#include "five/version.hpp"

namespace five::core {
namespace {

constexpr const char* kRuleId = "freestyle-gomoku";
constexpr std::uint32_t kRuleVersion = 1;

// Default freestyle gomoku v1 (decision record 4):
//   15x15, Black first, exactly five in a row wins, overline does not win
//   (overline_win=false; configurable for other plugins/configs), full-board
//   draw, no forbidden moves, no opening rules. four_terminal is legacy-only
//   and rejected when true.
class FreestyleGomokuRuleSet final : public RuleSet {
public:
    explicit FreestyleGomokuRuleSet(const RuleConfig& config)
        : info_(make_rule_info(kRuleId, kRuleVersion, config)),
          geometry_(config.board_size) {}

    RuleInfo info() const override { return info_; }
    BoardGeometry geometry() const override { return geometry_; }
    Position initial_position() const override { return Position::initial(geometry_); }

    Result<std::vector<Move>, RuleError> legal_moves(const Position& position) const override {
        auto valid = check_position(position);
        if (valid.is_err()) return Result<std::vector<Move>, RuleError>::err(valid.error());
        std::vector<Move> moves;
        if (terminal(position).is_terminal()) return Result<std::vector<Move>, RuleError>::ok(moves);
        const std::uint32_t cells = geometry_.action_space_size();
        moves.reserve(cells - position.move_count());
        for (std::uint32_t i = 0; i < cells; ++i) {
            if (position.stone_at(i) == Stone::Empty) moves.emplace_back(i);
        }
        return Result<std::vector<Move>, RuleError>::ok(std::move(moves));
    }

    Result<bool, RuleError> is_legal(const Position& position, Move move) const override {
        auto valid = check_position(position);
        if (valid.is_err()) return Result<bool, RuleError>::err(valid.error());
        if (!move.valid_for(geometry_)) return Result<bool, RuleError>::ok(false);
        if (position.stone_at(move.index) != Stone::Empty) return Result<bool, RuleError>::ok(false);
        if (terminal(position).is_terminal()) return Result<bool, RuleError>::ok(false);
        return Result<bool, RuleError>::ok(true);
    }

    Result<Position, RuleError> apply(const Position& position, Move move) const override {
        auto valid = check_position(position);
        if (valid.is_err()) return Result<Position, RuleError>::err(valid.error());
        if (terminal(position).is_terminal()) {
            return Result<Position, RuleError>::err(
                make_rule_error(rule_error_code::kGameOver, "cannot apply a move after the game ended"));
        }
        if (!move.valid() || !geometry_.in_bounds(move.index)) {
            return Result<Position, RuleError>::err(
                make_rule_error(rule_error_code::kIllegalMove, "move index out of range"));
        }
        if (position.stone_at(move.index) != Stone::Empty) {
            return Result<Position, RuleError>::err(
                make_rule_error(rule_error_code::kIllegalMove, "cell is already occupied"));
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
                    // Only scan from the start of a contiguous run.
                    const int px = static_cast<int>(x) - dx[d];
                    const int py = static_cast<int>(y) - dy[d];
                    if (px >= 0 && py >= 0 && px < static_cast<int>(n) && py < static_cast<int>(n) &&
                        position.stone_at_xy(static_cast<std::uint32_t>(px), static_cast<std::uint32_t>(py)) == stone) {
                        continue;
                    }
                    std::uint32_t length = 0;
                    int cx = static_cast<int>(x);
                    int cy = static_cast<int>(y);
                    while (cx >= 0 && cy >= 0 && cx < static_cast<int>(n) && cy < static_cast<int>(n) &&
                           position.stone_at_xy(static_cast<std::uint32_t>(cx), static_cast<std::uint32_t>(cy)) == stone) {
                        ++length;
                        cx += dx[d];
                        cy += dy[d];
                    }
                    const bool wins = overline_win ? (length >= win_length) : (length == win_length);
                    if (wins) {
                        if (stone == Stone::Black) black_win = true;
                        else white_win = true;
                    }
                }
            }
        }
        if (black_win || white_win) {
            Player winner = Player::Black;
            if (black_win && !white_win) {
                winner = Player::Black;
            } else if (white_win && !black_win) {
                winner = Player::White;
            } else if (const auto last = position.last_move()) {
                const Stone last_stone = position.stone_at(last->index);
                winner = last_stone == Stone::Black ? Player::Black : Player::White;
            }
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

    std::vector<Move> winning_line(const Position& position) const override {
        std::vector<Move> result;
        if (position.geometry() != geometry_) return result;
        const std::uint32_t n = geometry_.board_size();
        const std::uint32_t win_length = info_.config.win_length;
        const bool overline_win = info_.config.overline_win;
        static const int dx[4] = {1, 0, 1, 1};
        static const int dy[4] = {0, 1, 1, -1};
        for (std::uint32_t y = 0; y < n; ++y) {
            for (std::uint32_t x = 0; x < n; ++x) {
                const Stone stone = position.stone_at_xy(x, y);
                if (stone == Stone::Empty) continue;
                for (int d = 0; d < 4; ++d) {
                    const int px = static_cast<int>(x) - dx[d];
                    const int py = static_cast<int>(y) - dy[d];
                    if (px >= 0 && py >= 0 && px < static_cast<int>(n) && py < static_cast<int>(n) &&
                        position.stone_at_xy(static_cast<std::uint32_t>(px), static_cast<std::uint32_t>(py)) == stone) {
                        continue;
                    }
                    std::vector<Move> run;
                    int cx = static_cast<int>(x);
                    int cy = static_cast<int>(y);
                    while (cx >= 0 && cy >= 0 && cx < static_cast<int>(n) && cy < static_cast<int>(n) &&
                           position.stone_at_xy(static_cast<std::uint32_t>(cx), static_cast<std::uint32_t>(cy)) == stone) {
                        run.emplace_back(geometry_.index(static_cast<std::uint32_t>(cx), static_cast<std::uint32_t>(cy)));
                        cx += dx[d];
                        cy += dy[d];
                    }
                    const bool wins = overline_win ? (run.size() >= win_length) : (run.size() == win_length);
                    if (wins) return run;
                }
            }
        }
        return result;
    }

    // Fast rule-layer immediate-win detector used by tactical rollouts.
    // Scans every empty cell and the four line directions through it; the
    // win_length/overline_win semantics are exactly those of terminal().
    std::vector<Move> winning_moves(const Position& position, Player player) const override {
        std::vector<Move> result;
        if (position.geometry() != geometry_) return result;
        if (terminal(position).is_terminal()) return result;
        const std::uint32_t n = geometry_.board_size();
        const std::uint32_t win_length = info_.config.win_length;
        const bool overline_win = info_.config.overline_win;
        const Stone stone = to_stone(player);
        static const int dx[4] = {1, 0, 1, 1};
        static const int dy[4] = {0, 1, 1, -1};
        for (std::uint32_t y = 0; y < n; ++y) {
            for (std::uint32_t x = 0; x < n; ++x) {
                if (position.stone_at_xy(x, y) != Stone::Empty) continue;
                bool wins = false;
                for (int d = 0; d < 4 && !wins; ++d) {
                    std::uint32_t left = 0;
                    int cx = static_cast<int>(x) - dx[d];
                    int cy = static_cast<int>(y) - dy[d];
                    while (cx >= 0 && cy >= 0 && cx < static_cast<int>(n) && cy < static_cast<int>(n) &&
                           position.stone_at_xy(static_cast<std::uint32_t>(cx), static_cast<std::uint32_t>(cy)) == stone) {
                        ++left;
                        cx -= dx[d];
                        cy -= dy[d];
                    }
                    std::uint32_t right = 0;
                    cx = static_cast<int>(x) + dx[d];
                    cy = static_cast<int>(y) + dy[d];
                    while (cx >= 0 && cy >= 0 && cx < static_cast<int>(n) && cy < static_cast<int>(n) &&
                           position.stone_at_xy(static_cast<std::uint32_t>(cx), static_cast<std::uint32_t>(cy)) == stone) {
                        ++right;
                        cx += dx[d];
                        cy += dy[d];
                    }
                    const std::uint32_t total = left + 1 + right;
                    if (overline_win ? (total >= win_length) : (total == win_length)) wins = true;
                }
                if (wins) result.emplace_back(geometry_.index(x, y));
            }
        }
        return result;
    }

private:
    Result<bool, RuleError> check_position(const Position& position) const {
        if (position.geometry() != geometry_) {
            return Result<bool, RuleError>::err(
                make_rule_error(rule_error_code::kInvalidPosition, "position geometry does not match rule geometry"));
        }
        return Result<bool, RuleError>::ok(true);
    }

    RuleInfo info_;
    BoardGeometry geometry_;
};

class FreestyleGomokuPlugin final : public RulePlugin {
public:
    RulePluginInfo info() const override {
        RulePluginInfo plugin;
        plugin.rule_id = kRuleId;
        plugin.rule_version = kRuleVersion;
        plugin.config_schema_version = kRuleConfigSchemaVersion;
        plugin.api_version = kCoreApiVersion;
        plugin.display_name = "Freestyle Gomoku";
        plugin.description =
            "15x15, Black first, exactly five in a row wins (overline_win configurable), "
            "full-board draw, no forbidden moves, no opening rules.";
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
        plugin.default_config_hash = plugin.default_config.config_hash();
        return plugin;
    }

    Result<RuleConfig, RuleError> validate_config(const RuleConfig& requested) const override {
        RuleConfig config = requested;
        if (config.schema_version != kRuleConfigSchemaVersion) {
            return err(rule_error_code::kInvalidConfigValue,
                       "unsupported RuleConfig schema_version " + std::to_string(config.schema_version),
                       "schema_version");
        }
        if (config.four_terminal) {
            return err(rule_error_code::kUnsupportedRuleFeature,
                       "four_terminal is legacy-only and not supported by freestyle-gomoku v1",
                       "four_terminal");
        }
        if (config.board_size != 15) {
            return err(rule_error_code::kInvalidConfigValue,
                       "freestyle-gomoku v1 supports board_size=15 only (got " +
                           std::to_string(config.board_size) + ")",
                       "board_size");
        }
        if (config.win_length != 5) {
            return err(rule_error_code::kInvalidConfigValue,
                       "freestyle-gomoku v1 supports win_length=5 only (got " +
                           std::to_string(config.win_length) + ")",
                       "win_length");
        }
        if (config.first_player != "black") {
            return err(rule_error_code::kInvalidConfigValue,
                       "freestyle-gomoku v1 supports first_player=\"black\" only", "first_player");
        }
        if (config.draw != "full_board") {
            return err(rule_error_code::kInvalidConfigValue,
                       "freestyle-gomoku v1 supports draw=\"full_board\" only", "draw");
        }
        if (config.forbidden != "none") {
            return err(rule_error_code::kInvalidConfigValue,
                       "freestyle-gomoku v1 supports forbidden=\"none\" only", "forbidden");
        }
        if (config.opening != "none") {
            return err(rule_error_code::kInvalidConfigValue,
                       "freestyle-gomoku v1 supports opening=\"none\" only", "opening");
        }
        return Result<RuleConfig, RuleError>::ok(config);
    }

    Result<std::unique_ptr<RuleSet>, RuleError> create(const RuleConfig& effective) const override {
        auto validated = validate_config(effective);
        if (validated.is_err()) return Result<std::unique_ptr<RuleSet>, RuleError>::err(validated.error());
        std::unique_ptr<RuleSet> rules(new FreestyleGomokuRuleSet(validated.value()));
        return Result<std::unique_ptr<RuleSet>, RuleError>::ok(std::move(rules));
    }

private:
    static Result<RuleConfig, RuleError> err(const char* code, std::string message, const char* field) {
        return Result<RuleConfig, RuleError>::err(make_rule_error(code, std::move(message), field));
    }
};

}  // namespace

namespace detail {

std::shared_ptr<RulePlugin> make_freestyle_gomoku_plugin() {
    return std::make_shared<FreestyleGomokuPlugin>();
}

}  // namespace detail

void register_builtin_rules(RuleRegistry& registry) {
    std::string error;
    if (!registry.register_plugin(detail::make_freestyle_gomoku_plugin(), &error)) {
        // Re-registration of the builtin (e.g. explicit call after builtin()) is harmless.
    }
}

}  // namespace five::core
