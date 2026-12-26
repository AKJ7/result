/**
 * @file diagnosed.hpp
 * @brief `result::Diagnosed<T, E, W>`: a `Result<T, E>` that also carries warnings, for work that
 * succeeded (or failed) with something to say; `result::Warnings<W>`, which collects warnings
 * while a function runs; and `co_await` in functions that return a `Diagnosed`.
 *
 * @code
 * #include <result/diagnosed.hpp>
 *
 * using result::Diagnosed, result::Error, result::Warnings;
 *
 * Diagnosed<Manifest, Error> parse_manifest(const Table& t) {
 *     Warnings<Error> warnings;
 *     for (const auto& key : t.keys()) {
 *         if (!known(key)) {
 *             warnings.warn("unknown key `{}` (ignored)", key);   // keeps going
 *         }
 *     }
 *     // absorb: keeps the operand's warnings; on an error, `?` returns them with it.
 *     RESULT_TRY_ASSIGN(auto name, warnings.absorb(get_string(t, "name")));
 *     return std::move(warnings).with_value(Manifest{name});
 * }
 *
 * auto m = parse_manifest(t).and_then(resolve);           // the warnings of both steps, in order
 * Result<Manifest, Error> r = std::move(m).report([](const Error& w) { log_warning(w); });
 * @endcode
 *
 * Warnings are values: nothing is printed until the caller asks (`report`, formatting), so a test
 * can check them and `deny_warnings()` turns them into an error.
 */
#pragma once

// The library's local names (`R`, `E`, ...) can't know the globals of the file that includes it, so
// MSVC's C4459 ("declaration hides global declaration") about them is noise.
#if defined(_MSC_VER) && !defined(__clang__)
#pragma warning(push)
#pragma warning(disable : 4459)
#endif

#include <coroutine>
#include <cstddef>
#include <functional>
#include <iterator>
#include <limits>
#include <ranges>
#include <source_location>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include "coro.hpp"
#include "detail/located_format.hpp"
#include "result.hpp"

namespace result {

template <class T, class E, class W = E>
class Diagnosed;

template <class W>
class Warnings;

template <class T, class E, class W>
class Absorbed;

namespace detail {

template <class X>
inline constexpr bool is_diagnosed_v = false;
template <class T, class E, class W>
inline constexpr bool is_diagnosed_v<Diagnosed<T, E, W>> = true;

/** @brief Satisfied by `Diagnosed` types, with any references and cv-qualifiers. */
template <class X>
concept diagnosed_type = is_diagnosed_v<std::remove_cvref_t<X>>;

template <class X>
inline constexpr bool is_absorbed_v = false;
template <class T, class E, class W>
inline constexpr bool is_absorbed_v<Absorbed<T, E, W>> = true;

/** @brief Appends the warnings of `from` to `to`, moving them when `From` is an rvalue. */
template <class W, class From>
constexpr void append_warnings(std::vector<W>& to, From&& from) {
    if constexpr (std::is_same_v<std::remove_cvref_t<From>, std::vector<W>> && !std::is_lvalue_reference_v<From>) {
        if (to.empty()) {
            to = std::move(from);
            return;
        }
    }
    to.reserve(to.size() + std::ranges::size(from));
    for (auto& w : from) {
        if constexpr (std::is_lvalue_reference_v<From>) {
            to.emplace_back(w);
        } else {
            to.emplace_back(std::move(w));
        }
    }
}

/**
 * @brief An `Err` and the warnings collected before it: what `?` on `Warnings::absorb` returns
 * from the enclosing function, and what `Warnings::with_error` makes. Converts to any `Diagnosed`
 * whose error type can be built from `E`.
 */
template <class E, class W>
struct DiagnosedErrTag {
    /** @brief The error. */
    E error;
    /** @brief The warnings, oldest first. */
    std::vector<W> warnings;
    /** @brief How many warnings were dropped by `truncate_warnings`. */
    std::size_t dropped = 0;

    /**
     * @brief Refuses to become a `Result`: the warnings would be lost. The `static_assert` names the
     * ways that keep or drop them on purpose.
     */
    template <class U, class G>
    operator Result<U, G>() && { // NOLINT(google-explicit-constructor)
        static_assert(sizeof(U*) == 0, "absorb: `?` on Warnings::absorb drops the warnings in a function that "
                                       "returns a Result; return a Diagnosed, or use .report(f) or .into_result() "
                                       "on the operand instead of absorb");
        return Result<U, G>(in_place_err, std::move(error));
    }
};

/** @brief A value and the warnings collected with it: what `Warnings::with_value` makes. */
template <class V, class W>
struct DiagnosedOkTag {
    /** @brief The value. */
    V value;
    /** @brief The warnings, oldest first. */
    std::vector<W> warnings;
    /** @brief How many warnings were dropped by `truncate_warnings`. */
    std::size_t dropped = 0;
};

/** @brief `Ok()` and the warnings collected with it: what `Warnings::with_value()` makes. */
template <class W>
struct DiagnosedOkTag<void, W> {
    /** @brief The warnings, oldest first. */
    std::vector<W> warnings;
    /** @brief How many warnings were dropped by `truncate_warnings`. */
    std::size_t dropped = 0;
};

template <class X>
inline constexpr bool is_diagnosed_tag_v = false;
template <class E, class W>
inline constexpr bool is_diagnosed_tag_v<DiagnosedErrTag<E, W>> = true;
template <class V, class W>
inline constexpr bool is_diagnosed_tag_v<DiagnosedOkTag<V, W>> = true;

/** @brief The text a warning is listed with: strings as they are, anything else as `Debug`. */
template <class W>
[[nodiscard]] std::string warning_text(const W& w) {
    if constexpr (string_like<W>) {
        return std::string(std::string_view(w));
    } else if constexpr (std::same_as<W, std::u8string> || std::same_as<W, std::u8string_view>) {
        return std::string(w.begin(), w.end());
    } else {
        return debug_string(w);
    }
}

/** @brief `"1 warning"`, `"3 warnings"`. */
[[nodiscard]] inline std::string count_warnings(std::size_t n) {
    std::string out = std::to_string(n);
    out += n == 1 ? " warning" : " warnings";
    return out;
}

/** @brief An awaitable that adds a warning to the `Diagnosed` coroutine that awaits it. */
template <class X>
struct WarningAwaitable {
    /** @brief The warning. */
    X warning;
};

} // namespace detail

/**
 * @brief A `Result<T, E>` and an ordered list of warnings: the work succeeded or failed, and there
 * is something to say either way.
 *
 * `Ok(v)`, `Err(e)` and a `Result<T, E>` convert to it with no warnings. Warnings are added with
 * `warn`, kept in order through `transform`, `and_then` and `co_await`, and taken out with
 * `warnings()`, `report(f)`, `split()` or `deny_warnings()`. Everything else a `Result` does is
 * reachable through `result()`.
 *
 * A `Diagnosed` with no warnings costs a `Result` and an empty `std::vector`: nothing is
 * allocated until something warns.
 *
 * `?` (`RESULT_TRY`) doesn't accept a `Diagnosed`, as it would drop the warnings: use
 * `Warnings::absorb`, `co_await` in a function that returns a `Diagnosed`, or `report(f)` and
 * `into_result()` to keep or drop them on purpose.
 *
 * @tparam T the value type.
 * @tparam E the error type.
 * @tparam W the warning type; by default the error type, so warnings have the same context and
 * formatting as errors.
 */
template <class T, class E, class W>
class [[nodiscard]] Diagnosed {
    static_assert(!std::is_void_v<W> && !std::is_reference_v<W> && std::is_same_v<W, std::remove_cv_t<W>>,
                  "Diagnosed's warning type must be an object type without cv-qualifiers");

