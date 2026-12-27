#pragma once

#include <cstddef>
#include <type_traits>
#include <vector>

namespace five {

// C++17 span substitute used across the P1 contracts (P1 builds with C++17).
template <typename T>
class Span {
public:
    Span() noexcept = default;
    Span(T* data, std::size_t size) noexcept : data_(data), size_(size) {}

    template <typename U, typename = std::enable_if_t<std::is_convertible<U*, T*>::value>>
    Span(const std::vector<U>& v) noexcept : data_(v.data()), size_(v.size()) {}

    T* data() const noexcept { return data_; }
    std::size_t size() const noexcept { return size_; }
    bool empty() const noexcept { return size_ == 0; }
    T* begin() const noexcept { return data_; }
    T* end() const noexcept { return data_ + size_; }
    T& operator[](std::size_t i) const noexcept { return data_[i]; }

private:
    T* data_ = nullptr;
    std::size_t size_ = 0;
};

}  // namespace five
