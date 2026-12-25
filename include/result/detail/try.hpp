/**
 * @file try.hpp
 * @brief `result::try_traits`: what Rust's `?` does with an operand, for `RESULT_TRY` and
 * `co_await`. Built in for `Result`, `std::expected` and `std::optional`.
 *
 * Included by `result.hpp`; don't include it directly.
 */
#pragma once

#include <optional>
#include <type_traits>
#include <utility>

#if defined(__cpp_lib_expected)
#include <expected>
#endif

namespace result {

/**
 * @brief How Rust's `?` handles an operand of type `R`: Rust's `Try` trait.
 *
 * `RESULT_TRY`, `RESULT_TRY_ASSIGN`, `RESULT_TRY_VOID` and `co_await` (in `<result/coro.hpp>`)
 * accept any type with a specialization. It has three static members, each given the operand as
 * an rvalue (`R&&`, or `const R&&` when the operand is `const`):
 *
 * - `is_break(const R&)`: whether `?` returns early (an `Err`, an empty optional).
 * - `continue_value(R&&)`: the value `?` evaluates to when it doesn't.
 * - `residual(R&&)`: what the enclosing function returns when it does. It must convert to that
 *   function's return type: `Err(e)` converts to any `Result` (and, in C++23, `std::expected`)
 *   whose error type can be built from `e`; `std::nullopt` to any `std::optional` or
 *   `result::Option`.
 *
 * @code
 * template <class T>
 * struct result::try_traits<Status<T>> {
 *     static bool is_break(const Status<T>& s) { return !s.ok(); }
 *     static T continue_value(Status<T>&& s) { return std::move(s).value(); }
 *     static auto residual(Status<T>&& s) { return result::Err(std::move(s).status()); }
 * };
 * @endcode
 *
 * The primary template has no members, which means "not an operand of `?`".
 *
 * @tparam R the operand type, without references or cv-qualifiers.
 */
template <class R>
struct try_traits {};

/** @brief `?` on a `Result`: continues with the value, returns `Err(error)`. */
template <class T, class E>
struct try_traits<Result<T, E>> {
    /** @brief Whether `r` is an `Err`. */
    static constexpr bool is_break(const Result<T, E>& r) noexcept { return r.is_err(); }

    /** @brief The value: moved out of an rvalue, a reference for a reference `T`. */
    template <class R>
    static constexpr decltype(auto) continue_value(R&& r) noexcept(
        detail::nothrow_from_payload<detail::extract_t<R&&, T>, R&&, T>()) {
        return std::forward<R>(r).unwrap_unchecked();
    }

    /** @brief `Err(error)`, with the error moved out of an rvalue. */
    template <class R>
    static constexpr auto residual(R&& r) noexcept(detail::nothrow_from_payload<detail::extract_t<R&&, E>, R&&, E>() &&
                                                   noexcept(Err(std::declval<detail::extract_t<R&&, E>>()))) {
        return Err(std::forward<R>(r).unwrap_err_unchecked());
    }
};

#if defined(__cpp_lib_expected)
/**
 * @brief `?` on a `std::expected` (C++23): continues with the value, returns `Err(error)`, which
 * converts to a `Result` or a `std::expected`.
 */
template <class T, class E>
struct try_traits<std::expected<T, E>> {
    /** @brief Whether `e` holds an error. */
    static constexpr bool is_break(const std::expected<T, E>& e) noexcept { return !e.has_value(); }

    /** @brief The value, moved out (copied from a `const` operand). */
    template <class X>
    static constexpr auto continue_value([[maybe_unused]] X&& e) noexcept(std::is_void_v<T> || nothrow_value<X>()) {
        if constexpr (std::is_void_v<T>) {
            return;
        } else {
            return T(*std::forward<X>(e));
        }
    }

    /** @brief `Err(error)`, with the error moved out (copied from a `const` operand). */
    template <class X>
    static constexpr auto residual(X&& e) noexcept(noexcept(Err(std::declval<X&&>().error()))) {
        return Err(std::forward<X>(e).error());
    }

private:
    /** @brief Whether copying or moving the value out of an operand `X` can't throw. */
    template <class X>
    static constexpr bool nothrow_value() noexcept {
        if constexpr (std::is_void_v<T>) {
            return true;
        } else {
            return std::is_nothrow_constructible_v<T, decltype(*std::declval<X&&>())>;
        }
    }
};
#endif

/**
 * @brief `?` on a `std::optional`, Rust's `?` on an `Option`: continues with the value, returns
 * `std::nullopt`.
 */
template <class T>
struct try_traits<std::optional<T>> {
    /** @brief Whether `o` is empty. */
    static constexpr bool is_break(const std::optional<T>& o) noexcept { return !o.has_value(); }

    /** @brief The value, moved out (copied from a `const` operand). */
    template <class X>
    static constexpr T continue_value(X&& o) noexcept(std::is_nothrow_constructible_v<T, decltype(*std::declval<X&&>())>) {
        return T(*std::forward<X>(o));
    }

    /** @brief `std::nullopt`. */
    template <class X>
    static constexpr std::nullopt_t residual(X&&) noexcept {
        return std::nullopt;
    }
};

namespace detail {

/** @brief Satisfied by the types `?` accepts: those with a usable `try_traits` specialization. */
template <class R>
concept tryable = requires(const std::remove_cvref_t<R>& c, std::remove_reference_t<R>&& r) {
    { try_traits<std::remove_cvref_t<R>>::is_break(c) } -> std::convertible_to<bool>;
    try_traits<std::remove_cvref_t<R>>::continue_value(std::move(r));
    try_traits<std::remove_cvref_t<R>>::residual(std::move(r));
};

/** @brief Whether `?` on `r` returns early. */
template <class R>
[[nodiscard]] constexpr bool try_is_break(const R& r) noexcept(noexcept(try_traits<std::remove_cvref_t<R>>::is_break(r))) {
    return static_cast<bool>(try_traits<std::remove_cvref_t<R>>::is_break(r));
}

/** @brief The value `?` on `r` evaluates to. */
template <class R>
constexpr decltype(auto) try_continue(R&& r) noexcept(
    noexcept(try_traits<std::remove_cvref_t<R>>::continue_value(std::forward<R>(r)))) {
    return try_traits<std::remove_cvref_t<R>>::continue_value(std::forward<R>(r));
}

/** @brief What `?` on `r` returns from the enclosing function. */
template <class R>
[[nodiscard]] constexpr auto try_residual(R&& r) noexcept(
    noexcept(try_traits<std::remove_cvref_t<R>>::residual(std::forward<R>(r)))) {
    return try_traits<std::remove_cvref_t<R>>::residual(std::forward<R>(r));
}

} // namespace detail
} // namespace result
