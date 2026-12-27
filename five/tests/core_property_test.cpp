// P1 deterministic random-game property tests (ctest: rules.property_random).
//
// Fixed seeds, >= 1000 games total. Invariants checked on every move:
//   - legal_moves: ascending, unique, in bounds, exactly all empty cells,
//     size == action_space - move_count; empty iff terminal
//   - chosen move accepted; stone count +1; side toggles; last_move updated;
//     no overwrite; move_count == occupied cells; incremental hash == full
//     recompute; is_legal(now occupied) == false
//   - undo restores Position and hash exactly, then replaying the same move
//     reproduces the same Position/hash
//   - after terminal: legal_moves empty, apply -> game_over; Win winner is the
//     last mover, Draw only on a full board and without a winner
//   - game length <= action_space; fixed seed => identical game (reproducible)

#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "five/core/game.hpp"
#include "five/core/position.hpp"
#include "five/core/rule_plugin.hpp"
#include "five/core/ruleset.hpp"
#include "support/test_harness.hpp"

using namespace five::core;
using five_test::check;

namespace {

struct Rng {
    std::uint64_t state;
    explicit Rng(std::uint64_t seed) noexcept : state(seed) {}
    std::uint64_t next() noexcept {
        std::uint64_t z = (state += 0x9E3779B97F4A7C15ULL);
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
        return z ^ (z >> 31);
    }
};

struct GameSummary {
    std::vector<std::uint32_t> moves;
    std::uint64_t final_hash = 0;
};

bool check_legal_list(const RuleSet& rules, const Position& position, std::string& why) {
    const std::uint32_t space = position.geometry().action_space_size();
    auto legal = rules.legal_moves(position);
    if (legal.is_err()) {
        why = "legal_moves returned error " + legal.error().code;
        return false;
    }
    const auto& moves = legal.value();
    const std::uint32_t empties = space - position.move_count();
    if (moves.size() != empties) {
        why = "legal_moves size " + std::to_string(moves.size()) + " != empty cells " + std::to_string(empties);
        return false;
    }
    for (std::size_t i = 0; i < moves.size(); ++i) {
        if (!moves[i].valid_for(position.geometry())) {
            why = "legal move out of bounds";
            return false;
        }
        if (position.stone_at(moves[i].index) != Stone::Empty) {
            why = "legal move points to an occupied cell";
            return false;
        }
        if (i > 0 && moves[i].index <= moves[i - 1].index) {
            why = "legal_moves not strictly ascending";
            return false;
        }
    }
    return true;
}

// Plays one random game and validates every invariant. Returns false and sets
// why on the first violation. If summary != null, stores the game's moves/hash.
bool play_random_game(const RuleSet& rules, std::uint64_t game_seed, bool undo_every_move,
                      GameSummary* summary, std::string& why, std::uint64_t& plies_out) {
    Rng rng(game_seed);
    Game game(rules);
    const Position initial = rules.initial_position();
    if (!(game.position() == initial) || game.position().position_hash() != initial.position_hash()) {
        why = "new Game is not at initial position/hash";
        return false;
    }
    if (game.position().side_to_move() != Player::Black || game.position().move_count() != 0) {
        why = "initial position is not empty / Black to move";
        return false;
    }
    const std::uint32_t space = rules.geometry().action_space_size();
    std::uint32_t steps = 0;
    while (true) {
        const TerminalState terminal_before = rules.terminal(game.position());
        if (terminal_before.is_terminal()) break;
        if (!check_legal_list(rules, game.position(), why)) return false;
        auto legal = rules.legal_moves(game.position());
        const Move move = legal.value()[rng.next() % legal.value().size()];
        const Position before = game.position();
        const Stone mover_stone = to_stone(before.side_to_move());
        if (rules.is_legal(before, move).is_err() || !rules.is_legal(before, move).value()) {
            why = "chosen legal move reported illegal";
            return false;
        }
        auto played = game.play(move);
        if (played.is_err()) {
            why = "play of a legal move failed: " + played.error().code;
            return false;
        }
        const Position& after = game.position();
        if (after.move_count() != before.move_count() + 1) {
            why = "move_count did not increase by exactly 1";
            return false;
        }
        if (after.side_to_move() == before.side_to_move()) {
            why = "side_to_move did not toggle";
            return false;
        }
        if (!after.last_move().has_value() || *after.last_move() != move) {
            why = "last_move not updated";
            return false;
        }
        if (after.stone_at(move.index) != mover_stone) {
            why = "stone at move index has wrong color";
            return false;
        }
        std::uint32_t occupied = 0;
        for (std::uint32_t i = 0; i < space; ++i) occupied += after.stone_at(i) != Stone::Empty ? 1u : 0u;
        if (occupied != after.move_count()) {
            why = "occupied cell count != move_count";
            return false;
        }
        if (after.position_hash() != compute_position_hash(after)) {
            why = "incremental hash != full recompute";
            return false;
        }
        if (rules.is_legal(after, move).value()) {
            why = "occupied cell reported legal after placing";
            return false;
        }
        // No previous stone may change (explicit overwrite check).
        for (std::uint32_t i = 0; i < space; ++i) {
            if (i == move.index) continue;
            if (after.stone_at(i) != before.stone_at(i)) {
                why = "a previous stone changed during apply (overwrite)";
                return false;
            }
        }
        if (undo_every_move) {
            auto undone = game.undo();
            if (undone.is_err() || undone.value() != before ||
                undone.value().position_hash() != before.position_hash()) {
                why = "undo did not restore previous Position/hash";
                return false;
            }
            auto replayed = game.play(move);
            if (replayed.is_err() || replayed.value() != after ||
                replayed.value().position_hash() != after.position_hash()) {
                why = "replaying the same move after undo changed Position/hash";
                return false;
            }
        }
        ++steps;
        if (steps > space) {
            why = "game exceeded the number of board cells";
            return false;
        }
    }
    const TerminalState terminal = game.terminal();
    const std::uint32_t space2 = rules.geometry().action_space_size();
    if (!terminal.is_terminal()) {
        why = "loop exited on a non-terminal position";
        return false;
    }
    auto legal = rules.legal_moves(game.position());
    if (legal.is_err() || !legal.value().empty()) {
        why = "terminal position still reports legal moves";
        return false;
    }
    if (game.position().move_count() != game.moves().size()) {
        why = "move_count != history size";
        return false;
    }
    if (terminal.status == GameStatus::Win) {
        if (!terminal.winner.has_value() || terminal.reason != TerminalReason::Five) {
            why = "Win without winner or with non-Five reason";
            return false;
        }
        if (game.moves().empty()) {
            why = "Win with no moves";
            return false;
        }
        const Move last = game.moves().back();
        if (player_of(game.position().stone_at(last.index)) != *terminal.winner) {
            why = "winner is not the player who made the last move";
            return false;
        }
    } else if (terminal.status == GameStatus::Draw) {
        if (terminal.winner.has_value() || terminal.reason != TerminalReason::DrawFullBoard) {
            why = "Draw has winner or wrong reason";
            return false;
        }
        if (game.position().move_count() != space2) {
            why = "Draw before the board is full";
            return false;
        }
    } else {
        why = "unknown terminal status";
        return false;
    }
    // After the end, any placement is rejected with game_over.
    {
        auto after_end = rules.apply(game.position(), Move{0});
        if (after_end.is_err()) {
            if (after_end.error().code != rule_error_code::kGameOver) {
                why = "post-terminal apply error code is not game_over";
                return false;
            }
        } else {
            why = "apply after terminal unexpectedly succeeded";
            return false;
        }
    }
    const std::uint64_t plies_played = game.moves().size();
    // Undo the whole game back to the initial Position/hash.
    while (game.can_undo()) {
        auto undone = game.undo();
        if (undone.is_err()) {
            why = "full undo failed";
            return false;
        }
    }
    if (!(game.position() == initial) || game.position().position_hash() != initial.position_hash()) {
        why = "undoing all moves did not restore the initial Position/hash";
        return false;
    }
    plies_out = plies_played;
    if (summary != nullptr) {
        // history was undone; replay once more to capture moves/final hash.
        Game replay(rules);
        Rng rng2(game_seed);
        std::vector<std::uint32_t> moves;
        while (!replay.terminal().is_terminal()) {
            auto legal2 = rules.legal_moves(replay.position());
            const Move m = legal2.value()[rng2.next() % legal2.value().size()];
            if (replay.play(m).is_err()) {
                why = "replay of recorded game failed";
                return false;
            }
            moves.push_back(m.index);
        }
        summary->moves = moves;
        summary->final_hash = replay.position().position_hash();
    }
    return true;
}

}  // namespace

