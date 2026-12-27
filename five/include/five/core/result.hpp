#pragma once

#include <stdexcept>
#include <utility>
#include <variant>

namespace five {

// Minimal value-or-error container. Both T and E must be movable/copyable.
template <typename T, typename E>
class Result {
public:
    static Result ok(T value) { return Result(std::move(value), OkTag{}); }
    static Result err(E error) { return Result(std::move(error), ErrTag{}); }

    bool is_ok() const noexcept { return storage_.index() == 0; }
    bool is_err() const noexcept { return storage_.index() == 1; }
    explicit operator bool() const noexcept { return is_ok(); }

    T& value() & {
        if (!is_ok()) throw std::logic_error("Result::value() called on an error");
        return std::get<0>(storage_);
    }
    const T& value() const& {
        if (!is_ok()) throw std::logic_error("Result::value() called on an error");
        return std::get<0>(storage_);
    }
    T&& value() && {
        if (!is_ok()) throw std::logic_error("Result::value() called on an error");
        return std::get<0>(std::move(storage_));
    }
    E& error() & {
        if (!is_err()) throw std::logic_error("Result::error() called on an ok value");
        return std::get<1>(storage_);
    }
    const E& error() const& {
        if (!is_err()) throw std::logic_error("Result::error() called on an ok value");
        return std::get<1>(storage_);
    }

private:
    struct OkTag {};
    struct ErrTag {};
    Result(T value, OkTag) : storage_(std::in_place_index<0>, std::move(value)) {}
    Result(E error, ErrTag) : storage_(std::in_place_index<1>, std::move(error)) {}
    std::variant<T, E> storage_;
};

}  // namespace five
