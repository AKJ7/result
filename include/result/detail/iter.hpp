/**
 * @file iter.hpp
 * @brief The ranges of zero or one value that `iter()`, `iter_mut()` and `into_iter()` return.
 */
#pragma once

#include <cstddef>
#include <memory>
#include <optional>
#include <ranges>
#include <type_traits>
#include <utility>

namespace result {

/**
 * @brief A view of the `Ok` value of a `Result`, if there is one: Rust's `Iter` and `IterMut`.
 *
 * It holds a pointer, so it is a contiguous, sized and borrowed view of zero or one element.
 * It must not outlive the `Result` it points into.
 *
 * @tparam X the element type; `const` for `Iter`.
 */
template <class X>
class RefIter : public std::ranges::view_interface<RefIter<X>> {
public:
    /** @brief An empty view. */
    constexpr RefIter() noexcept = default;

    /**
     * @param value the `Ok` value, or `nullptr` for an empty view.
     */
    constexpr explicit RefIter(X* value) noexcept : value_(value) {}

    /** @brief A pointer to the value, or `nullptr` when empty. */
    [[nodiscard]] constexpr X* begin() const noexcept { return value_; }

    /** @brief Past the value, or `nullptr` when empty. */
    [[nodiscard]] constexpr X* end() const noexcept { return value_ == nullptr ? nullptr : value_ + 1; }

    /** @brief 1 for an `Ok`, 0 for an `Err`. */
    [[nodiscard]] constexpr std::size_t size() const noexcept { return value_ == nullptr ? 0 : 1; }

private:
    X* value_ = nullptr;
};

/** @brief Rust's `Iter`: a view of a `const` `Ok` value. */
template <class T>
using Iter = RefIter<const T>;

/** @brief Rust's `IterMut`: a view of a mutable `Ok` value. */
template <class T>
using IterMut = RefIter<T>;

/**
 * @brief A view that owns the `Ok` value of a `Result`, if there was one: Rust's `IntoIter`.
 *
 * @tparam T the element type.
 */
template <class T>
class IntoIter : public std::ranges::view_interface<IntoIter<T>> {
public:
    /** @brief An empty view. */
    constexpr IntoIter() noexcept = default;

    /**
     * @param value the `Ok` value, or `std::nullopt` for an empty view.
     */
    constexpr explicit IntoIter(std::optional<T> value) noexcept(std::is_nothrow_move_constructible_v<T>)
        : value_(std::move(value)) {}

    /** @brief A pointer to the value, or `nullptr` when empty. */
    [[nodiscard]] constexpr T* begin() noexcept { return value_ ? std::addressof(*value_) : nullptr; }
    /** @copydoc begin() */
    [[nodiscard]] constexpr const T* begin() const noexcept { return value_ ? std::addressof(*value_) : nullptr; }

    /** @brief Past the value, or `nullptr` when empty. */
    [[nodiscard]] constexpr T* end() noexcept { return value_ ? std::addressof(*value_) + 1 : nullptr; }
    /** @copydoc end() */
    [[nodiscard]] constexpr const T* end() const noexcept { return value_ ? std::addressof(*value_) + 1 : nullptr; }

    /** @brief 1 for an `Ok`, 0 for an `Err`. */
    [[nodiscard]] constexpr std::size_t size() const noexcept { return value_ ? 1 : 0; }

private:
    std::optional<T> value_;
};

} // namespace result

/// @cond RESULT_STD_SPECIALIZATIONS
// A `RefIter` doesn't own its element, so iterators into it outlive it.
template <class X>
inline constexpr bool std::ranges::enable_borrowed_range<result::RefIter<X>> = true;
/// @endcond
