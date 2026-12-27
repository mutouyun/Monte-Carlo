#pragma once

#include <cstdint>

// five_core / five_search P1 contract versions (see docs/p1-rule-core/README.md).
// Every version is independent and only bumped when its own semantics change.
namespace five {

inline constexpr std::uint32_t kCoreApiVersion = 1;
inline constexpr std::uint32_t kSearchApiVersion = 1;
inline constexpr std::uint32_t kHashVersion = 1;           // Zobrist position hash algorithm/state
inline constexpr std::uint32_t kRuleConfigSchemaVersion = 1;
inline constexpr std::uint32_t kInputEncodingVersion = 1;  // NN feature encoding v1
inline constexpr std::uint32_t kGameSpecSchemaVersion = 1;
inline constexpr std::uint32_t kGameRecordSchemaVersion = 1;

}  // namespace five