    template <class, class, class>
    friend class Diagnosed;
    template <class>
    friend class Warnings;
    template <class>
    friend class detail::TryPromise;

public:
    /** @brief The `Ok` type, `T`. */
    using value_type = T;
    /** @brief The `Err` type, `E`. */
    using error_type = E;
    /** @brief The warning type, `W`. */
    using warning_type = W;
    /** @brief The `Result` it holds, `Result<T, E>`. */
    using result_type = Result<T, E>;

    // --- construction ---------------------------------------------------------------------------

    /**
     * @brief A `Diagnosed` with no warnings, from anything a `Result<T, E>` can be built from:
     * `Ok(v)`, `Err(e)`, a `Result`.
     *
     * Explicit when that conversion is.
     */
    template <class R>
        requires(!detail::diagnosed_type<R> && !detail::is_absorbed_v<std::remove_cvref_t<R>> &&
                 !detail::is_diagnosed_tag_v<std::remove_cvref_t<R>> && std::is_constructible_v<Result<T, E>, R &&>)
    constexpr explicit(!std::is_convertible_v<R&&, Result<T, E>>) Diagnosed(R&& r) // NOLINT(google-explicit-constructor)
        : result_(std::forward<R>(r)) {}

    /**
     * @brief A `Diagnosed` from a result and its warnings.
     *
     * @param r the result.
     * @param warnings the warnings, oldest first.
     */
    constexpr Diagnosed(Result<T, E> r, std::vector<W> warnings)
        : result_(std::move(r)), warnings_(std::move(warnings)) {}

    /**
     * @brief A `Diagnosed` from a result, its warnings and how many more were dropped, as
     * `split()` and `dropped_warnings()` give them.
     *
     * @param r the result.
     * @param warnings the warnings, oldest first.
     * @param dropped_warnings how many warnings `truncate_warnings` dropped.
     */
    constexpr Diagnosed(Result<T, E> r, std::vector<W> warnings, std::size_t dropped_warnings)
        : result_(std::move(r)), warnings_(std::move(warnings)), dropped_(dropped_warnings) {}

    /**
     * @brief Converts a `Diagnosed` of other types: its result as a `Result` converts, and each
     * warning as `W(warning)`.
     */
    template <class U, class G, class X>
        requires(!std::is_same_v<Diagnosed<U, G, X>, Diagnosed> && std::is_constructible_v<Result<T, E>, Result<U, G> &&> &&
                 std::is_constructible_v<W, X &&>)
    constexpr explicit(!std::is_convertible_v<Result<U, G>&&, Result<T, E>> || !std::is_convertible_v<X&&, W>)
        Diagnosed(Diagnosed<U, G, X>&& other) // NOLINT(google-explicit-constructor)
        : result_(std::move(other.result_)), dropped_(other.dropped_) {
        warnings_.reserve(other.warnings_.size());
        for (X& w : other.warnings_) {
            warnings_.emplace_back(std::move(w));
        }
    }

    /** @brief An `Err` and the warnings collected before it, from `Warnings::with_error` or `?`. */
    template <class G, class X>
        requires std::is_constructible_v<Result<T, E>, ErrTag<G>&&> && std::is_constructible_v<W, X&&>
    constexpr Diagnosed(detail::DiagnosedErrTag<G, X>&& tag) // NOLINT(google-explicit-constructor)
        : result_(ErrTag<G>{std::move(tag.error)}), dropped_(tag.dropped) {
        take_from(std::move(tag.warnings));
    }

    /** @brief A value and the warnings collected with it, from `Warnings::with_value`. */
    template <class V, class X>
        requires std::is_constructible_v<Result<T, E>, OkTag<V>&&> && std::is_constructible_v<W, X&&>
    constexpr Diagnosed(detail::DiagnosedOkTag<V, X>&& tag) // NOLINT(google-explicit-constructor)
        : result_(OkTag<V>{std::move(tag.value)}), dropped_(tag.dropped) {
        take_from(std::move(tag.warnings));
    }

    /** @brief `Ok()` and the warnings collected with it, from `Warnings::with_value()`. */
    template <class X>
        requires std::is_void_v<T> && std::is_constructible_v<W, X&&>
    constexpr Diagnosed(detail::DiagnosedOkTag<void, X>&& tag) // NOLINT(google-explicit-constructor)
        : result_(in_place_ok), dropped_(tag.dropped) {
        take_from(std::move(tag.warnings));
    }

    // --- warnings -------------------------------------------------------------------------------

    /**
     * @brief Adds a warning after the others.
     *
     * @param w the warning, or anything that converts to `W` implicitly.
     * @return `*this`.
     */
    template <class X>
        requires std::is_convertible_v<X&&, W>
    constexpr Diagnosed& warn(X&& w) & RESULT_LIFETIMEBOUND {
        warnings_.emplace_back(std::forward<X>(w));
        return *this;
    }
    /** @copydoc warn(X&&) & */
    template <class X>
        requires std::is_convertible_v<X&&, W>
    [[nodiscard]] constexpr Diagnosed&& warn(X&& w) && RESULT_LIFETIMEBOUND {
        warnings_.emplace_back(std::forward<X>(w));
        return std::move(*this);
    }

#if RESULT_HAS_FORMAT
    /**
     * @brief Adds a formatted warning: `d.warn("unknown key `{}`", key)`. The format string is
     * checked at compile time.
     *
     * `W` is built from the text and the caller's location when it accepts both (as `Error` does),
     * else from the text.
     */
    template <class... Args>
        requires std::is_constructible_v<W, std::string>
    constexpr Diagnosed& warn(detail::LocatedFormat<std::type_identity_t<Args>...> fmt, Args&&... args) & RESULT_LIFETIMEBOUND {
        warnings_.push_back(make_formatted(fmt, std::forward<Args>(args)...));
        return *this;
    }
#endif

    /**
     * @brief Adds every warning of a range after the others.
     *
     * @param range warnings, or values that convert to `W`.
     * @return `*this`.
     */
    template <std::ranges::input_range Rng>
        requires std::is_constructible_v<W, std::ranges::range_reference_t<Rng>>
    constexpr Diagnosed& warn_all(Rng&& range) & RESULT_LIFETIMEBOUND {
        for (auto&& w : range) {
            warnings_.emplace_back(std::forward<decltype(w)>(w));
        }
        return *this;
    }

    /** @brief The warnings, oldest first. */
    [[nodiscard]] constexpr std::span<const W> warnings() const noexcept RESULT_LIFETIMEBOUND { return warnings_; }

    /** @brief Whether there are warnings (counting those `truncate_warnings` dropped). */
    [[nodiscard]] constexpr bool has_warnings() const noexcept { return !warnings_.empty() || dropped_ != 0; }

    /** @brief How many warnings there were, counting those `truncate_warnings` dropped. */
    [[nodiscard]] constexpr std::size_t warning_count() const noexcept { return warnings_.size() + dropped_; }

    /** @brief How many warnings `truncate_warnings` dropped. */
    [[nodiscard]] constexpr std::size_t dropped_warnings() const noexcept { return dropped_; }

    /**
     * @brief Moves the warnings out, leaving none.
     *
     * @return the warnings, oldest first.
     */
    [[nodiscard]] constexpr std::vector<W> take_warnings() noexcept {
        dropped_ = 0;
        return std::exchange(warnings_, {});
    }

    /**
     * @brief Keeps the first `n` warnings and counts the rest, so a bad input can't collect
     * without limit. `warning_count()` and the formatted text still include the dropped ones.
     *
     * @param n how many to keep.
     * @return `*this`.
     */
    constexpr Diagnosed& truncate_warnings(std::size_t n) & RESULT_LIFETIMEBOUND {
        if (warnings_.size() > n) {
            dropped_ += warnings_.size() - n;
            warnings_.erase(warnings_.begin() + static_cast<std::ptrdiff_t>(n), warnings_.end());
        }
        return *this;
    }
    /** @copydoc truncate_warnings(std::size_t) & */
    [[nodiscard]] constexpr Diagnosed&& truncate_warnings(std::size_t n) && RESULT_LIFETIMEBOUND {
        truncate_warnings(n);
        return std::move(*this);
    }

