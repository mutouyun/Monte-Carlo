#pragma once

// Generic RulePlugin/RuleSet contract suite shared by the built-in plugin and
// the registered mock plugin. It only uses the public RulePlugin/RuleSet API.

#include <cstdint>
#include <string>
#include <vector>

#include "five/core/game.hpp"
#include "five/core/position.hpp"
#include "five/core/rule_plugin.hpp"
#include "five/core/ruleset.hpp"
#include "support/test_harness.hpp"
#include "support/test_util.hpp"

namespace five_test {

using namespace five::core;
using five::Result;

inline std::vector<std::uint32_t> contract_full_board_moves() {
    std::vector<std::uint32_t> blacks;
    std::vector<std::uint32_t> whites;
    for (std::uint32_t y = 0; y < 15; ++y) {
        for (std::uint32_t x = 0; x < 15; ++x) {
            if ((x + 2 * y) % 4 < 2) blacks.push_back(idx(x, y));
            else whites.push_back(idx(x, y));
        }
    }
    std::vector<std::uint32_t> moves;
    for (std::size_t i = 0; i < whites.size(); ++i) {
        moves.push_back(blacks[i]);
        moves.push_back(whites[i]);
    }
    moves.push_back(blacks.back());
    return moves;
}

inline void run_rule_contract_suite(const RulePlugin& plugin, const char* label, bool expect_overline_six_win) {
    const std::string tag = std::string(label) + " contract: ";
    std::printf("== %s plugin contract ==\n", label);
    RulePluginInfo plugin_info;
    bool info_ok = true;
    try {
        plugin_info = plugin.info();
    } catch (...) {
        info_ok = false;
    }
    check(info_ok && !plugin_info.rule_id.empty() && plugin_info.rule_version >= 1,
          tag + "metadata has non-empty rule_id and rule_version >= 1");
    if (!info_ok) return;

    RuleConfig requested;
    requested.overline_win = expect_overline_six_win;
    auto validated = plugin.validate_config(requested);
    check(validated.is_ok(), tag + "validate_config accepts the contract config");
    if (validated.is_err()) return;
    const RuleConfig effective = validated.value();
    auto rules_result = plugin.create(effective);
    check(rules_result.is_ok(), tag + "factory creates a RuleSet");
    if (rules_result.is_err()) return;
    const RuleSet& rules = *rules_result.value();
    const RuleInfo info = rules.info();
    check(info.rule_id == plugin_info.rule_id && info.rule_version == plugin_info.rule_version,
          tag + "RuleInfo.rule_id/rule_version match plugin metadata");
    check(info.config == effective && info.config_hash == effective.config_hash() &&
              info.config_hash_alg == "cjson-v1+sha256" && info.hash_version == five::kHashVersion &&
              info.api_version == five::kCoreApiVersion && info.config_schema_version == 1,
          tag + "RuleInfo carries effective config, config_hash and versions");
    check(plugin_info.capabilities.min_board_size <= effective.board_size &&
              effective.board_size <= plugin_info.capabilities.max_board_size &&
              plugin_info.capabilities.min_win_length <= effective.win_length &&
              effective.win_length <= plugin_info.capabilities.max_win_length,
          tag + "effective config within declared capabilities");

    const BoardGeometry geometry = rules.geometry();
    check(geometry.board_size() == effective.board_size, tag + "RuleSet geometry follows config");
    const Position initial = rules.initial_position();
    check(initial == Position::initial(geometry) && initial.move_count() == 0 &&
              initial.side_to_move() == Player::Black,
          tag + "initial position empty, Black to move");
    auto legal0 = rules.legal_moves(initial);
    check(legal0.is_ok() && legal0.value().size() == geometry.action_space_size(),
          tag + "empty board exposes action_space_size legal moves");
    if (legal0.is_ok()) {
        bool ascending = true;
        for (std::size_t i = 0; i < legal0.value().size(); ++i) {
            ascending = ascending && legal0.value()[i].index == static_cast<std::uint32_t>(i);
        }
        check(ascending, tag + "legal_moves ascending action index order");
    }
    const Move center = mv(7, 7, geometry.board_size());
    check(rules.is_legal(initial, center).is_ok() && rules.is_legal(initial, center).value(),
          tag + "is_legal(center) == true");
    auto applied = rules.apply(initial, center);
    check(applied.is_ok(), tag + "apply(center) succeeds");
    if (applied.is_ok()) {
        const Position& p = applied.value();
        check(p.move_count() == 1 && p.side_to_move() == Player::White &&
                  p.last_move().has_value() && *p.last_move() == center &&
                  p.stone_at(center.index) == Stone::Black,
              tag + "apply updates board/turn/last_move/move_count");
        auto dup = rules.apply(p, center);
        check(dup.is_err() && dup.error().code == rule_error_code::kIllegalMove,
              tag + "duplicate move rejected with illegal_move");
        auto out_of_range = rules.apply(p, Move{geometry.action_space_size()});
        check(out_of_range.is_err() && out_of_range.error().code == rule_error_code::kIllegalMove,
              tag + "out-of-range move rejected with illegal_move");
        auto round = Position::from_json(p.to_json());
        check(round.is_ok() && round.value() == p && round.value().position_hash() == p.position_hash(),
              tag + "Position JSON round-trip");
        // undo via Game restores exact Position/hash
        Game game(rules);
        const Position before = game.position();
        check(game.play(center).is_ok(), tag + "Game::play(center)");
        const Position after = game.position();
        auto undone = game.undo();
        check(undone.is_ok() && undone.value() == before &&
                  undone.value().position_hash() == before.position_hash(),
              tag + "Game::undo restores Position/hash exactly");
        auto redone = game.play(center);
        check(redone.is_ok() && redone.value() == after &&
                  redone.value().position_hash() == after.position_hash(),
              tag + "Game replay after undo reproduces Position/hash");
    }

    // Exact five horizontal for Black: row 7 x=1..5; White dummies row 14 x=0..3.
    {
        Position p = rules.initial_position();
        bool good = true;
        bool premature = false;
        const std::uint32_t seq[] = {idx(1, 7), idx(0, 14), idx(2, 7), idx(1, 14), idx(3, 7),
                                     idx(2, 14), idx(4, 7), idx(3, 14), idx(5, 7)};
        for (std::size_t i = 0; i < sizeof(seq) / sizeof(seq[0]); ++i) {
            auto next = rules.apply(p, Move{seq[i]});
            if (next.is_err()) {
                good = false;
                break;
            }
            p = next.value();
            if (i + 1 < sizeof(seq) / sizeof(seq[0]) && rules.terminal(p).is_terminal()) premature = true;
        }
        const TerminalState t = rules.terminal(p);
        check(good && !premature, tag + "exact-five sequence accepted, no premature terminal");
        check(t.status == GameStatus::Win && t.winner.has_value() && *t.winner == Player::Black &&
                  t.reason == TerminalReason::Five,
              tag + "exact five is Win/Black/Five");
        auto legal = rules.legal_moves(p);
        check(legal.is_ok() && legal.value().empty(), tag + "terminal position has no legal moves");
        auto post = rules.apply(p, Move{0});
        check(post.is_err() && post.error().code == rule_error_code::kGameOver,
              tag + "apply after terminal -> game_over");
        check(rules.is_legal(p, Move{0}).is_ok() && !rules.is_legal(p, Move{0}).value(),
              tag + "is_legal == false on terminal position");
    }

    // One-move overline (6 in a row): expectation follows the configured overline_win.
    {
        Position p = rules.initial_position();
        bool good = true;
        // Spread White dummies over row 14 (columns 0,4,8,12,2).
        const std::uint32_t seq[] = {idx(4, 7), idx(0, 14), idx(5, 7), idx(4, 14), idx(6, 7),
                                     idx(8, 14), idx(8, 7), idx(12, 14), idx(9, 7), idx(2, 14), idx(7, 7)};
        for (const std::uint32_t index : seq) {
            auto next = rules.apply(p, Move{index});
            if (next.is_err()) {
                good = false;
                break;
            }
            p = next.value();
        }
        const TerminalState t = rules.terminal(p);
        check(good, tag + "overline fixture moves accepted");
        if (expect_overline_six_win) {
            check(t.status == GameStatus::Win && t.winner.has_value() && *t.winner == Player::Black &&
                      t.reason == TerminalReason::Five,
                  tag + "overline_win=true: six in a row is a win");
        } else {
            check(t.status == GameStatus::Ongoing, tag + "overline_win=false: six in a row is not a win");
        }
    }

    // Full-board draw (freestyle draw mode full_board).
    {
        Position p = rules.initial_position();
        bool good = true;
        bool premature = false;
        const std::vector<std::uint32_t> seq = contract_full_board_moves();
        for (std::size_t i = 0; i < seq.size(); ++i) {
            auto next = rules.apply(p, Move{seq[i]});
            if (next.is_err()) {
                good = false;
                break;
            }
            p = next.value();
            if (i + 1 < seq.size() && rules.terminal(p).is_terminal()) premature = true;
        }
        const TerminalState t = rules.terminal(p);
        check(good && !premature, tag + "225-move draw fixture accepted, no premature terminal");
        check(p.move_count() == 225 && t.status == GameStatus::Draw && !t.winner.has_value() &&
                  t.reason == TerminalReason::DrawFullBoard,
              tag + "full board without five -> Draw/DrawFullBoard");
        auto post = rules.apply(p, Move{0});
        check(post.is_err() && post.error().code == rule_error_code::kGameOver,
              tag + "apply after draw -> game_over");
    }
}

}  // namespace five_test
