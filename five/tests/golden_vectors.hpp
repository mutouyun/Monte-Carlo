#pragma once

// P1 golden vectors for rule semantics, Zobrist position hashes (hash_version=1)
// and input_encoding_version=1 features.
//
// Values were produced by an independent Python reference implementation using
// the same documented Zobrist splitmix64 constants and SHA-256 + little-endian
// float32 packing, then pinned here. Changing the hash algorithm, rule
// semantics or encoding requires bumping hash_version/input_encoding_version
// and updating these vectors deliberately.

#include <cstdint>
#include <string>
#include <vector>

namespace five_test::golden {

struct RuleCase {
    const char* id;
    const char* description;
    bool overline_win;
    std::vector<std::uint32_t> moves;
    const char* status;  // ongoing | win | draw
    const char* winner;  // "" | black | white
    const char* reason;  // "" | five | draw_full_board
    const char* position_hash;  // 16 hex chars, hash_version=1
};

inline std::uint32_t idx15(std::uint32_t x, std::uint32_t y) { return y * 15 + x; }

// color(x,y) = ((x + 2y) mod 4) < 2 -> 113 Black / 112 White; every direction
// has max monochrome run length 2, so no five occurs at any prefix.
inline std::vector<std::uint32_t> full_board_draw_moves() {
    std::vector<std::uint32_t> blacks;
    std::vector<std::uint32_t> whites;
    for (std::uint32_t y = 0; y < 15; ++y) {
        for (std::uint32_t x = 0; x < 15; ++x) {
            if ((x + 2 * y) % 4 < 2) blacks.push_back(idx15(x, y));
            else whites.push_back(idx15(x, y));
        }
    }
    std::vector<std::uint32_t> moves;
    moves.reserve(225);
    for (std::size_t i = 0; i < whites.size(); ++i) {
        moves.push_back(blacks[i]);
        moves.push_back(whites[i]);
    }
    moves.push_back(blacks.back());
    return moves;
}

inline std::vector<RuleCase> rule_cases() {
    std::vector<std::uint32_t> draw = full_board_draw_moves();
    std::vector<std::uint32_t> draw_minus_one(draw.begin(), draw.end() - 1);
    // White dummies are spread over row 14 (columns 0,4,8,12,2) so neither
    // player forms an accidental five before the intended final move.
    const std::vector<std::uint32_t> overline = {idx15(4, 7), idx15(0, 14), idx15(5, 7), idx15(4, 14),
                                                 idx15(6, 7), idx15(8, 14), idx15(8, 7), idx15(12, 14),
                                                 idx15(9, 7), idx15(2, 14), idx15(7, 7)};
    return {
        {"empty", "empty 15x15 board, Black to move", false, {}, "ongoing", "", "", "e27307f5ddaeee8b"},
        {"center-black", "Black at (7,7); White to move", false, {112}, "ongoing", "", "", "994e6b3be7e6c70d"},
        {"midgame-six", "6-stone fixed midgame position", false, {112, 113, 127, 128, 97, 98}, "ongoing", "", "",
         "96d77c36137f3b8e"},
        {"open-four-ongoing", "Black open four _xxxx_ is not terminal", false,
         {idx15(1, 7), idx15(0, 14), idx15(2, 7), idx15(1, 14), idx15(3, 7), idx15(2, 14), idx15(4, 7)},
         "ongoing", "", "", "f4bc40ba9af98f9c"},
        {"exact-five-black", "Black exact five horizontal wins", false,
         {idx15(1, 7), idx15(0, 14), idx15(2, 7), idx15(1, 14), idx15(3, 7), idx15(2, 14), idx15(4, 7),
          idx15(3, 14), idx15(5, 7)},
         "win", "black", "five", "7aeaf37fac409c18"},
        {"overline-six-ongoing", "Black 6-in-a-row is not a win with overline_win=false", false, overline,
         "ongoing", "", "", "3c2a1b497cb46e33"},
        {"overline-six-configured-win", "Same 6-in-a-row wins when overline_win=true", true, overline, "win",
         "black", "five", "3c2a1b497cb46e33"},
        {"exact-five-white", "White exact five horizontal wins", false,
         {idx15(0, 0), idx15(1, 7), idx15(4, 0), idx15(2, 7), idx15(8, 0), idx15(3, 7), idx15(12, 0),
          idx15(4, 7), idx15(2, 0), idx15(5, 7)},
         "win", "white", "five", "3d66842f97cfab97"},
        {"diagonal-five-black", "Black exact five diagonal wins", false,
         {idx15(0, 0), idx15(0, 14), idx15(1, 1), idx15(1, 14), idx15(2, 2), idx15(2, 14), idx15(3, 3),
          idx15(3, 14), idx15(4, 4)},
         "win", "black", "five", "e4cbb86bde6acae6"},
        {"full-board-minus-one", "224 stones, one empty cell, no five -> ongoing", false, draw_minus_one,
         "ongoing", "", "", "b929965e890dd07e"},
        {"full-board-draw", "Full board without five -> draw (DrawFullBoard)", false, draw, "draw", "",
         "draw_full_board", "b60aeaf1268b8c76"},
    };
}

struct EncodingCase {
    const char* id;
    const char* description;
    std::vector<std::uint32_t> moves;
    const char* features_sha256;  // sha256 over 900 float32 little-endian values
};

inline std::vector<EncodingCase> encoding_cases() {
    std::vector<std::uint32_t> draw = full_board_draw_moves();
    return {
        {"empty", "empty board, Black to move (constant plane = 1.0)", {}, "9bb6cd97bb780620b58c54da1a44cd4c97abe14229692de506c5147fe7d4878b"},
        {"center", "one Black stone at (7,7), White to move", {112}, "32a851588a909eec6fcb3f860104da7f4d839f95c257dbce14eaab750f63b6ce"},
        {"midgame-six", "6-stone midgame, White to move", {112, 113, 127, 128, 97, 98}, "6a16dabeef2ab72cafb861fc332de3e4bce7cfb9bf9fa85573c7f1e20a4a61e1"},
        {"open-four", "open four position, White to move", {idx15(1, 7), idx15(0, 14), idx15(2, 7), idx15(1, 14), idx15(3, 7), idx15(2, 14), idx15(4, 7)}, "cfddc1b37d3f29999b386a7f5515a4ed8da0cffa06ac6ec383248e3b31121848"},
        {"exact-five-black", "finished Black five, White to move (terminal position still encodable)", {idx15(1, 7), idx15(0, 14), idx15(2, 7), idx15(1, 14), idx15(3, 7), idx15(2, 14), idx15(4, 7), idx15(3, 14), idx15(5, 7)}, "f97d87d1fa4ad1b8d71a7362c3266ff366344c932b29ee80076069eeae723f1a"},
        {"overline-six", "6-in-a-row position, Black stones, White to move",
         {idx15(4, 7), idx15(0, 14), idx15(5, 7), idx15(4, 14), idx15(6, 7), idx15(8, 14), idx15(8, 7), idx15(12, 14), idx15(9, 7), idx15(2, 14), idx15(7, 7)},
         "2d6fc92f51a56649653295f94dd4e4065f93499eef6bf055aaf2bd4327ca3549"},
        {"exact-five-white", "finished White five, Black to move",
         {idx15(0, 0), idx15(1, 7), idx15(4, 0), idx15(2, 7), idx15(8, 0), idx15(3, 7), idx15(12, 0), idx15(4, 7), idx15(2, 0), idx15(5, 7)},
         "04da53d7e83f1766e1cb7ad29087152ebb8905fc401546026303b206a6a287a6"},
        {"diagonal-five-black", "finished Black diagonal five, White to move", {idx15(0, 0), idx15(0, 14), idx15(1, 1), idx15(1, 14), idx15(2, 2), idx15(2, 14), idx15(3, 3), idx15(3, 14), idx15(4, 4)}, "ff5d78d1f4445246346c5e2429ae080088a0f439eff5d555847d6e973217f242"},
        {"full-board-minus-one", "224 stones, Black to move", std::vector<std::uint32_t>(draw.begin(), draw.end() - 1), "41fb6be7121757b5da5943d5a8e62b828b064165544c27d039683096764eadc0"},
        {"full-board-draw", "225 stones, full board draw, White to move", draw, "24fc3c55cec333b00bca393bf4437a41c678eada633630c6d2742f9d2873cd5b"},
    };
}

}  // namespace five_test::golden