    // --- the result -----------------------------------------------------------------------------

    /** @brief The `Result`, for everything a `Result` has that `Diagnosed` doesn't repeat. */
    ///@{
    [[nodiscard]] constexpr Result<T, E>& result() & noexcept RESULT_LIFETIMEBOUND { return result_; }
    [[nodiscard]] constexpr const Result<T, E>& result() const& noexcept RESULT_LIFETIMEBOUND { return result_; }
    [[nodiscard]] constexpr Result<T, E>&& result() && noexcept RESULT_LIFETIMEBOUND { return std::move(result_); }
    ///@}

    /** @brief Whether it holds a value. */
    [[nodiscard]] constexpr bool has_value() const noexcept { return result_.has_value(); }
    /** @brief Whether it holds a value. */
    constexpr explicit operator bool() const noexcept { return result_.has_value(); }
    /** @brief Whether it holds a value: Rust's name. */
    [[nodiscard]] constexpr bool is_ok() const noexcept { return result_.is_ok(); }
    /** @brief Whether it holds an error: Rust's name. */
    [[nodiscard]] constexpr bool is_err() const noexcept { return result_.is_err(); }

    /** @brief The value; panics on an error (see `Result::value`). */
    ///@{
    constexpr decltype(auto) value(std::source_location location = std::source_location::current()) & {
        return result_.value(location);
    }
    constexpr decltype(auto) value(std::source_location location = std::source_location::current()) const& {
        return result_.value(location);
    }
    constexpr decltype(auto) value(std::source_location location = std::source_location::current()) && {
        return std::move(result_).value(location);
    }
    ///@}

    /** @brief The error; panics on a value (see `Result::error`). */
    ///@{
    constexpr decltype(auto) error(std::source_location location = std::source_location::current()) & {
        return result_.error(location);
    }
    constexpr decltype(auto) error(std::source_location location = std::source_location::current()) const& {
        return result_.error(location);
    }
    constexpr decltype(auto) error(std::source_location location = std::source_location::current()) && {
        return std::move(result_).error(location);
    }
    ///@}

    /** @brief The value; panics with `msg` on an error (see `Result::expect`). */
    ///@{
    constexpr decltype(auto) expect(std::string_view msg, std::source_location location = std::source_location::current()) & {
        return result_.expect(msg, location);
    }
    constexpr decltype(auto) expect(std::string_view msg,
                                    std::source_location location = std::source_location::current()) const& {
        return result_.expect(msg, location);
    }
    constexpr decltype(auto) expect(std::string_view msg, std::source_location location = std::source_location::current()) && {
        return std::move(result_).expect(msg, location);
    }
    ///@}

    /** @brief The value: `*d`. Undefined on an error in builds with `NDEBUG`, a panic without. */
    ///@{
    constexpr decltype(auto) operator*() & requires(!std::is_void_v<T>) { return *result_; }
    constexpr decltype(auto) operator*() const& requires(!std::is_void_v<T>) { return *result_; }
    constexpr decltype(auto) operator*() && requires(!std::is_void_v<T>) { return *std::move(result_); }
    constexpr auto operator->() requires(!std::is_void_v<T>) { return result_.operator->(); }
    constexpr auto operator->() const requires(!std::is_void_v<T>) { return result_.operator->(); }
    ///@}

    /** @brief The value, or `fallback` on an error. */
    ///@{
    template <class U>
    [[nodiscard]] constexpr auto value_or(U&& fallback) const& {
        return result_.value_or(std::forward<U>(fallback));
    }
    template <class U>
    [[nodiscard]] constexpr auto value_or(U&& fallback) && {
        return std::move(result_).value_or(std::forward<U>(fallback));
    }
    ///@}

    // --- taking it apart ------------------------------------------------------------------------

    /**
     * @brief The `Result`, dropping the warnings.
     *
     * @return the result.
     */
    ///@{
    [[nodiscard]] constexpr Result<T, E> into_result() && { return std::move(result_); }
    [[nodiscard]] constexpr Result<T, E> into_result() const& { return result_; }
    ///@}

    /**
     * @brief The `Result` and the warnings, apart.
     *
     * @return the result, and the warnings oldest first (without those `truncate_warnings` dropped).
     */
    [[nodiscard]] constexpr std::pair<Result<T, E>, std::vector<W>> split() && {
        return {std::move(result_), std::move(warnings_)};
    }

    /**
     * @brief Calls `f` with each warning, oldest first, then returns the `Result`: the bridge to
     * code that logs warnings as they come.
     *
     * @code
     * RESULT_TRY_ASSIGN(auto m, parse_manifest(t).report([](const Error& w) { term::warn(w); }));
     * @endcode
     *
     * @param f called as `f(W&&)` (or `f(const W&)`) for each warning.
     * @return the result.
     */
    ///@{
    template <class F>
        requires std::is_invocable_v<F&, W&&>
    [[nodiscard]] constexpr Result<T, E> report(F&& f) && {
        for (W& w : warnings_) {
            std::invoke(f, std::move(w));
        }
        warnings_.clear();
        return std::move(result_);
    }
    template <class F>
        requires std::is_invocable_v<F&, const W&>
    [[nodiscard]] constexpr Result<T, E> report(F&& f) const& {
        for (const W& w : warnings_) {
            std::invoke(f, w);
        }
        return result_;
    }
    ///@}

    /**
     * @brief Treats warnings as an error, like `-Werror`: the `Result` when there are none, else
     * an `Err` made from them.
     *
     * The error is `E::join(warnings)` when `E` has a `join` that takes a `std::vector<E>` (as
     * `Error` does) and the warnings convert to `E`; else the one warning, when there is one and it
     * converts to `E`; else `E(warnings)`, when `E` can be built from a `std::vector<W>`. Otherwise
     * pass a function: `deny_warnings(f)`. An `Err` stays as it is, and its warnings are dropped.
     *
     * @return the result, or an `Err` made from the warnings.
     */
    [[nodiscard]] constexpr Result<T, E> deny_warnings() && {
        return std::move(*this).deny_warnings([](std::vector<W> warnings) -> E {
            if constexpr (requires { E::join(std::declval<std::vector<E>>()); } && std::is_constructible_v<E, W&&>) {
                if constexpr (std::is_same_v<W, E>) {
                    if (warnings.size() == 1) {
                        return std::move(warnings.front());
                    }
                    return E::join(std::move(warnings));
                } else {
                    std::vector<E> errors;
                    errors.reserve(warnings.size());
                    for (W& w : warnings) {
                        errors.emplace_back(std::move(w));
                    }
                    return E::join(std::move(errors));
                }
            } else if constexpr (std::is_constructible_v<E, std::vector<W>&&>) {
                return E(std::move(warnings));
            } else if constexpr (std::is_constructible_v<E, W&&>) {
                if (warnings.size() != 1) {
                    panic("deny_warnings(): several warnings and no way to merge them into one error: pass a "
                          "function, deny_warnings(f)");
                }
                return E(std::move(warnings.front()));
            } else {
                static_assert(sizeof(W*) == 0, "deny_warnings(): can't make the error type from the warnings: pass a "
                                               "function, deny_warnings(f)");
            }
        });
    }

