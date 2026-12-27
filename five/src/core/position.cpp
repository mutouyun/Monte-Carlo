#include "five/core/position.hpp"

#include <cstdio>
#include <cstring>
#include <utility>

#include "core/json.hpp"

namespace five::core {
namespace {

inline std::uint64_t splitmix64(std::uint64_t x) noexcept {
    x += 0x9E3779B97F4A7C15ULL;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ULL;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBULL;
    return x ^ (x >> 31);
}

struct ZobristTables {
    std::uint64_t piece[2][kMaxBoardCells];
    std::uint64_t side_white;
    std::uint64_t last_move[kMaxBoardCells];
    std::uint64_t geometry[kMaxBoardSize + 1];

    ZobristTables() {
        for (int color = 0; color < 2; ++color) {
            for (std::uint32_t i = 0; i < kMaxBoardCells; ++i) {
                piece[color][i] = splitmix64(0x5F3759DF00000000ULL +
                                             static_cast<std::uint64_t>(color) * 1000003ULL + i);
            }
        }
        side_white = splitmix64(0x9E3779B97F4A7C15ULL ^ 0x51DE5EEDULL);
        for (std::uint32_t i = 0; i < kMaxBoardCells; ++i) {
            last_move[i] = splitmix64(0xC2B2AE3D27D4EB4FULL + static_cast<std::uint64_t>(i) * 0x9E3779B1ULL);
        }
        for (std::uint32_t s = 0; s <= kMaxBoardSize; ++s) {
            geometry[s] = splitmix64(0xA0761D6478BD642FULL + s);
        }
    }
};

const ZobristTables& zobrist() {
    static const ZobristTables tables;
    return tables;
}

int color_slot(Stone stone) noexcept {
    return stone == Stone::White ? 1 : 0;
}

std::string hash_hex(std::uint64_t value) {
    char buffer[17];
    std::snprintf(buffer, sizeof(buffer), "%016llx", static_cast<unsigned long long>(value));
    return std::string(buffer);
}

bool parse_hash_hex(const std::string& text, std::uint64_t& out) {
    if (text.size() != 16) return false;
    std::uint64_t value = 0;
    for (const char c : text) {
        value <<= 4;
        if (c >= '0' && c <= '9') value |= static_cast<std::uint64_t>(c - '0');
        else if (c >= 'a' && c <= 'f') value |= static_cast<std::uint64_t>(c - 'a' + 10);
        else return false;
    }
    out = value;
    return true;
}

}  // namespace

std::uint64_t compute_position_hash(const Position& position) noexcept {
    const auto& t = zobrist();
    const auto& geometry = position.geometry();
    const std::uint32_t size = geometry.board_size();
    std::uint64_t hash = t.geometry[size <= kMaxBoardSize ? size : 0];
    const std::uint32_t cells = geometry.action_space_size();
    for (std::uint32_t i = 0; i < cells; ++i) {
        const Stone stone = position.stone_at(i);
        if (stone != Stone::Empty) hash ^= t.piece[color_slot(stone)][i];
    }
    if (position.side_to_move() == Player::White) hash ^= t.side_white;
    if (const auto last = position.last_move()) {
        if (last->valid() && last->index < kMaxBoardCells) hash ^= t.last_move[last->index];
    }
    return hash;
}

Position::Position() noexcept {
    hash_ = compute_position_hash(*this);
}

Position Position::initial(const BoardGeometry& geometry) noexcept {
    Position position;
    position.geometry_ = geometry;
    position.cells_.fill(0);
    position.move_count_ = 0;
    position.last_move_ = kNoLastMove;
    position.side_to_move_ = Player::Black;
    position.hash_ = compute_position_hash(position);
    return position;
}

Stone Position::stone_at(std::uint32_t action_index) const noexcept {
    if (!geometry_.in_bounds(action_index)) return Stone::Empty;
    return static_cast<Stone>(cells_[action_index]);
}

Stone Position::stone_at_xy(std::uint32_t x, std::uint32_t y) const noexcept {
    if (!geometry_.in_bounds_xy(x, y)) return Stone::Empty;
    return static_cast<Stone>(cells_[geometry_.index(x, y)]);
}

std::optional<Move> Position::last_move() const noexcept {
    if (last_move_ == kNoLastMove) return std::nullopt;
    return Move{static_cast<std::uint32_t>(last_move_)};
}

Result<Position, RuleError> Position::apply_raw(Move move) const {
    if (!geometry_.valid()) {
        return Result<Position, RuleError>::err(
            make_rule_error(rule_error_code::kInvalidPosition, "position has invalid geometry"));
    }
    if (!move.valid() || !geometry_.in_bounds(move.index)) {
        return Result<Position, RuleError>::err(
            make_rule_error(rule_error_code::kIllegalMove, "move index out of range"));
    }
    if (cells_[move.index] != static_cast<std::uint8_t>(Stone::Empty)) {
        return Result<Position, RuleError>::err(
            make_rule_error(rule_error_code::kIllegalMove, "cell is already occupied"));
    }
    if (move_count_ >= geometry_.action_space_size()) {
        return Result<Position, RuleError>::err(
            make_rule_error(rule_error_code::kIllegalMove, "board is full"));
    }

    Position next = *this;
    const auto& t = zobrist();
    const Stone stone = to_stone(side_to_move_);
    next.cells_[move.index] = static_cast<std::uint8_t>(stone);
    ++next.move_count_;

    // Incremental Zobrist update, mirroring compute_position_hash().
    next.hash_ ^= t.piece[color_slot(stone)][move.index];
    if (next.side_to_move_ == Player::White) next.hash_ ^= t.side_white;
    if (next.last_move_ != kNoLastMove) next.hash_ ^= t.last_move[next.last_move_];
    next.last_move_ = static_cast<std::uint16_t>(move.index);
    next.hash_ ^= t.last_move[move.index];
    next.side_to_move_ = other(next.side_to_move_);
    if (next.side_to_move_ == Player::White) next.hash_ ^= t.side_white;
    return Result<Position, RuleError>::ok(next);
}

bool Position::operator==(const Position& other) const noexcept {
    if (geometry_ != other.geometry_ || side_to_move_ != other.side_to_move_ ||
        move_count_ != other.move_count_ || last_move_ != other.last_move_) {
        return false;
    }
    const std::uint32_t cells = geometry_.action_space_size();
    for (std::uint32_t i = 0; i < cells; ++i) {
        if (cells_[i] != other.cells_[i]) return false;
    }
    return true;
}

std::string Position::to_json() const {
    std::string out;
    out.reserve(800);
    out += "{\"api_version\":";
    out += std::to_string(kCoreApiVersion);
    out += ",\"board\":[";
    const std::uint32_t cells = geometry_.action_space_size();
    for (std::uint32_t i = 0; i < cells; ++i) {
        if (i != 0) out.push_back(',');
        out += std::to_string(static_cast<unsigned>(cells_[i]));
    }
    out += "],\"board_size\":";
    out += std::to_string(geometry_.board_size());
    out += ",\"hash_version\":";
    out += std::to_string(kHashVersion);
    out += ",\"last_move\":";
    if (last_move_ == kNoLastMove) out += "null";
    else out += std::to_string(last_move_);
    out += ",\"move_count\":";
    out += std::to_string(move_count_);
    out += ",\"position_hash\":\"";
    out += hash_hex(hash_);
    out += "\",\"side_to_move\":\"";
    out += to_string(side_to_move_);
    out += "\"}";
    return out;
}

Result<Position, RuleError> Position::from_json(std::string_view text) {
    try {
        detail::Json root;
        std::string parse_error;
        if (!detail::Json::parse(text, root, parse_error) || !root.is_object()) {
            return Result<Position, RuleError>::err(make_rule_error(
                rule_error_code::kInvalidPosition,
                "invalid Position JSON: " + (parse_error.empty() ? std::string("not an object") : parse_error)));
        }
        const auto& obj = root.as_object();
        static const char* allowed[] = {"api_version", "board", "board_size", "hash_version",
                                        "last_move", "move_count", "position_hash", "side_to_move"};
        for (const auto& kv : obj) {
            bool known = false;
            for (const char* key : allowed) known = known || (kv.first == key);
            if (!known) {
                return Result<Position, RuleError>::err(make_rule_error(
                    rule_error_code::kInvalidPosition, "unknown Position field: " + kv.first));
            }
        }
        for (const char* key : allowed) {
            if (obj.find(key) == obj.end()) {
                return Result<Position, RuleError>::err(make_rule_error(
                    rule_error_code::kInvalidPosition, std::string("missing Position field: ") + key));
            }
        }
        const auto& api = obj.at("api_version");
        const auto& hv = obj.at("hash_version");
        const auto& bs = obj.at("board_size");
        if (!api.is_integer() || api.as_uint64() != kCoreApiVersion) {
            return Result<Position, RuleError>::err(make_rule_error(
                rule_error_code::kInvalidPosition, "unsupported Position api_version"));
        }
        if (!hv.is_integer() || hv.as_uint64() != kHashVersion) {
            return Result<Position, RuleError>::err(make_rule_error(
                rule_error_code::kInvalidPosition, "unsupported Position hash_version"));
        }
        if (!bs.is_integer()) {
            return Result<Position, RuleError>::err(make_rule_error(
                rule_error_code::kInvalidPosition, "board_size must be an integer"));
        }
        const auto& board = obj.at("board");
        if (!board.is_array()) {
            return Result<Position, RuleError>::err(make_rule_error(
                rule_error_code::kInvalidPosition, "board must be an array"));
        }
        const std::uint32_t board_size = static_cast<std::uint32_t>(bs.as_uint64());
        const BoardGeometry geometry(board_size);
        if (!geometry.valid()) {
            return Result<Position, RuleError>::err(make_rule_error(
                rule_error_code::kInvalidPosition, "board_size out of supported range"));
        }
        if (board.as_array().size() != geometry.action_space_size()) {
            return Result<Position, RuleError>::err(make_rule_error(
                rule_error_code::kInvalidPosition, "board length does not match board_size"));
        }
        Position position = initial(geometry);
        std::uint32_t occupied = 0;
        for (std::uint32_t i = 0; i < geometry.action_space_size(); ++i) {
            const auto& cell = board.as_array()[i];
            if (!cell.is_integer()) {
                return Result<Position, RuleError>::err(make_rule_error(
                    rule_error_code::kInvalidPosition, "board cell must be an integer"));
            }
            const std::uint64_t v = cell.as_uint64();
            if (v > 2) {
                return Result<Position, RuleError>::err(make_rule_error(
                    rule_error_code::kInvalidPosition, "board cell must be 0, 1 or 2"));
            }
            position.cells_[i] = static_cast<std::uint8_t>(v);
            if (v != 0) ++occupied;
        }
        const auto& mc = obj.at("move_count");
        if (!mc.is_integer() || mc.as_uint64() != occupied) {
            return Result<Position, RuleError>::err(make_rule_error(
                rule_error_code::kInvalidPosition, "move_count does not match occupied cells"));
        }
        position.move_count_ = static_cast<std::uint16_t>(occupied);
        const auto& stm = obj.at("side_to_move");
        if (!stm.is_string() || (stm.as_string() != "black" && stm.as_string() != "white")) {
            return Result<Position, RuleError>::err(make_rule_error(
                rule_error_code::kInvalidPosition, "side_to_move must be \"black\" or \"white\""));
        }
        position.side_to_move_ = stm.as_string() == "black" ? Player::Black : Player::White;
        const auto& lm = obj.at("last_move");
        if (lm.is_null()) {
            position.last_move_ = kNoLastMove;
        } else if (lm.is_integer()) {
            const std::uint64_t v = lm.as_uint64();
            if (v >= geometry.action_space_size()) {
                return Result<Position, RuleError>::err(make_rule_error(
                    rule_error_code::kInvalidPosition, "last_move out of range"));
            }
            if (position.cells_[v] == 0) {
                return Result<Position, RuleError>::err(make_rule_error(
                    rule_error_code::kInvalidPosition, "last_move points to an empty cell"));
            }
            position.last_move_ = static_cast<std::uint16_t>(v);
        } else {
            return Result<Position, RuleError>::err(make_rule_error(
                rule_error_code::kInvalidPosition, "last_move must be null or an integer"));
        }
        const auto& ph = obj.at("position_hash");
        std::uint64_t expected_hash = 0;
        if (!ph.is_string() || !parse_hash_hex(ph.as_string(), expected_hash)) {
            return Result<Position, RuleError>::err(make_rule_error(
                rule_error_code::kInvalidPosition, "position_hash must be 16 lowercase hex chars"));
        }
        position.hash_ = compute_position_hash(position);
        if (position.hash_ != expected_hash) {
            return Result<Position, RuleError>::err(make_rule_error(
                rule_error_code::kInvalidPosition, "position_hash does not match recomputed hash"));
        }
        return Result<Position, RuleError>::ok(position);
    } catch (const std::exception& e) {
        return Result<Position, RuleError>::err(
            make_rule_error(rule_error_code::kInvalidPosition, std::string("invalid Position JSON: ") + e.what()));
    }
}

}  // namespace five::core