int main() {
    std::printf("five_core_property_test (fixed seeds, >= 1000 games)\n");
    RuleRegistry& registry = RuleRegistry::builtin();
    auto default_rules_result = registry.create_ruleset("freestyle-gomoku", 1, RuleConfig{});
    check(default_rules_result.is_ok(), "create default freestyle-gomoku ruleset");
    if (default_rules_result.is_err()) return five_test::summary("five_core_property_test");
    const RuleSet& rules = *default_rules_result.value();

    const int kGames = 1000;
    const std::uint64_t kSeedBase = 0x5F1E5EED20261227ULL;
    std::uint64_t black_wins = 0, white_wins = 0, draws = 0, total_plies = 0;
    std::uint64_t undo_checks = 0, min_plies = UINT64_MAX, max_plies = 0;
    bool all_ok = true;
    std::string failure;
    for (int g = 0; g < kGames && all_ok; ++g) {
        const std::uint64_t seed = kSeedBase ^ (static_cast<std::uint64_t>(g) * 0x9E3779B97F4A7C15ULL);
        const bool undo_every_move = g < 150;  // undo/replay on every move for 150 games
        std::uint64_t plies = 0;
        std::string why;
        if (!play_random_game(rules, seed, undo_every_move, nullptr, why, plies)) {
            all_ok = false;
            failure = "game " + std::to_string(g) + ": " + why;
            break;
        }
        if (undo_every_move) undo_checks += plies;
        total_plies += plies;
        min_plies = std::min(min_plies, plies);
        max_plies = std::max(max_plies, plies);
        // Determine outcome quickly by replaying terminal state through the rules.
        Game game(rules);
        Rng rng(seed);
        while (!game.terminal().is_terminal()) {
            auto legal = rules.legal_moves(game.position());
            const Move m = legal.value()[rng.next() % legal.value().size()];
            game.play(m);
        }
        const TerminalState t = game.terminal();
        if (t.status == GameStatus::Draw) ++draws;
        else if (t.winner.has_value() && *t.winner == Player::Black) ++black_wins;
        else ++white_wins;
    }
    check(all_ok, all_ok ? "1000 random games: every per-move invariant held"
                         : "1000 random games invariant: " + failure);
    if (!all_ok) std::printf("    first failure: %s\n", failure.c_str());
    std::printf("    games=%d black_wins=%llu white_wins=%llu draws=%llu total_plies=%llu min_plies=%llu max_plies=%llu undo_replay_checks=%llu\n",
                kGames, static_cast<unsigned long long>(black_wins), static_cast<unsigned long long>(white_wins),
                static_cast<unsigned long long>(draws), static_cast<unsigned long long>(total_plies),
                static_cast<unsigned long long>(min_plies), static_cast<unsigned long long>(max_plies),
                static_cast<unsigned long long>(undo_checks));
    check(total_plies > 0 && max_plies <= 225, "game lengths are bounded by 225 cells");

    // Fixed-seed reproducibility: identical move list + final hash on a second run.
    bool reproducible = true;
    for (int g = 0; g < 10 && reproducible; ++g) {
        const std::uint64_t seed = kSeedBase ^ (static_cast<std::uint64_t>(g) * 0x9E3779B97F4A7C15ULL);
        GameSummary a;
        GameSummary b;
        std::string why;
        std::uint64_t plies = 0;
        if (!play_random_game(rules, seed, false, &a, why, plies) ||
            !play_random_game(rules, seed, false, &b, why, plies)) {
            reproducible = false;
            break;
        }
        reproducible = reproducible && a.moves == b.moves && a.final_hash == b.final_hash;
    }
    check(reproducible, "fixed seed reproduces identical move list and final hash (10 games)");

    // overline_win=true configuration: 100 additional fixed-seed games.
    RuleConfig overline_config;
    overline_config.overline_win = true;
    auto overline_rules_result = registry.create_ruleset("freestyle-gomoku", 1, overline_config);
    check(overline_rules_result.is_ok(), "create overline_win=true ruleset");
    bool overline_ok = overline_rules_result.is_ok();
    std::uint64_t overline_plies = 0;
    if (overline_rules_result.is_ok()) {
        for (int g = 0; g < 100 && overline_ok; ++g) {
            const std::uint64_t seed =
                0xA11CE5ULL ^ (static_cast<std::uint64_t>(g) * 0x9E3779B97F4A7C15ULL);
            std::uint64_t plies = 0;
            std::string why;
            if (!play_random_game(*overline_rules_result.value(), seed, false, nullptr, why, plies)) {
                overline_ok = false;
                failure = "overline game " + std::to_string(g) + ": " + why;
            }
            overline_plies += plies;
        }
    }
    check(overline_ok, overline_ok ? "100 random games with overline_win=true: invariants held"
                                   : "overline_win random games invariant: " + failure);
    std::printf("    extra games=100 (overline_win=true) total_plies=%llu; combined games=%d\n",
                static_cast<unsigned long long>(overline_plies), kGames + 100);
    return five_test::summary("five_core_property_test");
}