    /**
     * @brief Treats warnings as an error, with the error made by `f`: the `Result` when there are
     * none, else `Err(f(warnings))`. An `Err` stays as it is, and its warnings are dropped.
     *
     * @param f called as `f(std::vector<W>)` with the warnings, oldest first; returns the error.
     * @return the result, or an `Err` made from the warnings.
     */
    template <class F>
        requires std::is_invocable_v<F&, std::vector<W>&&> &&
                 std::is_constructible_v<E, std::invoke_result_t<F&, std::vector<W>&&>>
    [[nodiscard]] constexpr Result<T, E> deny_warnings(F&& f) && {
        if (result_.is_err() || !has_warnings()) {
            return std::move(result_);
        }
        return Result<T, E>(in_place_err, std::invoke(f, std::move(warnings_)));
    }

    // --- combinators ----------------------------------------------------------------------------

    /**
     * @brief Applies `f` to the value; the warnings pass through. `std::expected`'s name.
     *
     * @param f called with the value (nothing for `void`); may return `void`.
     * @return a `Diagnosed` of `f`'s result, or of the same error.
     */
    ///@{
    template <class F>
    constexpr auto transform(F&& f) && {
        return wrap(std::move(result_).map(std::forward<F>(f)), std::move(*this));
    }
    template <class F>
    constexpr auto transform(F&& f) const& {
        return wrap(result_.map(std::forward<F>(f)), *this);
    }
    ///@}
    /** @brief `transform(f)`: Rust's name. */
    ///@{
    template <class F>
    constexpr auto map(F&& f) && {
        return std::move(*this).transform(std::forward<F>(f));
    }
    template <class F>
    constexpr auto map(F&& f) const& {
        return transform(std::forward<F>(f));
    }
    ///@}

    /**
     * @brief Applies `f` to the error; the warnings pass through. `std::expected`'s name.
     *
     * @param f called with the error.
     * @return a `Diagnosed` of the same value, or of `f`'s result.
     */
    ///@{
    template <class F>
    constexpr auto transform_error(F&& f) && {
        return wrap(std::move(result_).map_err(std::forward<F>(f)), std::move(*this));
    }
    template <class F>
    constexpr auto transform_error(F&& f) const& {
        return wrap(result_.map_err(std::forward<F>(f)), *this);
    }
    ///@}
    /** @brief `transform_error(f)`: Rust's name. */
    ///@{
    template <class F>
    constexpr auto map_err(F&& f) && {
        return std::move(*this).transform_error(std::forward<F>(f));
    }
    template <class F>
    constexpr auto map_err(F&& f) const& {
        return transform_error(std::forward<F>(f));
    }
    ///@}

    /**
     * @brief Applies `f` to each warning.
     *
     * @param f called with each warning; returns the new warning.
     * @return a `Diagnosed` with the same result and the new warnings.
     */
    ///@{
    template <class F>
        requires std::is_invocable_v<F&, W&&>
    constexpr auto map_warnings(F&& f) && {
        using X = std::remove_cvref_t<std::invoke_result_t<F&, W&&>>;
        std::vector<X> out;
        out.reserve(warnings_.size());
        for (W& w : warnings_) {
            out.push_back(std::invoke(f, std::move(w)));
        }
        return Diagnosed<T, E, X>(std::move(result_), std::move(out), dropped_);
    }
    template <class F>
        requires std::is_invocable_v<F&, const W&>
    constexpr auto map_warnings(F&& f) const& {
        return Diagnosed(*this).map_warnings([&f](W&& w) { return std::invoke(f, std::as_const(w)); });
    }
    ///@}

    /**
     * @brief Calls `f` with the value, if there is one, and returns the `Diagnosed` unchanged.
     *
     * @param f called with a `const` reference to the value (nothing for `void`).
     */
    ///@{
    template <class F>
    constexpr Diagnosed&& inspect(F&& f) && RESULT_LIFETIMEBOUND {
        static_cast<void>(result_.inspect(std::forward<F>(f)));
        return std::move(*this);
    }
    template <class F>
    constexpr const Diagnosed& inspect(F&& f) const& RESULT_LIFETIMEBOUND {
        static_cast<void>(result_.inspect(std::forward<F>(f)));
        return *this;
    }
    ///@}

    /**
     * @brief Calls `f` with the error, if there is one, and returns the `Diagnosed` unchanged.
     *
     * @param f called with a `const` reference to the error.
     */
    ///@{
    template <class F>
    constexpr Diagnosed&& inspect_err(F&& f) && RESULT_LIFETIMEBOUND {
        static_cast<void>(result_.inspect_err(std::forward<F>(f)));
        return std::move(*this);
    }
    template <class F>
    constexpr const Diagnosed& inspect_err(F&& f) const& RESULT_LIFETIMEBOUND {
        static_cast<void>(result_.inspect_err(std::forward<F>(f)));
        return *this;
    }
    ///@}

    /**
     * @brief Calls `f` with each warning, oldest first, and returns the `Diagnosed` unchanged.
     *
     * @param f called with a `const` reference to each warning.
     */
    ///@{
    template <class F>
        requires std::is_invocable_v<F&, const W&>
    constexpr Diagnosed&& inspect_warnings(F&& f) && RESULT_LIFETIMEBOUND {
        for (const W& w : warnings_) {
            std::invoke(f, w);
        }
        return std::move(*this);
    }
    template <class F>
        requires std::is_invocable_v<F&, const W&>
    constexpr const Diagnosed& inspect_warnings(F&& f) const& RESULT_LIFETIMEBOUND {
        for (const W& w : warnings_) {
            std::invoke(f, w);
        }
        return *this;
    }
    ///@}

    /**
     * @brief Calls `f` with the value, if there is one, and chains its result: Rust's and
     * `std::expected`'s `and_then`.
     *
     * `f` returns a `Result<U, E>`, and the warnings are kept; or a `Diagnosed<U, E, W2>` (with
     * `W2` converting to `W`), and its warnings come after these ones.
     *
     * @param f called with the value (nothing for `void`).
     * @return a `Diagnosed<U, E, W>`.
     */
    ///@{
    template <class F>
    constexpr auto and_then(F&& f) && {
        return and_then_impl(std::move(*this), std::forward<F>(f));
    }
    template <class F>
    constexpr auto and_then(F&& f) const& {
        return and_then_impl(*this, std::forward<F>(f));
    }
    ///@}

    /**
     * @brief Calls `f` with the error, if there is one, and uses its result instead: Rust's and
     * `std::expected`'s `or_else`.
     *
     * `f` returns a `Result<T, G>` or a `Diagnosed<T, G, W2>`. The warnings of the failed attempt
     * are kept, and `f`'s come after them; call `take_warnings()` first to drop them.
     *
     * @param f called with the error.
     * @return a `Diagnosed<T, G, W>`.
     */
    ///@{
    template <class F>
    constexpr auto or_else(F&& f) && {
        return or_else_impl(std::move(*this), std::forward<F>(f));
    }
    template <class F>
    constexpr auto or_else(F&& f) const& {
        return or_else_impl(*this, std::forward<F>(f));
    }
    ///@}

private:
    template <class Self>
    static constexpr decltype(auto) warnings_of(Self&& self) noexcept {
        if constexpr (std::is_lvalue_reference_v<Self>) {
            return (self.warnings_);
        } else {
            return std::move(self.warnings_);
        }
    }

    /** @brief A `Diagnosed` of `r` with the warnings (copied or moved) of `self`. */
    template <class R, class Self>
    static constexpr auto wrap(R&& r, Self&& self) {
        using Out = Diagnosed<typename std::remove_cvref_t<R>::value_type, typename std::remove_cvref_t<R>::error_type, W>;
        const std::size_t dropped = self.dropped_;
        return Out(std::forward<R>(r), std::vector<W>(warnings_of(std::forward<Self>(self))), dropped);
    }

