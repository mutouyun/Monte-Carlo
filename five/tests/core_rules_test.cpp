// P1 five_core geometry / Position / hash / freestyle rule unit tests (ctest: rules.units).
#include <cstdint>
#include <string>
#include <vector>

#include "five/core/game.hpp"
#include "five/core/geometry.hpp"
#include "five/core/position.hpp"
#include "five/core/rule_plugin.hpp"
#include "five/core/ruleset.hpp"
#include "support/test_harness.hpp"
#include "support/test_util.hpp"

using namespace five::core;
using five::Result;
using five_test::check;
using five_test::idx;
using five_test::mv;
using five_test::play;

namespace {

RuleConfig overline_config() {
    RuleConfig config;
    config.overline_win = true;
    return config;
}

void test_geometry() {
    std::printf("== BoardGeometry ==\n");
    BoardGeometry standard;
    check(standard.valid() && standard.board_size() == 15 && standard.action_space_size() == 225,
          "default BoardGeometry is 15x15 / action space 225");
    check(BoardGeometry(5).valid() && BoardGeometry(19).valid(), "BoardGeometry supports 5..19");
    check(!BoardGeometry(4).valid() && !BoardGeometry(20).valid(), "BoardGeometry rejects <5 / >19");
    bool roundtrip = true;
    for (std::uint32_t index = 0; index < standard.action_space_size(); ++index) {
        const auto x = standard.x_of(index);
        const auto y = standard.y_of(index);
        if (standard.index(x, y) != index || !standard.in_bounds(index) ||
            !standard.in_bounds_xy(x, y)) {
            roundtrip = false;
        }
    }
    check(roundtrip, "index <-> (x,y) round-trip for all 225 cells (idx = y*15 + x)");
    check(standard.index(7, 7) == 112 && standard.x_of(112) == 7 && standard.y_of(112) == 7,
          "center (7,7) maps to action index 112");
    check(!standard.in_bounds(225) && !standard.in_bounds_xy(15, 0), "bounds checks");
    check(mv(7, 7).index == 112 && Move::from_xy(7, 7, standard) == Move{112},
          "Move::from_xy / x() / y() lossless conversion");
    check(!Move{}.valid() && Move{225}.valid_for(standard) == false, "invalid / out-of-range Move");
}

void test_position() {
    std::printf("== Position value type / hash / JSON ==\n");
    Position initial = Position::initial(BoardGeometry{});
    check(initial.geometry().board_size() == 15 && initial.side_to_move() == Player::Black &&
              initial.move_count() == 0 && !initial.last_move().has_value(),
          "initial Position: 15x15, Black to move, move_count=0, no last move");
    bool all_empty = true;
    for (std::uint32_t i = 0; i < 225; ++i) all_empty = all_empty && initial.stone_at(i) == Stone::Empty;
    check(all_empty, "initial board has 225 empty cells");
    check(initial.position_hash() == compute_position_hash(initial), "cached hash equals full recompute");
    check(Position{} == initial, "default Position == initial(15x15)");

    auto placed = initial.apply_raw(Move{112});
    check(placed.is_ok(), "apply_raw accepts center on empty board");
    if (placed.is_ok()) {
        const Position& p = placed.value();
        check(p.stone_at(112) == Stone::Black && p.stone_at_xy(7, 7) == Stone::Black,
              "placed stone is Black at (7,7)");
        check(p.side_to_move() == Player::White && p.move_count() == 1 && p.last_move().has_value() &&
                  *p.last_move() == Move{112},
              "apply_raw toggles side, increments move_count, records last_move");
        check(p.position_hash() != initial.position_hash() &&
                  p.position_hash() == compute_position_hash(p),
              "hash changes and incremental hash equals full recompute");
        auto duplicate = p.apply_raw(Move{112});
        check(duplicate.is_err() && duplicate.error().code == rule_error_code::kIllegalMove,
              "apply_raw rejects occupied cell (illegal_move)");
        auto out_of_range = p.apply_raw(Move{225});
        check(out_of_range.is_err() && out_of_range.error().code == rule_error_code::kIllegalMove,
              "apply_raw rejects out-of-range index");
        check(p == placed.value() && p != initial, "Position equality is value-based");
        check(p.side_to_move() == Player::White && p.last_move().has_value() == true,
              "value copy retains metadata");
        auto round = Position::from_json(p.to_json());
        check(round.is_ok() && round.value() == p && round.value().position_hash() == p.position_hash(),
              "Position JSON serialization round-trip (board, side, last_move, move_count, hash)");
        check(p.to_json().find("\"hash_version\":1") != std::string::npos &&
                  p.to_json().find("\"api_version\":1") != std::string::npos,
              "Position JSON carries api_version + hash_version");
        {
            auto tampered = p.to_json();
            const auto pos = tampered.find("\"move_count\":1");
            if (pos != std::string::npos) tampered.replace(pos, 14, "\"move_count\":2");
            auto bad = Position::from_json(tampered);
            check(bad.is_err() && bad.error().code == rule_error_code::kInvalidPosition,
                  "Position JSON with inconsistent move_count rejected");
        }
        {
            auto tampered = p.to_json();
            const auto pos = tampered.find("\"position_hash\":\"");
            if (pos != std::string::npos) {
                const char original = tampered[pos + 17];
                tampered[pos + 17] = original == '0' ? '1' : '0';
            }
            auto bad = Position::from_json(tampered);
            check(bad.is_err() && bad.error().code == rule_error_code::kInvalidPosition,
                  "Position JSON with mismatched position_hash rejected");
        }
        auto bad_json = Position::from_json("{not json");
        check(bad_json.is_err() && bad_json.error().code == rule_error_code::kInvalidPosition,
              "malformed Position JSON rejected");
    }
}

void test_freestyle_basics() {
    std::printf("== freestyle-gomoku v1 basics ==\n");
    auto rules_result = RuleRegistry::builtin().create_ruleset("freestyle-gomoku", 1, RuleConfig{});
    check(rules_result.is_ok(), "create freestyle-gomoku v1 Ruleset");
    if (rules_result.is_err()) return;
    const RuleSet& rules = *rules_result.value();
    const Position initial = rules.initial_position();
    check(initial == Position::initial(BoardGeometry{}) && rules.geometry().board_size() == 15,
          "Ruleset initial position / geometry");

    auto legal0 = rules.legal_moves(initial);
    check(legal0.is_ok() && legal0.value().size() == 225, "empty board: 225 legal moves");
    bool ascending = true;
    for (std::size_t i = 0; i < legal0.value().size(); ++i) {
        ascending = ascending && legal0.value()[i].index == static_cast<std::uint32_t>(i);
    }
    check(ascending, "legal_moves are in ascending action-index order");
    check(rules.terminal(initial).status == GameStatus::Ongoing, "empty board is Ongoing");
    check(rules.is_legal(initial, Move{112}).is_ok() && rules.is_legal(initial, Move{112}).value(),
          "is_legal(center) == true on an empty board");
    check(rules.is_legal(initial, Move{225}).is_ok() && !rules.is_legal(initial, Move{225}).value(),
          "is_legal(out of range) == false");

    auto p1 = rules.apply(initial, Move{112});
    check(p1.is_ok() && p1.value().side_to_move() == Player::White &&
              p1.value().stone_at(112) == Stone::Black,
          "apply(center) places Black, White to move");
    if (p1.is_ok()) {
        auto legal1 = rules.legal_moves(p1.value());
        check(legal1.is_ok() && legal1.value().size() == 224, "after center move: 224 legal moves");
        bool excludes = true;
        for (const Move& move : legal1.value()) excludes = excludes && move.index != 112;
        check(excludes, "occupied cell excluded from legal_moves");
        auto occupied = rules.apply(p1.value(), Move{112});
        check(occupied.is_err() && occupied.error().code == rule_error_code::kIllegalMove,
              "duplicate move rejected with illegal_move");
        auto out_of_range = rules.apply(p1.value(), Move{225});
        check(out_of_range.is_err() && out_of_range.error().code == rule_error_code::kIllegalMove,
              "out-of-range move rejected with illegal_move");
        auto invalid = rules.apply(p1.value(), Move{});
        check(invalid.is_err() && invalid.error().code == rule_error_code::kIllegalMove,
              "invalid Move rejected with illegal_move");
        check(rules.is_legal(p1.value(), Move{112}).value() == false, "is_legal(occupied) == false");
    }

    auto wrong_geometry = Position::initial(BoardGeometry(19));
    auto mismatch = rules.apply(wrong_geometry, Move{112});
    check(mismatch.is_err() && mismatch.error().code == rule_error_code::kInvalidPosition,
          "apply with mismatched position geometry -> invalid_position");
    auto mismatch_legal = rules.legal_moves(wrong_geometry);
    check(mismatch_legal.is_err() && mismatch_legal.error().code == rule_error_code::kInvalidPosition,
          "legal_moves with mismatched position geometry -> invalid_position");
}

void test_win_and_overline() {
    std::printf("== wins: exactly five / open four / overline ==\n");
    auto rules_result = RuleRegistry::builtin().create_ruleset("freestyle-gomoku", 1, RuleConfig{});
    const RuleSet& rules = *rules_result.value();
    auto overline_rules_result = RuleRegistry::builtin().create_ruleset("freestyle-gomoku", 1, overline_config());
    const RuleSet& overline_rules = *overline_rules_result.value();

    // Horizontal exact five, Black. White dummies on row 14 (x=0..3).
    // Sequence: B(1,7) W(0,14) B(2,7) W(1,14) B(3,7) W(2,14) B(4,7) W(3,14) B(5,7)
    bool ok = true;
    Position black_five = rules.initial_position();
    const std::uint32_t prefive[] = {idx(1, 7), idx(0, 14), idx(2, 7), idx(1, 14),
                                     idx(3, 7), idx(2, 14), idx(4, 7)};
    for (const std::uint32_t index : prefive) {
        auto next = rules.apply(black_five, Move{index});
        ok = ok && next.is_ok();
        if (next.is_ok()) black_five = next.value();
    }
    check(ok && !rules.terminal(black_five).is_terminal(),
          "four in a row (_xxxx_) is NOT terminal (legacy open-four bug fixed)");
    check(rules.terminal(black_five).status == GameStatus::Ongoing,
          "open four status is Ongoing");
    auto w_dummy = rules.apply(black_five, Move{idx(3, 14)});
    auto b_finish = w_dummy.is_ok() ? rules.apply(w_dummy.value(), Move{idx(5, 7)})
                                    : Result<Position, RuleError>::err(RuleError{"test", "", ""});
    check(b_finish.is_ok() && rules.terminal(b_finish.value()).status == GameStatus::Win &&
              rules.terminal(b_finish.value()).winner.has_value() &&
              *rules.terminal(b_finish.value()).winner == Player::Black &&
              rules.terminal(b_finish.value()).reason == TerminalReason::Five,
          "exact five horizontal (Black) -> Win/Black/Five");
    const Position terminal_pos = b_finish.is_ok() ? b_finish.value() : black_five;
    if (b_finish.is_ok()) {
        auto legal = rules.legal_moves(terminal_pos);
        check(legal.is_ok() && legal.value().empty(), "terminal position has no legal moves");
        auto after = rules.apply(terminal_pos, Move{0});
        check(after.is_err() && after.error().code == rule_error_code::kGameOver,
              "apply after terminal -> game_over");
        check(rules.is_legal(terminal_pos, Move{0}).is_ok() && !rules.is_legal(terminal_pos, Move{0}).value(),
              "is_legal == false on terminal position");
    }

    // White exact five: 5 black dummies row 0 + 4 white stones row 7, final white (5,7).
    {
        Position p = rules.initial_position();
        bool good = true;
        // Black dummies are spread over row 0 (columns 0,4,8,12,2) to avoid an accidental black five.
        const std::uint32_t white_seq[] = {idx(0, 0), idx(1, 7), idx(4, 0), idx(2, 7), idx(8, 0),
                                           idx(3, 7), idx(12, 0), idx(4, 7), idx(2, 0), idx(5, 7)};
        for (const std::uint32_t index : white_seq) {
            auto next = rules.apply(p, Move{index});
            good = good && next.is_ok();
            if (next.is_ok()) p = next.value();
        }
        const TerminalState t = rules.terminal(p);
        check(good && t.status == GameStatus::Win && t.winner.has_value() && *t.winner == Player::White &&
                  t.reason == TerminalReason::Five,
              "exact five horizontal (White) -> Win/White/Five");
    }

    // Vertical exact five (Black at x=7, y=0..4) with white dummies on row 14.
    {
        Position p = rules.initial_position();
        bool good = true;
        const std::uint32_t seq[] = {idx(7, 0), idx(0, 14), idx(7, 1), idx(1, 14), idx(7, 2),
                                     idx(2, 14), idx(7, 3), idx(3, 14), idx(7, 4)};
        for (const std::uint32_t index : seq) {
            auto next = rules.apply(p, Move{index});
            good = good && next.is_ok();
            if (next.is_ok()) p = next.value();
        }
        check(good && rules.terminal(p).status == GameStatus::Win &&
                  rules.terminal(p).winner.has_value() && *rules.terminal(p).winner == Player::Black,
              "exact five vertical (Black) -> Win");
    }

    // Diagonal exact five (Black (0,0),(1,1),(2,2),(3,3),(4,4)) with white dummies row 14.
    {
        Position p = rules.initial_position();
        bool good = true;
        const std::uint32_t seq[] = {idx(0, 0), idx(0, 14), idx(1, 1), idx(1, 14), idx(2, 2),
                                     idx(2, 14), idx(3, 3), idx(3, 14), idx(4, 4)};
        for (const std::uint32_t index : seq) {
            auto next = rules.apply(p, Move{index});
            good = good && next.is_ok();
            if (next.is_ok()) p = next.value();
        }
        check(good && rules.terminal(p).status == GameStatus::Win &&
                  rules.terminal(p).winner.has_value() && *rules.terminal(p).winner == Player::Black,
              "exact five diagonal (Black) -> Win");
    }

    // Overline made in one move: pre Black at x=4,5,6 and x=8,9 on row 7; final Black at x=7
    // joins them into a run of 6. Black to move needs equal counts: 5 Black + 5 White dummies.
    // Sequence: B(4,7) W(0,14) B(5,7) W(1,14) B(6,7) W(2,14) B(8,7) W(3,14) B(9,7) W(4,14) B(7,7)
    {
        Position p = rules.initial_position();
        bool good = true;
        // Spread White dummies (row 14 columns 0,4,8,12,2) so White does not form a five.
        const std::uint32_t seq[] = {idx(4, 7), idx(0, 14), idx(5, 7), idx(4, 14), idx(6, 7),
                                     idx(8, 14), idx(8, 7), idx(12, 14), idx(9, 7), idx(2, 14), idx(7, 7)};
        for (const std::uint32_t index : seq) {
            auto next = rules.apply(p, Move{index});
            good = good && next.is_ok();
            if (next.is_ok()) p = next.value();
        }
        const TerminalState t = rules.terminal(p);
        check(good && p.move_count() == 11 && p.stone_at(idx(7, 7)) == Stone::Black,
              "overline fixture built: six consecutive Black stones (x=4..9, row 7)");
        check(t.status == GameStatus::Ongoing && !t.is_terminal(),
              "overline (6 in a row) is NOT a win when overline_win=false (exactly five)");
        check(good && rules.legal_moves(p).is_ok() && !rules.legal_moves(p).value().empty(),
              "overline position still has legal moves in freestyle default");

        bool good2 = true;
        Position q = overline_rules.initial_position();
        for (const std::uint32_t index : seq) {
            auto next = overline_rules.apply(q, Move{index});
            good2 = good2 && next.is_ok();
            if (next.is_ok()) q = next.value();
        }
        const TerminalState t2 = overline_rules.terminal(q);
        check(good2 && t2.status == GameStatus::Win && t2.winner.has_value() &&
                  *t2.winner == Player::Black && t2.reason == TerminalReason::Five,
              "overline_win=true config: six in a row is a win (configurable rule parameter)");
    }
}

void test_full_board_draw() {
    std::printf("== full-board draw ==\n");
    auto rules_result = RuleRegistry::builtin().create_ruleset("freestyle-gomoku", 1, RuleConfig{});
    const RuleSet& rules = *rules_result.value();
    // color(x,y) = ((x + 2y) mod 4) < 2 -> 113 Black / 112 White, max monochrome run = 2
    // in every direction, so no five occurs at any prefix.
    std::vector<std::uint32_t> blacks;
    std::vector<std::uint32_t> whites;
    for (std::uint32_t y = 0; y < 15; ++y) {
        for (std::uint32_t x = 0; x < 15; ++x) {
            const std::uint32_t v = (x + 2 * y) % 4;
            if (v < 2) blacks.push_back(idx(x, y));
            else whites.push_back(idx(x, y));
        }
    }
    check(blacks.size() == 113 && whites.size() == 112, "draw fixture: 113 Black / 112 White cells");
    Position p = rules.initial_position();
    bool good = true;
    bool premature_terminal = false;
    std::size_t black_i = 0;
    std::size_t white_i = 0;
    std::uint32_t moves = 0;
    while (moves < 225) {
        const bool black_turn = (p.side_to_move() == Player::Black);
        const std::uint32_t index = black_turn ? blacks[black_i++] : whites[white_i++];
        auto next = rules.apply(p, Move{index});
        if (next.is_err()) {
            good = false;
            break;
        }
        p = next.value();
        ++moves;
        if (moves < 225 && rules.terminal(p).is_terminal()) premature_terminal = true;
        if (p.position_hash() != compute_position_hash(p)) good = false;
    }
    check(good, "all 225 alternating draw-fixture moves accepted; hash consistent");
    check(!premature_terminal, "no terminal state before the board is full (no five, no overline)");
    const TerminalState t = rules.terminal(p);
    check(p.move_count() == 225 && p.side_to_move() == Player::White, "board full after 225 moves");
    check(t.status == GameStatus::Draw && !t.winner.has_value() && t.reason == TerminalReason::DrawFullBoard,
          "full board without five -> Draw/DrawFullBoard (no winner)");
    auto legal = rules.legal_moves(p);
    check(legal.is_ok() && legal.value().empty(), "draw position has no legal moves");
    auto after = rules.apply(p, Move{0});
    check(after.is_err() && after.error().code == rule_error_code::kGameOver,
          "apply after draw -> game_over");
}

void test_undo_and_game() {
    std::printf("== Game history / undo / hash restore ==\n");
    auto rules_result = RuleRegistry::builtin().create_ruleset("freestyle-gomoku", 1, RuleConfig{});
    const RuleSet& rules = *rules_result.value();
    Game game(rules);
    check(game.position() == rules.initial_position() && game.moves().empty() && !game.can_undo(),
          "new Game starts at initial Position with empty history");
    auto undo_empty = game.undo();
    check(undo_empty.is_err() && undo_empty.error().code == rule_error_code::kInvalidRequest,
          "undo on empty history -> invalid_request");

    const std::uint32_t seq[] = {112, 113, 127, 128, 97, 98, 112 + 30, 112 + 31};
    std::vector<Position> snapshots;
    snapshots.push_back(game.position());
    bool good = true;
    for (const std::uint32_t index : seq) {
        auto played = game.play(Move{index});
        good = good && played.is_ok();
        snapshots.push_back(game.position());
    }
    check(good && game.moves().size() == snapshots.size() - 1, "Game::play records history");
    bool restore_ok = true;
    for (std::size_t i = snapshots.size() - 1; i > 0; --i) {
        const Position before = snapshots[i - 1];
        auto undone = game.undo();
        if (undone.is_err() || undone.value() != before ||
            undone.value().position_hash() != before.position_hash()) {
            restore_ok = false;
            break;
        }
    }
    check(restore_ok && game.position() == snapshots.front() &&
              game.position().position_hash() == snapshots.front().position_hash(),
          "undo restores every previous Position and hash exactly (all the way to initial)");
    check(!game.can_undo() && game.moves().empty(), "history empty after undoing all moves");

    // No failed move mutates the game.
    const Position before = game.position();
    auto bad = game.play(Move{225});
    check(bad.is_err() && game.position() == before && game.moves().empty(),
          "failed play leaves Game state unchanged");

    // Undo then replay on a non-empty game.
    Game g2(rules);
    for (const std::uint32_t index : {112u, 113u, 127u}) g2.play(Move{index});
    const Position at3 = g2.position();
    auto undo1 = g2.undo();
    check(undo1.is_ok() && g2.position() != at3 && g2.position().move_count() == 2,
          "single undo returns to 2 stones");
    auto redo = g2.play(Move{127});
    check(redo.is_ok() && g2.position() == at3 && g2.position().position_hash() == at3.position_hash(),
          "replaying the same move reproduces identical Position and hash");
}

}  // namespace

int main() {
    test_geometry();
    test_position();
    test_freestyle_basics();
    test_win_and_overline();
    test_full_board_draw();
    test_undo_and_game();
    return five_test::summary("five_core_rules_test");
}
