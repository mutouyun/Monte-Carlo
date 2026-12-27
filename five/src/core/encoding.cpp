#include "five/core/encoding.hpp"

#include <vector>

namespace five::core {

Result<std::vector<float>, RuleError> encode_features_v1(const Position& position) {
    if (position.geometry().board_size() != kEncodingV1BoardSize) {
        return Result<std::vector<float>, RuleError>::err(make_rule_error(
            rule_error_code::kInvalidPosition, "input_encoding_version 1 requires a 15x15 position"));
    }
    std::vector<float> features(kEncodingV1FeatureCount, 0.0f);
    const Player side = position.side_to_move();
    const Stone own = to_stone(side);
    const Stone opponent = to_stone(other(side));
    for (std::uint32_t index = 0; index < kEncodingV1ActionSpace; ++index) {
        const Stone stone = position.stone_at(index);
        if (stone == own) {
            features[index] = 1.0f;
        } else if (stone == opponent) {
            features[kEncodingV1BoardSize * kEncodingV1BoardSize + index] = 1.0f;
        }
    }
    if (const auto last = position.last_move()) {
        if (last->valid() && last->index < kEncodingV1ActionSpace) {
            features[2 * kEncodingV1ActionSpace + last->index] = 1.0f;
        }
    }
    if (side == Player::Black) {
        const std::uint32_t base = 3 * kEncodingV1ActionSpace;
        for (std::uint32_t i = 0; i < kEncodingV1ActionSpace; ++i) features[base + i] = 1.0f;
    }
    return Result<std::vector<float>, RuleError>::ok(std::move(features));
}

}  // namespace five::core