    template <class Self, class F>
    static constexpr auto and_then_impl(Self&& self, F&& f) {
        using Ret = std::remove_cvref_t<decltype(call_with_value(std::declval<Self&&>(), std::declval<F&&>()))>;
        static_assert(detail::result_type<Ret> || detail::diagnosed_type<Ret>,
                      "Diagnosed::and_then: the function must return a Result or a Diagnosed");
        static_assert(std::is_same_v<typename Ret::error_type, E>,
                      "Diagnosed::and_then: the function must keep the error type; convert it with "
                      "transform_error first");
        using U = typename Ret::value_type;
        using Out = Diagnosed<U, E, W>;
        const std::size_t dropped = self.dropped_;
        if (self.result_.is_err()) {
            return Out(Result<U, E>(in_place_err, std::forward<Self>(self).result_.unwrap_err_unchecked()),
                       std::vector<W>(warnings_of(std::forward<Self>(self))), dropped);
        }
        std::vector<W> warnings(warnings_of(std::forward<Self>(self)));
        Ret next = call_with_value(std::forward<Self>(self), std::forward<F>(f));
        if constexpr (detail::diagnosed_type<Ret>) {
            Out out(std::move(next.result_), std::move(warnings), dropped + next.dropped_);
            out.take_from(std::move(next.warnings_));
            return out;
        } else {
            return Out(std::move(next), std::move(warnings), dropped);
        }
    }

    /** @brief `f(value)`, or `f()` for `void`; moves the value out of an rvalue `self`. */
    template <class Self, class F>
    static constexpr decltype(auto) call_with_value([[maybe_unused]] Self&& self, F&& f) {
        if constexpr (std::is_void_v<T>) {
            return std::invoke(std::forward<F>(f));
        } else {
            return std::invoke(std::forward<F>(f), std::forward<Self>(self).result_.unwrap_unchecked());
        }
    }

    template <class Self, class F>
    static constexpr auto or_else_impl(Self&& self, F&& f) {
        using Ret = std::remove_cvref_t<std::invoke_result_t<F&&, decltype(std::declval<Self&&>().result_.unwrap_err_unchecked())>>;
        static_assert(detail::result_type<Ret> || detail::diagnosed_type<Ret>,
                      "Diagnosed::or_else: the function must return a Result or a Diagnosed");
        static_assert(std::is_same_v<typename Ret::value_type, T>, "Diagnosed::or_else: the function must keep the value type");
        using G = typename Ret::error_type;
        using Out = Diagnosed<T, G, W>;
        const std::size_t dropped = self.dropped_;
        if (self.result_.is_ok()) {
            if constexpr (std::is_void_v<T>) {
                return Out(Result<T, G>(in_place_ok), std::vector<W>(warnings_of(std::forward<Self>(self))), dropped);
            } else {
                return Out(Result<T, G>(in_place_ok, std::forward<Self>(self).result_.unwrap_unchecked()),
                           std::vector<W>(warnings_of(std::forward<Self>(self))), dropped);
            }
        }
        std::vector<W> warnings(warnings_of(std::forward<Self>(self)));
        Ret next = std::invoke(std::forward<F>(f), std::forward<Self>(self).result_.unwrap_err_unchecked());
        if constexpr (detail::diagnosed_type<Ret>) {
            Out out(std::move(next.result_), std::move(warnings), dropped + next.dropped_);
            out.take_from(std::move(next.warnings_));
            return out;
        } else {
            return Out(std::move(next), std::move(warnings), dropped);
        }
    }

    /** @brief Appends `from`'s warnings, converting each to `W`. */
    template <class X>
    constexpr void take_from(std::vector<X>&& from) {
        if constexpr (std::is_same_v<X, W>) {
            detail::append_warnings(warnings_, std::move(from));
        } else {
            warnings_.reserve(warnings_.size() + from.size());
            for (X& w : from) {
                warnings_.emplace_back(std::move(w));
            }
        }
    }

    /** @brief Puts `before` ahead of the warnings already here. */
    constexpr void prepend(std::vector<W>&& before, std::size_t dropped) {
        if (!before.empty()) {
            detail::append_warnings(before, std::move(warnings_));
            warnings_ = std::move(before);
        }
        dropped_ += dropped;
    }

#if RESULT_HAS_FORMAT
    template <class... Args>
    static W make_formatted(detail::LocatedFormat<std::type_identity_t<Args>...> fmt, Args&&... args) {
        if constexpr (std::is_constructible_v<W, std::string, std::source_location>) {
            return W(std::format(fmt.fmt, std::forward<Args>(args)...), fmt.location);
        } else {
            return W(std::format(fmt.fmt, std::forward<Args>(args)...));
        }
    }
#endif

    Result<T, E> result_;
    std::vector<W> warnings_;
    std::size_t dropped_ = 0;
};

/**
 * @brief Collects warnings while a function runs, and makes its `Diagnosed` at the end: the form
 * for code that uses `RESULT_TRY_ASSIGN` and the other macros, which can't reach the warnings
 * themselves.
 *
 * @code
 * Diagnosed<Config, Error> load(const Table& t) {
 *     Warnings<Error> warnings;
 *     RESULT_TRY_ASSIGN(auto port, warnings.absorb(parse_port(t)));   // parse_port's warnings, and
 *     if (port < 1024) {                                               // on an error, all of them
 *         warnings.warn("port {} needs privileges", port);
 *     }
 *     return std::move(warnings).with_value(Config{port});
 * }
 * @endcode
 *
 * @tparam W the warning type.
 */
template <class W>
class Warnings {
    static_assert(!std::is_void_v<W> && !std::is_reference_v<W> && std::is_same_v<W, std::remove_cv_t<W>>,
                  "Warnings' type must be an object type without cv-qualifiers");

public:
    /** @brief The warning type, `W`. */
    using warning_type = W;

    /** @brief No warnings. */
    constexpr Warnings() noexcept = default;

    /** @brief Adds a warning after the others. */
    template <class X>
        requires std::is_convertible_v<X&&, W>
    constexpr Warnings& warn(X&& w) RESULT_LIFETIMEBOUND {
        warnings_.emplace_back(std::forward<X>(w));
        return *this;
    }

#if RESULT_HAS_FORMAT
    /**
     * @brief Adds a formatted warning: `warnings.warn("unknown key `{}`", key)`. The format string
     * is checked at compile time.
     *
     * `W` is built from the text and the caller's location when it accepts both (as `Error` does),
     * else from the text.
     */
    template <class... Args>
        requires std::is_constructible_v<W, std::string>
    constexpr Warnings& warn(detail::LocatedFormat<std::type_identity_t<Args>...> fmt, Args&&... args) RESULT_LIFETIMEBOUND {
        if constexpr (std::is_constructible_v<W, std::string, std::source_location>) {
            warnings_.emplace_back(std::format(fmt.fmt, std::forward<Args>(args)...), fmt.location);
        } else {
            warnings_.emplace_back(std::format(fmt.fmt, std::forward<Args>(args)...));
        }
        return *this;
    }
#endif

    /** @brief Adds every warning of a range after the others. */
    template <std::ranges::input_range Rng>
        requires std::is_constructible_v<W, std::ranges::range_reference_t<Rng>>
    constexpr Warnings& warn_all(Rng&& range) RESULT_LIFETIMEBOUND {
        for (auto&& w : range) {
            warnings_.emplace_back(std::forward<decltype(w)>(w));
        }
        return *this;
    }

    /** @brief The warnings, oldest first. */
    [[nodiscard]] constexpr std::span<const W> warnings() const noexcept RESULT_LIFETIMEBOUND { return warnings_; }

    /** @brief Whether there are warnings. */
    [[nodiscard]] constexpr bool has_warnings() const noexcept { return !warnings_.empty() || dropped_ != 0; }

    /** @brief How many warnings there are, counting those a `Diagnosed` had dropped. */
    [[nodiscard]] constexpr std::size_t warning_count() const noexcept { return warnings_.size() + dropped_; }

