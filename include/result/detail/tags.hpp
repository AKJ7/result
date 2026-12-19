/**
 * @file tags.hpp
 * @brief `Ok` and `Err`, the values that construct a `Result`, and the other vocabulary types.
 */
#pragma once

#include <functional>
#include <type_traits>
#include <utility>
#include <variant>
#include <version>

#if defined(__cpp_lib_expected)
#include <expected>
#endif

namespace result {

template <class T, class E>
class Result;

template <class T>
class Option;

/**
 * @brief An `Ok` value waiting to become a `Result<T, E>`.
 *
 * Returned by `Ok()`. It converts to any `Result` whose value type can be constructed from `T`, so
 * one `return Ok(x);` works whatever the error type of the function is. `T` is a reference when
 * the value was passed with `std::ref` or `std::cref`.
 *
 * @tparam T the value's type, or `void` for `Ok()`.
 */
template <class T>
struct OkTag {
    /** @brief The value, moved into the `Result` when the tag converts. */
    T value;
};

/** @brief The `Ok` value of a `Result<void, E>`, returned by `Ok()` with no arguments. */
template <>
struct OkTag<void> {};

/**
 * @brief An `Err` value waiting to become a `Result<T, E>`.
 *
 * Returned by `Err()`. It converts to any `Result` whose error type can be constructed from `E`
 * (or that has an `error_from` specialization for it).
 *
 * @tparam E the error's type.
 */
template <class E>
struct ErrTag {
    /** @brief The error, moved into the `Result` when the tag converts. */
    E value;

#if defined(__cpp_lib_expected)
    /**
     * @brief Converts to a `std::expected` holding the error (C++23), so `return Err(e);` and
     * `RESULT_TRY` also work in functions that return `std::expected`.
     */
    ///@{
    template <class U, class G>
        requires std::is_constructible_v<G, const E&>
    constexpr operator std::expected<U, G>() const& { // NOLINT(google-explicit-constructor)
        return std::expected<U, G>(std::unexpect, value);
    }
    template <class U, class G>
        requires std::is_constructible_v<G, E&&>
    constexpr operator std::expected<U, G>() && { // NOLINT(google-explicit-constructor)
        return std::expected<U, G>(std::unexpect, std::forward<E>(value));
    }
    ///@}
#endif
};

/**
 * @brief Makes an `Ok` value: Rust's `Ok(v)`.
 *
 * @code
 * Result<int, std::string> parse(std::string_view s) {
 *     if (s.empty()) return Err(std::string("empty"));
 *     return Ok(42);
 * }
 * @endcode
 *
 * Wrap the argument in `std::ref` or `std::cref` to make an `Ok` of a reference, for a
 * `Result<T&, E>`.
 *
 * @param value the value, copied or moved into the tag.
 * @return a tag that converts to a matching `Result`.
 */
template <class T>
[[nodiscard]] constexpr OkTag<std::unwrap_ref_decay_t<T>> Ok(T&& value) noexcept(
    std::is_nothrow_constructible_v<std::unwrap_ref_decay_t<T>, T&&>) {
    using Stored = std::unwrap_ref_decay_t<T>;
    if constexpr (std::is_reference_v<Stored>) {
        return OkTag<Stored>{static_cast<Stored>(value)};
    } else {
        return OkTag<Stored>{std::forward<T>(value)};
    }
}

/**
 * @brief Makes the `Ok` value of a `Result<void, E>`: Rust's `Ok(())`.
 *
 * @return a tag that converts to any `Result<void, E>`.
 */
[[nodiscard]] constexpr OkTag<void> Ok() noexcept { return {}; }

/**
 * @brief Makes an `Err` value: Rust's `Err(e)`.
 *
 * Wrap the argument in `std::ref` or `std::cref` to make an `Err` of a reference.
 *
 * @param error the error, copied or moved into the tag.
 * @return a tag that converts to a matching `Result`.
 */
template <class E>
[[nodiscard]] constexpr ErrTag<std::unwrap_ref_decay_t<E>> Err(E&& error) noexcept(
    std::is_nothrow_constructible_v<std::unwrap_ref_decay_t<E>, E&&>) {
    using Stored = std::unwrap_ref_decay_t<E>;
    if constexpr (std::is_reference_v<Stored>) {
        return ErrTag<Stored>{static_cast<Stored>(error)};
    } else {
        return ErrTag<Stored>{std::forward<E>(error)};
    }
}

/**
 * @brief A type with no values: Rust's `Infallible`.
 *
 * A `Result<T, Infallible>` is always `Ok`, so `into_ok()` extracts its value without a check.
 */
struct Infallible {
    Infallible() = delete;
};

/** @brief The type with one value: Rust's `()`, for places where `void` can't be used. */
using Unit = std::monostate;

/** @brief The type of `in_place_ok`. */
struct InPlaceOk {
    explicit InPlaceOk() = default;
};

/** @brief The type of `in_place_err`. */
struct InPlaceErr {
    explicit InPlaceErr() = default;
};

/**
 * @brief Selects the constructor that builds the `Ok` value in place from its arguments.
 *
 * @code
 * Result<std::mutex, Error> m(result::in_place_ok);
 * @endcode
 */
inline constexpr InPlaceOk in_place_ok{};

/** @brief Selects the constructor that builds the `Err` value in place from its arguments. */
inline constexpr InPlaceErr in_place_err{};

/**
 * @brief Converts errors of type `From` into `To`: Rust's `From` for error types.
 *
 * Specialize it to let `Result<T, To>` be built from `Err(From)` and `Result<U, From>`, which is
 * what `RESULT_TRY` does when it returns an error early. It is only needed when `To` can't be
 * constructed from `From` already:
 *
 * @code
 * template <>
 * struct result::error_from<AppError, std::errc> {
 *     static AppError convert(std::errc e) { return AppError::from_errc(e); }
 * };
 * @endcode
 *
 * The primary template has no `convert`, which means "no conversion".
 *
 * @tparam To the error type of the `Result` being built.
 * @tparam From the error type it is built from.
 */
template <class To, class From>
struct error_from {};

/**
 * @brief Declares a value of `T` that never occurs as a real value, so `Option<T>` (and
 * `Result<void, T>`) can use it for "empty" and need no extra flag: Rust's niche optimization.
 *
 * @code
 * template <>
 * struct result::niche_traits<Handle> {
 *     static constexpr Handle invalid() noexcept { return Handle{-1}; }
 *     static constexpr bool is_invalid(const Handle& h) noexcept { return h.fd == -1; }
 * };
 *
 * static_assert(sizeof(result::Option<Handle>) == sizeof(Handle));
 * @endcode
 *
 * - `Option<T>` stores `invalid()` for `None`; `Some(invalid())` reads back as `None`.
 * - `Result<void, T>` stores `invalid()` for `Ok`, so `invalid()` must be the "no error" value
 *   (for an error enum, the zero value is the usual choice); `Err(invalid())` reads back as `Ok`.
 *
 * Only for trivially copyable types. `Option<T&>` uses a null pointer without a specialization.
 * The primary template has no members, which means "no niche".
 *
 * @tparam T the type.
 */
template <class T>
struct niche_traits {};

} // namespace result
