#include "five/core/geometry.hpp"

namespace five::core {

BoardGeometry::BoardGeometry(std::uint32_t board_size) noexcept
    : size_(board_size >= kMinBoardSize && board_size <= kMaxBoardSize ? board_size : 0) {}

}  // namespace five::core