    /** @brief Moves the warnings out, leaving none. */
    [[nodiscard]] constexpr std::vector<W> take_warnings() noexcept {
        dropped_ = 0;
        return std::exchange(warnings_, {});
    }

    /**
     * @brief Takes the warnings of a `Diagnosed` (or nothing from a `Result`) and returns its result
     * for `?`: on success `RESULT_TRY_ASSIGN` continues with the value; on an error it returns the
     * error with every warning collected here, which needs the enclosing function to return a
     * `Diagnosed`.
     *
     * @param r a `Diagnosed` whose warnings convert to `W`, or a `Result`.
     * @return an `Absorbed`, the operand of `?`.
     */
    template <class R>
        requires(detail::diagnosed_type<R> || detail::result_type<R>)
    [[nodiscard]] constexpr auto absorb(R&& r) {
        using D = std::remove_cvref_t<R>;
        using T = typename D::value_type;
        using E = typename D::error_type;
        if constexpr (detail::diagnosed_type<R>) {
            static_assert(std::is_constructible_v<W, typename D::warning_type&&>,
                          "absorb: the Diagnosed's warnings don't convert to this Warnings' type");
            D d(std::forward<R>(r));
            dropped_ += d.dropped_;
            take(std::move(d.warnings_));
            return finish_absorb<T, E>(std::move(d.result_));
        } else {
            return finish_absorb<T, E>(Result<T, E>(std::forward<R>(r)));
        }
    }

    /**
     * @brief The function's `Diagnosed`: `value` and the warnings.
     *
     * @return a value that converts to any `Diagnosed` whose value type can be built from `V`.
     */
    template <class V>
    [[nodiscard]] constexpr detail::DiagnosedOkTag<std::remove_cvref_t<V>, W> with_value(V&& value) && {
        return {std::forward<V>(value), std::move(warnings_), dropped_};
    }

    /** @brief The function's `Diagnosed<void, E, W>`: `Ok()` and the warnings. */
    [[nodiscard]] constexpr detail::DiagnosedOkTag<void, W> with_value() && { return {std::move(warnings_), dropped_}; }

    /**
     * @brief The function's `Diagnosed`: `error` and the warnings.
     *
     * @return a value that converts to any `Diagnosed` whose error type can be built from `G`.
     */
    template <class G>
    [[nodiscard]] constexpr detail::DiagnosedErrTag<std::remove_cvref_t<G>, W> with_error(G&& error) && {
        return {std::forward<G>(error), std::move(warnings_), dropped_};
    }

    /**
     * @brief The function's `Diagnosed`: `r` and the warnings, which come before `r`'s own when it
     * is a `Diagnosed`.
     */
    template <class R>
        requires(detail::diagnosed_type<R> || detail::result_type<R>)
    [[nodiscard]] constexpr auto with_result(R&& r) && {
        using D = std::remove_cvref_t<R>;
        Diagnosed<typename D::value_type, typename D::error_type, W> out(std::forward<R>(r));
        out.prepend(std::move(warnings_), dropped_);
        return out;
    }

private:
    template <class X>
    constexpr void take(std::vector<X>&& from) {
        if constexpr (std::is_same_v<X, W>) {
            detail::append_warnings(warnings_, std::move(from));
        } else {
            warnings_.reserve(warnings_.size() + from.size());
            for (X& w : from) {
                warnings_.emplace_back(std::move(w));
            }
        }
    }

    template <class T, class E>
    constexpr Absorbed<T, E, W> finish_absorb(Result<T, E>&& r) {
        if (r.is_ok()) {
            return Absorbed<T, E, W>(std::move(r), {}, 0);
        }
        return Absorbed<T, E, W>(std::move(r), std::exchange(warnings_, {}), std::exchange(dropped_, std::size_t{0}));
    }

    std::vector<W> warnings_;
    std::size_t dropped_ = 0;
};

/**
 * @brief What `Warnings::absorb` returns: the operand of `?`. Its value is the result's value;
 * its error carries every warning collected so far.
 *
 * Use it with `RESULT_TRY_ASSIGN`, `RESULT_TRY_VOID` or `RESULT_TRY` in a function that returns a
 * `Diagnosed`, or take it apart with `has_value()`, `into_result()` and `into_diagnosed()`.
 */
template <class T, class E, class W>
class [[nodiscard]] Absorbed {
    template <class>
    friend class Warnings;
    friend struct try_traits<Absorbed>;

public:
    /** @brief Whether the absorbed result holds a value. */
    [[nodiscard]] constexpr bool has_value() const noexcept { return result_.has_value(); }
    /** @brief Whether the absorbed result holds a value. */
    constexpr explicit operator bool() const noexcept { return result_.has_value(); }

    /** @brief The absorbed result, dropping the warnings it carries on an error. */
    [[nodiscard]] constexpr Result<T, E> into_result() && { return std::move(result_); }

    /**
     * @brief The absorbed result as a `Diagnosed`: on an error, with every warning collected
     * before it; on success, with none (they stay in the `Warnings`).
     */
    [[nodiscard]] constexpr Diagnosed<T, E, W> into_diagnosed() && {
        return Diagnosed<T, E, W>(std::move(result_), std::move(warnings_), dropped_);
    }

private:
    constexpr Absorbed(Result<T, E>&& r, std::vector<W>&& warnings, std::size_t dropped)
        : result_(std::move(r)), warnings_(std::move(warnings)), dropped_(dropped) {}

    Result<T, E> result_;
    std::vector<W> warnings_;
    std::size_t dropped_;
};

/**
 * @brief `?` on `Warnings::absorb`: continues with the value, or returns the error with every
 * warning collected before it.
 */
template <class T, class E, class W>
struct try_traits<Absorbed<T, E, W>> {
    /** @brief Whether the absorbed result is an `Err`. */
    static constexpr bool is_break(const Absorbed<T, E, W>& a) noexcept { return !a.result_.has_value(); }

    /** @brief The value, moved out. */
    template <class R>
    static constexpr decltype(auto) continue_value(R&& a) {
        return std::forward<R>(a).result_.unwrap_unchecked();
    }

    /** @brief The error and the warnings: converts to a `Diagnosed`, and refuses to become a `Result`. */
    template <class R>
    static constexpr detail::DiagnosedErrTag<E, W> residual(R&& a) {
        return {E(std::forward<R>(a).result_.unwrap_err_unchecked()), std::move(a.warnings_), a.dropped_};
    }
};

#define RESULT_DETAIL_DIAGNOSED_TRY_MESSAGE                                                                             \
    "`?` on a Diagnosed would drop its warnings: use Warnings::absorb(d) with RESULT_TRY_ASSIGN, co_await in a "        \
    "function that returns a Diagnosed, or d.report(f) or d.into_result() to keep or drop them on purpose"

/**
 * @brief `?` doesn't accept a `Diagnosed`: it would drop the warnings. Each member stops the build
 * with a message that names the ways to keep them or drop them on purpose.
 */
template <class T, class E, class W>
struct try_traits<Diagnosed<T, E, W>> {
    /** @brief Refused. */
    template <class R = Diagnosed<T, E, W>>
    static bool is_break(const R&) noexcept {
        static_assert(sizeof(R*) == 0, RESULT_DETAIL_DIAGNOSED_TRY_MESSAGE);
        return false;
    }
    /** @brief Refused. */
    template <class R>
    static int continue_value(R&&) noexcept {
        static_assert(sizeof(R*) == 0, RESULT_DETAIL_DIAGNOSED_TRY_MESSAGE);
        return 0;
    }
    /** @brief Refused. */
    template <class R>
    static ErrTag<E> residual(R&& d) noexcept {
        static_assert(sizeof(R*) == 0, RESULT_DETAIL_DIAGNOSED_TRY_MESSAGE);
        return ErrTag<E>{std::forward<R>(d).result().unwrap_err_unchecked()};
    }
};

#undef RESULT_DETAIL_DIAGNOSED_TRY_MESSAGE

// --- coroutines ---------------------------------------------------------------------------------

/**
 * @brief Adds a warning to the `Diagnosed` coroutine that awaits it: `co_await result::warning(w)`.
 *
 * @param w the warning, or anything the coroutine's warning type can be built from.
 * @return an awaitable that `co_await` in a function returning a `Diagnosed` accepts.
 */
template <class X>
[[nodiscard]] constexpr detail::WarningAwaitable<std::decay_t<X>> warning(X&& w) {
    return {std::forward<X>(w)};
}

namespace detail {

/** @brief The awaiter of `co_await result::warning(w)`: never suspends. */
struct WarningAwaiter {
    [[nodiscard]] static constexpr bool await_ready() noexcept { return true; }
    static constexpr void await_suspend(std::coroutine_handle<>) noexcept {}
    static constexpr void await_resume() noexcept {}
};

/**
 * @brief The promise of a function that returns a `Diagnosed` and uses `co_await`: it holds the
 * warnings, and each `co_await` on a `Diagnosed` appends the operand's, on both paths.
 */
template <class T, class E, class W>
class TryPromise<Diagnosed<T, E, W>> {
    using Ret = Diagnosed<T, E, W>;

public:
    TryReturn<Ret> get_return_object() noexcept { return TryReturn<Ret>(*this); }

