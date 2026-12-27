#pragma once

#include <cstdint>

namespace five::core {

inline constexpr std::uint32_t kMinBoardSize = 5;
inline constexpr std::uint32_t kMaxBoardSize = 19;
inline constexpr std::uint32_t kMaxBoardCells = kMaxBoardSize * kMaxBoardSize;

// Square board geometry. Index layout follows the legacy convention:
//   action_index = y * board_size + x, (0,0) top-left.
class BoardGeometry {
public:
    BoardGeometry() noexcept = default;  // standard 15x15
    explicit BoardGeometry(std::uint32_t board_size) noexcept;

    bool valid() const noexcept { return size_ >= kMinBoardSize && size_ <= kMaxBoardSize; }
    std::uint32_t board_size() const noexcept { return size_; }
    std::uint32_t action_space_size() const noexcept { return size_ * size_; }

    bool in_bounds(std::uint32_t index) const noexcept { return valid() && index < action_space_size(); }
    bool in_bounds_xy(std::uint32_t x, std::uint32_t y) const noexcept {
        return valid() && x < size_ && y < size_;
    }
    std::uint32_t index(std::uint32_t x, std::uint32_t y) const noexcept {
        return y * size_ + x;
    }
    std::uint32_t x_of(std::uint32_t index) const noexcept {
        return in_bounds(index) ? index % size_ : size_;
    }
    std::uint32_t y_of(std::uint32_t index) const noexcept {
        return in_bounds(index) ? index / size_ : size_;
    }

    friend bool operator==(const BoardGeometry& a, const BoardGeometry& b) noexcept {
        return a.size_ == b.size_;
    }
    friend bool operator!=(const BoardGeometry& a, const BoardGeometry& b) noexcept {
        return !(a == b);
    }

private:
    std::uint32_t size_ = 15;
};

}  // namespace five::core
