#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "five/core/geometry.hpp"
#include "five/core/result.hpp"
#include "five/core/rule_error.hpp"
#include "five/version.hpp"

namespace five::core {

// Piece encoding is kept from the legacy code: Empty=0, White=1, Black=2.
enum class Stone : std::uint8_t { Empty = 0, White = 1, Black = 2 };
enum class Player : std::uint8_t { Black = 0, White = 1 };

constexpr Stone to_stone(Player player) noexcept {
    return player == Player::Black ? Stone::Black : Stone::White;
}
constexpr Player other(Player player) noexcept {
    return player == Player::Black ? Player::White : Player::Black;
}
constexpr Player player_of(Stone stone) noexcept {
    return stone == Stone::Black ? Player::Black : Player::White;
}
constexpr const char* to_string(Player player) noexcept {
    return player == Player::Black ? "black" : "white";
}
constexpr const char* to_string(Stone stone) noexcept {
    return stone == Stone::Empty ? "empty" : (stone == Stone::Black ? "black" : "white");
}

inline constexpr std::uint32_t kInvalidMoveIndex = 0xFFFFFFFFu;

// v1 Move = "place a stone on an empty point". The action index is the canonical
// representation (policy dimensions, training data and protocols all use it).
struct Move {
    std::uint32_t index = kInvalidMoveIndex;

    constexpr Move() noexcept = default;
    explicit constexpr Move(std::uint32_t action_index) noexcept : index(action_index) {}

    static Move from_xy(std::uint32_t x, std::uint32_t y, const BoardGeometry& geometry) noexcept {
        if (!geometry.in_bounds_xy(x, y)) return Move{};
        return Move{geometry.index(x, y)};
    }

    bool valid() const noexcept { return index != kInvalidMoveIndex; }
    bool valid_for(const BoardGeometry& geometry) const noexcept {
        return geometry.in_bounds(index);
    }
    std::uint32_t x(const BoardGeometry& geometry) const noexcept {
        return geometry.x_of(index);
    }
    std::uint32_t y(const BoardGeometry& geometry) const noexcept {
        return geometry.y_of(index);
    }

    friend constexpr bool operator==(Move a, Move b) noexcept { return a.index == b.index; }
    friend constexpr bool operator!=(Move a, Move b) noexcept { return !(a == b); }
    friend constexpr bool operator<(Move a, Move b) noexcept { return a.index < b.index; }
};

// Compact value type: fixed max-size cell array (19x19 max in api_version 1),
// cached Zobrist hash, side to move, move count and last move.
//
// Legality / terminal / turn order live in RuleSet, never in Position. The
// apply_raw() helper is intentionally low-level and only for RuleSet
// implementations (it checks bounds + occupancy, not turn order/terminal).
class Position {
public:
    Position() noexcept;
    static Position initial(const BoardGeometry& geometry) noexcept;

    const BoardGeometry& geometry() const noexcept { return geometry_; }
    Stone stone_at(std::uint32_t action_index) const noexcept;
    Stone stone_at_xy(std::uint32_t x, std::uint32_t y) const noexcept;
    Player side_to_move() const noexcept { return side_to_move_; }
    std::optional<Move> last_move() const noexcept;
    std::uint32_t move_count() const noexcept { return move_count_; }
    std::uint64_t position_hash() const noexcept { return hash_; }

    Result<Position, RuleError> apply_raw(Move move) const;

    bool operator==(const Position& other) const noexcept;
    bool operator!=(const Position& other) const noexcept { return !(*this == other); }

    // Self-describing JSON (sorted keys, includes hash_version + position_hash).
    std::string to_json() const;
    static Result<Position, RuleError> from_json(std::string_view text);

private:
    static constexpr std::uint16_t kNoLastMove = 0xFFFF;

    BoardGeometry geometry_{};
    std::array<std::uint8_t, kMaxBoardCells> cells_{};
    std::uint64_t hash_ = 0;
    std::uint16_t move_count_ = 0;
    std::uint16_t last_move_ = kNoLastMove;
    Player side_to_move_ = Player::Black;
};

// Full recomputation of the Zobrist hash; must always equal Position::position_hash().
std::uint64_t compute_position_hash(const Position& position) noexcept;

}  // namespace five::core