    std::suspend_never initial_suspend() const noexcept { return {}; }
    std::suspend_never final_suspend() const noexcept { return {}; }

    /** @brief `co_return` of a `Diagnosed`, a `Result`, `Ok(..)`, `Err(..)` or a bare value. */
    template <class U>
    void return_value(U&& value) {
        if constexpr (diagnosed_type<U> || std::is_constructible_v<Ret, U&&>) {
            Ret out(std::forward<U>(value));
            out.prepend(std::move(warnings_), dropped_);
            out_->emplace(std::move(out));
        } else {
            static_assert(!std::is_void_v<T> && payload_constructible<T, U&&>,
                          "co_return: the value doesn't convert to the Diagnosed's value type");
            out_->emplace(Result<T, E>(in_place_ok, std::forward<U>(value)), std::move(warnings_), dropped_);
        }
    }

    /** @brief `co_await` on a `Diagnosed`: keeps its warnings, then continues or returns as `?`. */
    template <class R>
        requires diagnosed_type<R>
    auto await_transform(R&& d) {
        using D = std::remove_cvref_t<R>;
        static_assert(std::is_constructible_v<W, typename D::warning_type&&>,
                      "co_await: the awaited Diagnosed's warnings don't convert to the coroutine's warning type");
        static_assert(std::is_constructible_v<Ret, ErrTag<typename D::error_type>&&>,
                      "co_await: the awaited Diagnosed's error doesn't convert to the coroutine's return type");
        dropped_ += d.dropped_;
        if constexpr (std::is_lvalue_reference_v<R>) {
            for (const auto& w : d.warnings_) {
                warnings_.emplace_back(w);
            }
            return TryAwaiter<const typename D::result_type&>(d.result_);
        } else {
            for (auto& w : d.warnings_) {
                warnings_.emplace_back(std::move(w));
            }
            d.warnings_.clear();
            return TryAwaiter<typename D::result_type>(std::move(d.result_));
        }
    }

    /** @brief `co_await` on `Warnings::absorb`: refused, the coroutine keeps the warnings itself. */
    template <class R>
        requires is_absorbed_v<std::remove_cvref_t<R>>
    void await_transform(R&&) {
        static_assert(sizeof(R*) == 0, "co_await: in a Diagnosed coroutine, co_await the Diagnosed itself instead "
                                       "of Warnings::absorb");
    }

    /** @brief `co_await result::warning(w)`: adds `w`. */
    template <class X>
        requires std::is_constructible_v<W, X&&>
    WarningAwaiter await_transform(WarningAwaitable<X>&& w) {
        warnings_.emplace_back(std::move(w.warning));
        return {};
    }

    /** @brief `co_await` on anything else `?` accepts: a `Result`, a `std::optional`, ... */
    template <class R>
        requires(tryable<R> && !diagnosed_type<R> && !is_absorbed_v<std::remove_cvref_t<R>>)
    TryAwaiter<R> await_transform(R&& r) noexcept {
        static_assert(std::is_constructible_v<Ret, decltype(try_residual(std::declval<R&&>()))>,
                      "co_await: the awaited value's error (its try_traits residual) doesn't convert to the "
                      "coroutine's return type");
        return TryAwaiter<R>(std::forward<R>(r));
    }

    void unhandled_exception() noexcept { *exception_out_ = std::current_exception(); }

    void connect(TryReturn<Ret>& r) noexcept {
        out_ = &r.value_;
        exception_out_ = &r.exception_;
    }

    /** @brief The error `co_await` returns, with every warning collected so far. */
    template <class Residual>
    void set_residual(Residual&& residual) {
        Ret out(std::forward<Residual>(residual));
        out.prepend(std::move(warnings_), dropped_);
        out_->emplace(std::move(out));
    }

