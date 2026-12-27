#pragma once

#include <array>
#include <cstdint>
#include <vector>

#include "five/core/position.hpp"
#include "five/core/result.hpp"
#include "five/core/rule_error.hpp"
#include "five/version.hpp"

namespace five::core {

// input_encoding_version = 1 feature planes, frozen with AI:
//   shape [4, 15, 15] float32, plane-major (plane * 225 + idx), idx = y * 15 + x
//   plane 0: side-to-move stones
//   plane 1: opponent stones
//   plane 2: last move one-hot (all zero on an empty board / no last move)
//   plane 3: constant 1.0 if side-to-move is Black else 0.0
// Does NOT include legal masks / forbidden points / heuristics.
inline constexpr std::uint32_t kEncodingV1BoardSize = 15;
inline constexpr std::uint32_t kEncodingV1Planes = 4;
inline constexpr std::uint32_t kEncodingV1ActionSpace = 225;
inline constexpr std::uint32_t kEncodingV1FeatureCount =
    kEncodingV1Planes * kEncodingV1BoardSize * kEncodingV1BoardSize;

// Returns 4*225 float32 values (0.0f / 1.0f). Requires a 15x15 Position.
Result<std::vector<float>, RuleError> encode_features_v1(const Position& position);

}  // namespace five::core
