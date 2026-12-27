#pragma once

#include <cstdint>
#include <initializer_list>
#include <vector>

#include "five/core/position.hpp"
#include "five/core/result.hpp"
#include "five/core/ruleset.hpp"

namespace five_test {

using namespace five::core;

inline std::uint32_t idx(std::uint32_t x, std::uint32_t y, std::uint32_t board_size = 15) {
    return y * board_size + x;
}

inline Move mv(std::uint32_t x, std::uint32_t y, std::uint32_t board_size = 15) {
    return Move{idx(x, y, board_size)};
}

inline Position play(const RuleSet& rules, std::initializer_list<std::uint32_t> moves, bool* ok = nullptr) {
    Position position = rules.initial_position();
    bool good = true;
    for (const std::uint32_t index : moves) {
        auto next = rules.apply(position, Move{index});
        if (next.is_err()) {
            good = false;
            break;
        }
        position = next.value();
    }
    if (ok != nullptr) *ok = good;
    return position;
}

inline Position play(const RuleSet& rules, const std::vector<std::uint32_t>& moves, bool* ok = nullptr) {
    Position position = rules.initial_position();
    bool good = true;
    for (const std::uint32_t index : moves) {
        auto next = rules.apply(position, Move{index});
        if (next.is_err()) {
            good = false;
            break;
        }
        position = next.value();
    }
    if (ok != nullptr) *ok = good;
    return position;
}

}  // namespace five_test