    static void* operator new(std::size_t size) { return frame_pool.allocate(size); }
    static void operator delete(void* frame, std::size_t size) noexcept { frame_pool.deallocate(frame, size); }

private:
    friend class TryReturn<Ret>;
    std::optional<Ret>* out_ = nullptr;
    std::exception_ptr* exception_out_ = nullptr;
    std::vector<W> warnings_;
    std::size_t dropped_ = 0;
};

// --- ranges -------------------------------------------------------------------------------------

template <class Rng>
using range_diagnosed_t = std::remove_cvref_t<std::ranges::range_reference_t<Rng>>;

/** @brief Satisfied by input ranges whose elements are `Diagnosed`. */
template <class Rng>
concept diagnosed_range = std::ranges::input_range<Rng> && diagnosed_type<range_diagnosed_t<Rng>>;

} // namespace detail

/**
 * @brief Collects a range of `Diagnosed` into a container, like `collect`: stops at the first
 * error, and keeps every warning seen up to it (the failing element's included), in order.
 *
 * @tparam C the container of the values; `void` to only check them.
 * @param rng the range.
 * @return a `Diagnosed<C, E, W>`.
 */
template <class C, detail::diagnosed_range Rng>
[[nodiscard]] constexpr auto collect_diagnosed(Rng&& rng) {
    using D = detail::range_diagnosed_t<Rng>;
    using E = typename D::error_type;
    using W = typename D::warning_type;
    using Out = Diagnosed<C, E, W>;
    static_assert(!detail::result_type<C> && !detail::diagnosed_type<C>,
                  "collect_diagnosed: name the container, not the result: collect_diagnosed<std::vector<int>>(range)");
    std::vector<W> warnings;
    std::size_t dropped = 0;
    [[maybe_unused]] std::conditional_t<std::is_void_v<C>, Unit, C> out{};
    for (auto&& element : rng) {
        D d(std::forward<decltype(element)>(element));
        dropped += d.dropped_warnings();
        auto [r, w] = std::move(d).split();
        detail::append_warnings(warnings, std::move(w));
        if (r.is_err()) {
            return Out(Result<C, E>(in_place_err, std::move(r).unwrap_err_unchecked()), std::move(warnings), dropped);
        }
        if constexpr (!std::is_void_v<C>) {
            detail::append(out, std::move(r).unwrap_unchecked());
        }
    }
    if constexpr (std::is_void_v<C>) {
        return Out(Result<C, E>(in_place_ok), std::move(warnings), dropped);
    } else {
        return Out(Result<C, E>(in_place_ok, std::move(out)), std::move(warnings), dropped);
    }
}

/**
 * @brief Collects a range of `Diagnosed` into a container, like `collect_all`: reads every
 * element, and keeps every error and every warning, in order.
 *
 * @tparam C the container of the values; `void` to only check them.
 * @tparam Errors the container of the errors; `std::vector<E>` by default.
 * @param rng the range.
 * @param max_errors stop reading after this many errors.
 * @return a `Diagnosed<C, Errors, W>`.
 */
template <class C, class Errors = void, detail::diagnosed_range Rng>
[[nodiscard]] constexpr auto collect_all(Rng&& rng, std::size_t max_errors = std::numeric_limits<std::size_t>::max()) {
    using D = detail::range_diagnosed_t<Rng>;
    using E = typename D::error_type;
    using W = typename D::warning_type;
    using Errs = std::conditional_t<std::is_void_v<Errors>, std::vector<E>, Errors>;
    static_assert(!detail::result_type<C> && !detail::diagnosed_type<C>,
                  "collect_all: name the container, not the result: collect_all<std::vector<int>>(range)");
    std::vector<Result<typename D::value_type, E>> results;
    std::vector<W> warnings;
    std::size_t dropped = 0;
    std::size_t error_count = 0;
    for (auto&& element : rng) {
        D d(std::forward<decltype(element)>(element));
        dropped += d.dropped_warnings();
        auto [r, w] = std::move(d).split();
        detail::append_warnings(warnings, std::move(w));
        const bool failed = r.is_err();
        results.push_back(std::move(r));
        if (failed && ++error_count >= max_errors) {
            break;
        }
    }
    return Diagnosed<C, Errs, W>(collect_all<C, Errs>(std::move(results)), std::move(warnings), dropped);
}

namespace detail {

/** @brief Appends the ASCII `text` to `out`, a narrow or a wide string. */
template <class Text>
void append_ascii(Text& out, std::string_view text) {
    for (const char c : text) {
        out.push_back(static_cast<typename Text::value_type>(c));
    }
}

/** @brief Appends `" [2 warnings]"` to `out` when `d` has warnings. */
template <class Text, class D>
void append_warning_count(Text& out, const D& d) {
    if (d.has_warnings()) {
        const std::string count = " [" + count_warnings(d.warning_count()) + "]";
        append_ascii(out, count);
    }
}

} // namespace detail

/**
 * @brief Writes the `Debug` text of `d` to a stream: the result's (`Ok(3)`, `Err("boom")`),
 * followed by ` [2 warnings]` when there are any.
 *
 * @param os the stream.
 * @param d the `Diagnosed`.
 * @return `os`.
 */
template <class Traits, class T, class E, class W>
    requires(detail::debug_printable<std::remove_cvref_t<T>> && detail::debug_printable<std::remove_cvref_t<E>>)
std::basic_ostream<char, Traits>& operator<<(std::basic_ostream<char, Traits>& os, const Diagnosed<T, E, W>& d) {
    std::string text = detail::debug_string(d.result());
    detail::append_warning_count(text, d);
    return os << std::string_view(text);
}

} // namespace result

#if RESULT_HAS_FORMAT
/**
 * @brief Formats a `Diagnosed` with `std::format`.
 *
 * `{}` prints the result's `Debug` text, followed by ` [2 warnings]` when there are any:
 * `Ok(3) [2 warnings]`. `{:#}` prints the result, then each warning on its own line after
 * `warning: ` (strings as they are, anything else as its `Debug` text), then how many
 * `truncate_warnings` dropped, if any.
 */
template <class T, class E, class W>
    requires std::semiregular<std::formatter<result::Result<T, E>, char>>
struct std::formatter<result::Diagnosed<T, E, W>, char> {
    /** @brief Reads the spec: empty, `?` or `#`. */
    constexpr auto parse(std::format_parse_context& ctx) {
        auto it = ctx.begin();
        if (it != ctx.end() && *it == '#') {
            pretty_ = true;
            ++it;
        } else if (it != ctx.end() && *it == '?') {
            ++it;
        }
#if RESULT_HAS_EXCEPTIONS
        if (it != ctx.end() && *it != '}') {
            throw std::format_error("a result::Diagnosed's format spec is empty, `?` or `#`");
        }
#endif
        return it;
    }

    /** @brief Writes `d` to the output. */
    template <class Context>
    auto format(const result::Diagnosed<T, E, W>& d, Context& ctx) const {
        std::string text = std::format("{}", d.result());
        if (!pretty_) {
            result::detail::append_warning_count(text, d);
        } else {
            for (const W& w : d.warnings()) {
                text += "\nwarning: ";
                text += result::detail::warning_text(w);
            }
            if (d.dropped_warnings() != 0) {
                text += "\n(";
                text += result::detail::count_warnings(d.dropped_warnings());
                text += " more)";
            }
        }
        return std::copy(text.begin(), text.end(), ctx.out());
    }

private:
    bool pretty_ = false;
};

/**
 * @brief Formats a `Diagnosed` into a wide string: the result's wide text, followed by
 * ` [2 warnings]` when there are any. `{:#}` lists the warnings when they have a
 * `std::formatter<W, wchar_t>`.
 */
template <class T, class E, class W>
    requires std::semiregular<std::formatter<result::Result<T, E>, wchar_t>>
struct std::formatter<result::Diagnosed<T, E, W>, wchar_t> {
    /** @brief Reads the spec: empty, `?` or `#`. */
    constexpr auto parse(std::wformat_parse_context& ctx) {
        auto it = ctx.begin();
        if (it != ctx.end() && *it == L'#') {
            pretty_ = true;
            ++it;
        } else if (it != ctx.end() && *it == L'?') {
            ++it;
        }
#if RESULT_HAS_EXCEPTIONS
        if (it != ctx.end() && *it != L'}') {
            throw std::format_error("a result::Diagnosed's format spec is empty, `?` or `#`");
        }
#endif
        return it;
    }

    /** @brief Writes `d` to the output. */
    template <class Context>
    auto format(const result::Diagnosed<T, E, W>& d, Context& ctx) const {
        std::wstring text = std::format(L"{}", d.result());
        if (pretty_ && result::detail::wide_formattable<W>) {
            if constexpr (result::detail::wide_formattable<W>) {
                for (const W& w : d.warnings()) {
                    text += L"\nwarning: ";
                    text += std::format(L"{}", w);
                }
                if (d.dropped_warnings() != 0) {
                    const std::string more = "\n(" + result::detail::count_warnings(d.dropped_warnings()) + " more)";
                    result::detail::append_ascii(text, more);
                }
            }
        } else {
            result::detail::append_warning_count(text, d);
        }
        return std::copy(text.begin(), text.end(), ctx.out());
    }

private:
    bool pretty_ = false;
};

namespace result {
/**
 * @brief Writes a `Diagnosed`'s wide text to a wide stream.
 *
 * @param os the stream.
 * @param d the `Diagnosed`.
 * @return `os`.
 */
template <class Traits, class T, class E, class W>
    requires std::semiregular<std::formatter<Diagnosed<T, E, W>, wchar_t>>
std::basic_ostream<wchar_t, Traits>& operator<<(std::basic_ostream<wchar_t, Traits>& os, const Diagnosed<T, E, W>& d) {
    const std::wstring text = std::format(L"{}", d);
    return os << std::wstring_view(text);
}
} // namespace result
#endif

/// @cond RESULT_STD_SPECIALIZATIONS
// Functions returning `Diagnosed<T, E, W>` that use `co_await` or `co_return` are `Diagnosed`
// coroutines.
template <class T, class E, class W, class... Args>
struct std::coroutine_traits<result::Diagnosed<T, E, W>, Args...> {
    using promise_type = result::detail::TryPromise<result::Diagnosed<T, E, W>>;
};
/// @endcond

#if defined(_MSC_VER) && !defined(__clang__)
#pragma warning(pop)
#endif
