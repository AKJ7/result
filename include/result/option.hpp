/**
 * @file option.hpp
 * @brief Rust's `std::option::Option<T>` for C++20: `result::Option`, `Some` and `None`.
 *
 * @code
 * #include <result/option.hpp>
 *
 * using result::Option, result::Some, result::None;
 *
 * Option<int> port = find_flag(args, "--port")
 *                        .and_then(parse_int)
 *                        .filter([](int p) { return p > 0; });
 *
 * Result<int, Error> p = port.ok_or_else([] { return Error("--port is required"); });
 * @endcode
 *
 * Methods keep Rust's names and meaning, except `and_`, `or_` and `xor_` (`and`, `or` and `xor`
 * are C++ keywords), and follow `Result`'s rules for value categories: on an rvalue the value is
 * moved out, on an lvalue it is passed by reference. `Option` converts to and from
 * `std::optional` implicitly and has `std::optional`'s spellings too, so it can replace one
 * without rewriting the code around it. Unlike `std::optional`, it can hold a reference
 * (`Option<T&>`), which rebinds on assignment.
 *
 * `None` is `std::nullopt`, so it also works with `std::optional`. (X11's headers define a macro
 * named `None`; include them after this header, or `#undef None`.)
 */
#pragma once

// The library's local names (`R`, `E`, ...) can't know the globals of the file that includes it, so
// MSVC's C4459 ("declaration hides global declaration") about them is noise.
#if defined(_MSC_VER) && !defined(__clang__)
#pragma warning(push)
#pragma warning(disable : 4459)
#endif

#include <compare>
#include <concepts>
#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <ranges>
#include <source_location>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

#include "result.hpp"

#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmaybe-uninitialized"
#endif

namespace result {

/** @brief The empty `Option`: Rust's `None`. It is `std::nullopt`, so it empties a `std::optional` too. */
inline constexpr std::nullopt_t None = std::nullopt;

namespace detail {

/**
 * @brief Whether a `T` can be built from a wrapper `W` (an `Option` or a `std::optional`) itself:
 * then converting from `W` would be ambiguous, so `Option<T>` treats `W` as a value. This is
 * `std::optional`'s rule.
 */
template <class T, class W>
concept constructible_from_wrapper =
    !std::is_same_v<std::remove_cv_t<T>, bool> && (std::is_constructible_v<T, W&> || std::is_constructible_v<T, const W&> || std::is_constructible_v<T, W&&> ||
    std::is_constructible_v<T, const W&&> || std::is_convertible_v<W&, T> || std::is_convertible_v<const W&, T> ||
    std::is_convertible_v<W&&, T> || std::is_convertible_v<const W&&, T>);

/**
 * @brief Whether `Option<T>`'s value constructor accepts `U`: not for another `Option` when `T` is
 * `bool`, which would otherwise be built from the `Option`'s `operator bool`.
 */
template <class T, class U>
concept option_value_arg = !(std::is_same_v<std::remove_cv_t<T>, bool> && option_type<U>);

/** @brief What `Option::map` returns for a callback returning `U`: `Unit` for `void`. */
template <class Self, class U>
using option_mapped_t = std::conditional_t<std::is_void_v<U>, Unit, mapped_t<Self, U>>;

} // namespace detail

/**
 * @brief Either a value (`Some`) or nothing (`None`): Rust's `std::option::Option<T>`.
 *
 * `T` may be an lvalue reference, stored as a pointer, which rebinds on assignment (like Rust and
 * C++26's `std::optional<T&>`). Copying, moving and destroying follow `T`: an `Option` of a
 * trivially copyable type is trivially copyable.
 *
 * Methods that would panic in Rust call the panic handler (see `set_panic_handler`).
 *
 * @tparam T the value type; not `void` (use `Unit`), an array, a function or cv-qualified.
 */
template <class T>
class [[nodiscard]] Option {
    static_assert(!std::is_void_v<T>, "Option<void> is not supported: use Option<result::Unit>");
    static_assert(!detail::forbidden_payload<T>,
                  "Option's value type can't be an array, a function, an rvalue reference or cv-qualified");
    static_assert(!std::is_same_v<std::remove_cvref_t<T>, std::nullopt_t> &&
                      !std::is_same_v<std::remove_cvref_t<T>, std::in_place_t>,
                  "Option's value type can't be std::nullopt_t or std::in_place_t");

    using S = detail::stored_t<T>;
    using V = std::remove_reference_t<T>;
    /** @brief What the value is returned as when it is copied or moved out. */
    using Out = std::conditional_t<std::is_reference_v<T>, T, std::remove_cv_t<T>>;

    template <class>
    friend class Option;

public:
    /** @brief The value type, `T`. */
    using value_type = T;

    // --- construction ---------------------------------------------------------------------------

    /** @brief A `None`. */
    constexpr Option() noexcept : none_(), flag_(false) { init_none(); }

    /** @brief A `None`, from `None` or `std::nullopt`. */
    constexpr Option(std::nullopt_t) noexcept : none_(), flag_(false) { // NOLINT(google-explicit-constructor)
        init_none();
    }

    /**
     * @brief A `Some`, with the value built in place from `args`.
     *
     * @param args the value's constructor arguments; one lvalue for a reference.
     */
    template <class... Args>
        requires detail::in_place_constructible<T, Args&&...>
    constexpr explicit Option(std::in_place_t, Args&&... args) noexcept(std::is_nothrow_constructible_v<S, Args&&...> ||
                                                                        std::is_reference_v<T>)
        : flag_(true) {
        detail::construct_payload<T>(std::addressof(val_), std::forward<Args>(args)...);
    }

    /**
     * @brief A `Some` holding `value`, as `std::optional` allows: `Option<int> x = 3;`.
     *
     * For a reference `T`, `value` must be an lvalue it can bind to. Explicit when `value` doesn't
     * convert to `T` implicitly.
     */
    template <class U = std::remove_cv_t<T>>
        requires(!std::is_same_v<std::remove_cvref_t<U>, Option> &&
                 !std::is_same_v<std::remove_cvref_t<U>, std::in_place_t> &&
                 !std::is_same_v<std::remove_cvref_t<U>, std::nullopt_t> && detail::option_value_arg<T, U> &&
                 detail::payload_constructible<T, U &&>)
    constexpr explicit(!detail::payload_convertible<T, U&&>) Option(U&& value) noexcept(
        std::is_nothrow_constructible_v<S, U&&> || std::is_reference_v<T>)
        : flag_(true) {
        detail::construct_payload<T>(std::addressof(val_), std::forward<U>(value));
    }

    /** @brief Converts an `Option<U>`, copying its value. Explicit when `U` doesn't convert implicitly. */
    template <class U>
        requires(!std::is_same_v<U, T> && detail::keeps_lifetime<T, U> &&
                 detail::payload_constructible<T, detail::forward_like_t<const Option<U>&, U>> &&
                 !detail::constructible_from_wrapper<T, Option<U>>)
    constexpr explicit(!detail::payload_convertible<T, detail::forward_like_t<const Option<U>&, U>>)
        Option(const Option<U>& other) noexcept(detail::nothrow_from_payload<T, const Option<U>&, U>())
        : flag_(other.is_some()) {
        if (other.is_some()) {
            detail::construct_payload<T>(std::addressof(val_), Option<U>::value_of(other));
        } else {
            init_none();
        }
    }

    /** @brief Converts an `Option<U>`, moving its value. Explicit when `U` doesn't convert implicitly. */
    template <class U>
        requires(!std::is_same_v<U, T> && detail::keeps_lifetime<T, U> &&
                 detail::payload_constructible<T, detail::forward_like_t<Option<U>&&, U>> &&
                 !detail::constructible_from_wrapper<T, Option<U>>)
    constexpr explicit(!detail::payload_convertible<T, detail::forward_like_t<Option<U>&&, U>>)
        Option(Option<U>&& other) noexcept(detail::nothrow_from_payload<T, Option<U>&&, U>())
        : flag_(other.is_some()) {
        if (other.is_some()) {
            detail::construct_payload<T>(std::addressof(val_), Option<U>::value_of(std::move(other)));
        } else {
            init_none();
        }
    }

    /** @brief Converts a `std::optional<U>`, copying its value. Implicit when `U` converts implicitly. */
    template <class U>
        requires(!std::is_reference_v<T> && std::is_constructible_v<T, const U&> &&
                 !detail::constructible_from_wrapper<T, std::optional<U>>)
    constexpr explicit(!std::is_convertible_v<const U&, T>) Option(const std::optional<U>& other) noexcept(
        std::is_nothrow_constructible_v<T, const U&>)
        : flag_(other.has_value()) {
        if (other.has_value()) {
            std::construct_at(std::addressof(val_), *other);
        } else {
            init_none();
        }
    }

    /** @brief Converts a `std::optional<U>`, moving its value. Implicit when `U` converts implicitly. */
    template <class U>
        requires(!std::is_reference_v<T> && std::is_constructible_v<T, U &&> &&
                 !detail::constructible_from_wrapper<T, std::optional<U>>)
    constexpr explicit(!std::is_convertible_v<U&&, T>) Option(std::optional<U>&& other) noexcept(
        std::is_nothrow_constructible_v<T, U&&>)
        : flag_(other.has_value()) {
        if (other.has_value()) {
            std::construct_at(std::addressof(val_), *std::move(other));
        } else {
            init_none();
        }
    }

    /** @brief Copies `other`. Trivial when `T` is trivially copyable. */
    constexpr Option(const Option&)
        requires detail::trivially_copy_constructible_pair<S, detail::Empty>
    = default;

    /** @brief Copies `other`. */
    constexpr Option(const Option& other) noexcept(std::is_nothrow_copy_constructible_v<S>)
        requires detail::copy_constructible_pair<S, detail::Empty>
: flag_(other.is_some()) {
        if (is_some()) {
            std::construct_at(std::addressof(val_), other.val_);
        }
    }

    /** @brief Moves `other`, which stays `Some` with a moved-from value. Trivial when `T` is. */
    constexpr Option(Option&&)
        requires detail::trivially_move_constructible_pair<S, detail::Empty>
    = default;

    /** @brief Moves `other`, which stays `Some` with a moved-from value. */
    constexpr Option(Option&& other) noexcept(std::is_nothrow_move_constructible_v<S>)
        requires detail::move_constructible_pair<S, detail::Empty>
: flag_(other.is_some()) {
        if (is_some()) {
            std::construct_at(std::addressof(val_), std::move(other.val_));
        }
    }

    /** @brief Copies `other` over this. Trivial when `T` is trivially copyable. */
    constexpr Option& operator=(const Option&)
        requires detail::trivially_copy_assignable_pair<S, detail::Empty>
    = default;

    /** @brief Copies `other` over this. */
    constexpr Option& operator=(const Option& other) noexcept(std::is_nothrow_copy_constructible_v<S> &&
                                                              std::is_nothrow_copy_assignable_v<S>)
        requires detail::copy_assignable_pair<S, detail::Empty>
    {
        assign_from(other);
        return *this;
    }

    /** @brief Moves `other` over this. Trivial when `T` is trivially movable. */
    constexpr Option& operator=(Option&&)
        requires detail::trivially_move_assignable_pair<S, detail::Empty>
    = default;

    /** @brief Moves `other` over this. */
    constexpr Option& operator=(Option&& other) noexcept(std::is_nothrow_move_constructible_v<S> &&
                                                         std::is_nothrow_move_assignable_v<S>)
        requires detail::move_assignable_pair<S, detail::Empty>
    {
        assign_from(std::move(other));
        return *this;
    }

    /** @brief Makes this `None`: `opt = None;`. */
    constexpr Option& operator=(std::nullopt_t) noexcept {
        reset();
        return *this;
    }

    /**
     * @brief Makes this `Some(value)`. For a reference `T`, rebinds to `value`.
     */
    template <class U = std::remove_cv_t<T>>
        requires(!std::is_same_v<std::remove_cvref_t<U>, Option> &&
                 !std::is_same_v<std::remove_cvref_t<U>, std::nullopt_t> && detail::payload_constructible<T, U &&>)
    constexpr Option& operator=(U&& value) noexcept(
        std::is_nothrow_constructible_v<T, U&&> &&
        (std::is_reference_v<T> || !std::is_assignable_v<T&, U&&> || std::is_nothrow_assignable_v<T&, U&&>)) {
        if constexpr (!std::is_reference_v<T> && std::is_assignable_v<T&, U&&>) {
            if (is_some()) {
                val_ = std::forward<U>(value);
                return *this;
            }
        }
        reset();
        detail::construct_payload<T>(std::addressof(val_), std::forward<U>(value));
        set_some();
        return *this;
    }

    /** @brief Destroys the value. Trivial when `T` is trivially destructible. */
    constexpr ~Option()
        requires detail::trivially_destructible_pair<S, detail::Empty>
    = default;

    /** @brief Destroys the value. */
    constexpr ~Option() { reset(); }

    /** @brief Exchanges the contents of two `Option`s. */
    constexpr void swap(Option& other) noexcept(std::is_nothrow_move_constructible_v<Option> &&
                                                std::is_nothrow_move_assignable_v<Option>) {
        Option tmp(std::move(other));
        other = std::move(*this);
        *this = std::move(tmp);
    }

    /** @brief Exchanges the contents of two `Option`s. */
    friend constexpr void swap(Option& a, Option& b) noexcept(noexcept(a.swap(b))) { a.swap(b); }

    /** @brief A copy, to start a chain of moving methods from an lvalue: `opt.clone().map(f)`. */
    [[nodiscard]] constexpr Option clone() const& noexcept(std::is_nothrow_copy_constructible_v<Option>)
        requires std::is_copy_constructible_v<S>
    {
        return *this;
    }

    // --- querying -------------------------------------------------------------------------------

    /** @brief Whether this is a `Some`. */
    [[nodiscard]] constexpr bool is_some() const noexcept {
        if constexpr (niche_) {
            return !detail::niche_is_empty<T>(val_);
        } else {
            return flag_.value;
        }
    }

    /** @brief Whether this is `None`. */
    [[nodiscard]] constexpr bool is_none() const noexcept { return !is_some(); }

    /** @brief `std::optional`'s spelling of `is_some()`. */
    [[nodiscard]] constexpr bool has_value() const noexcept { return is_some(); }

    /** @brief `is_some()`, for `if (opt)`. */
    constexpr explicit operator bool() const noexcept { return is_some(); }

    /**
     * @brief Whether this is a `Some` whose value matches a predicate.
     *
     * @param f the predicate, given the value as this `Option` is accessed.
     * @return `f(value)` for a `Some`, `false` for `None`.
     */
    ///@{
    template <class Fn>
    [[nodiscard]] constexpr bool is_some_and(Fn&& f) & {
        return is_some() && static_cast<bool>(std::invoke(std::forward<Fn>(f), value_of(*this)));
    }
    template <class Fn>
    [[nodiscard]] constexpr bool is_some_and(Fn&& f) const& {
        return is_some() && static_cast<bool>(std::invoke(std::forward<Fn>(f), value_of(*this)));
    }
    template <class Fn>
    [[nodiscard]] constexpr bool is_some_and(Fn&& f) && {
        return is_some() && static_cast<bool>(std::invoke(std::forward<Fn>(f), value_of(std::move(*this))));
    }
    template <class Fn>
    [[nodiscard]] constexpr bool is_some_and(Fn&& f) const&& {
        return is_some() && static_cast<bool>(std::invoke(std::forward<Fn>(f), value_of(std::move(*this))));
    }
    ///@}

    /**
     * @brief Whether this is `None`, or a `Some` whose value matches a predicate.
     *
     * @param f the predicate, given the value as this `Option` is accessed.
     * @return `true` for `None`, `f(value)` for a `Some`.
     */
    ///@{
    template <class Fn>
    [[nodiscard]] constexpr bool is_none_or(Fn&& f) & {
        return !is_some() || static_cast<bool>(std::invoke(std::forward<Fn>(f), value_of(*this)));
    }
    template <class Fn>
    [[nodiscard]] constexpr bool is_none_or(Fn&& f) const& {
        return !is_some() || static_cast<bool>(std::invoke(std::forward<Fn>(f), value_of(*this)));
    }
    template <class Fn>
    [[nodiscard]] constexpr bool is_none_or(Fn&& f) && {
        return !is_some() || static_cast<bool>(std::invoke(std::forward<Fn>(f), value_of(std::move(*this))));
    }
    template <class Fn>
    [[nodiscard]] constexpr bool is_none_or(Fn&& f) const&& {
        return !is_some() || static_cast<bool>(std::invoke(std::forward<Fn>(f), value_of(std::move(*this))));
    }
    ///@}

    // --- references -----------------------------------------------------------------------------

    /** @brief An `Option` of a `const` reference to the value: Rust's `as_ref()`. */
    ///@{
    [[nodiscard]] constexpr Option<const V&> as_ref() const& noexcept {
        return is_some() ? Option<const V&>(std::in_place, value_of(*this)) : Option<const V&>();
    }
    void as_ref() const&& = delete;
    ///@}

    /** @brief An `Option` of a mutable reference to the value: Rust's `as_mut()`. */
    ///@{
    [[nodiscard]] constexpr Option<V&> as_mut() & noexcept {
        return is_some() ? Option<V&>(std::in_place, value_of(*this)) : Option<V&>();
    }
    void as_mut() && = delete;
    ///@}

    /**
     * @brief An `Option` of what the value dereferences to, read-only: Rust's `as_deref()`
     * (`Option<std::string>` gives `Option<std::string_view>`). See `deref_traits`.
     */
    ///@{
    template <class W = std::remove_cv_t<V>>
        requires detail::derefable<W>
    [[nodiscard]] constexpr auto as_deref() const& {
        using D = decltype(deref_traits<W>::deref(std::declval<const W&>()));
        return is_some() ? Option<D>(std::in_place, deref_traits<W>::deref(static_cast<const W&>(value_of(*this))))
                     : Option<D>();
    }
    void as_deref() const&& = delete;
    ///@}

    /** @brief An `Option` of what the value dereferences to, mutably: Rust's `as_deref_mut()`. */
    ///@{
    template <class W = V>
        requires(!std::is_const_v<W> && detail::derefable_mut<W>)
    [[nodiscard]] constexpr auto as_deref_mut() & {
        using D = decltype(deref_traits<W>::deref(std::declval<W&>()));
        return is_some() ? Option<D>(std::in_place, deref_traits<W>::deref(static_cast<W&>(value_of(*this))))
                     : Option<D>();
    }
    void as_deref_mut() && = delete;
    ///@}

    // --- extracting the value -------------------------------------------------------------------

    /**
     * @brief The value; panics with `msg` on `None`.
     *
     * @param msg what was expected, the whole panic message (as in Rust).
     * @param location the caller's location, for the panic message.
     * @return the value: a reference from an lvalue, moved out of an rvalue.
     */
    ///@{
    constexpr detail::extract_t<Option&, T> expect(std::string_view msg,
                                                   std::source_location location = std::source_location::current()) & {
        return expect_impl(*this, msg, location);
    }
    constexpr detail::extract_t<const Option&, T> expect(
        std::string_view msg, std::source_location location = std::source_location::current()) const& {
        return expect_impl(*this, msg, location);
    }
    constexpr detail::extract_t<Option&&, T> expect(std::string_view msg,
                                                    std::source_location location = std::source_location::current()) && {
        return expect_impl(std::move(*this), msg, location);
    }
    constexpr detail::extract_t<const Option&&, T> expect(
        std::string_view msg, std::source_location location = std::source_location::current()) const&& {
        return expect_impl(std::move(*this), msg, location);
    }
    ///@}

    /**
     * @brief The value; panics on `None` with ``called `Option::unwrap()` on a `None` value``.
     *
     * @param location the caller's location, for the panic message.
     * @return the value: a reference from an lvalue, moved out of an rvalue.
     */
    ///@{
    constexpr detail::extract_t<Option&, T> unwrap(std::source_location location = std::source_location::current()) & {
        return expect_impl(*this, unwrap_message, location);
    }
    constexpr detail::extract_t<const Option&, T> unwrap(
        std::source_location location = std::source_location::current()) const& {
        return expect_impl(*this, unwrap_message, location);
    }
    constexpr detail::extract_t<Option&&, T> unwrap(std::source_location location = std::source_location::current()) && {
        return expect_impl(std::move(*this), unwrap_message, location);
    }
    constexpr detail::extract_t<const Option&&, T> unwrap(
        std::source_location location = std::source_location::current()) const&& {
        return expect_impl(std::move(*this), unwrap_message, location);
    }
    ///@}

    /** @brief `std::optional`'s spelling of `unwrap()`; panics instead of throwing `bad_optional_access`. */
    ///@{
    constexpr detail::extract_t<Option&, T> value(std::source_location location = std::source_location::current()) & {
        return expect_impl(*this, unwrap_message, location);
    }
    constexpr detail::extract_t<const Option&, T> value(
        std::source_location location = std::source_location::current()) const& {
        return expect_impl(*this, unwrap_message, location);
    }
    constexpr detail::extract_t<Option&&, T> value(std::source_location location = std::source_location::current()) && {
        return expect_impl(std::move(*this), unwrap_message, location);
    }
    constexpr detail::extract_t<const Option&&, T> value(
        std::source_location location = std::source_location::current()) const&& {
        return expect_impl(std::move(*this), unwrap_message, location);
    }
    ///@}

    /**
     * @brief The value, without checking that there is one.
     *
     * Undefined behaviour on `None`; builds without `NDEBUG` check it and panic.
     *
     * @param location the caller's location, for the debug check.
     * @return the value, like `unwrap()`.
     */
    ///@{
    constexpr detail::extract_t<Option&, T> unwrap_unchecked(
        std::source_location location = std::source_location::current()) & {
        return unchecked_impl(*this, location);
    }
    constexpr detail::extract_t<const Option&, T> unwrap_unchecked(
        std::source_location location = std::source_location::current()) const& {
        return unchecked_impl(*this, location);
    }
    constexpr detail::extract_t<Option&&, T> unwrap_unchecked(
        std::source_location location = std::source_location::current()) && {
        return unchecked_impl(std::move(*this), location);
    }
    constexpr detail::extract_t<const Option&&, T> unwrap_unchecked(
        std::source_location location = std::source_location::current()) const&& {
        return unchecked_impl(std::move(*this), location);
    }
    ///@}

    /** @brief `std::optional`'s unchecked access: `unwrap_unchecked()`, checked without `NDEBUG`. */
    ///@{
    constexpr detail::extract_t<Option&, T> operator*() & {
        return unchecked_impl(*this, std::source_location::current());
    }
    constexpr detail::extract_t<const Option&, T> operator*() const& {
        return unchecked_impl(*this, std::source_location::current());
    }
    constexpr detail::extract_t<Option&&, T> operator*() && {
        return unchecked_impl(std::move(*this), std::source_location::current());
    }
    constexpr detail::extract_t<const Option&&, T> operator*() const&& {
        return unchecked_impl(std::move(*this), std::source_location::current());
    }
    ///@}

    /** @brief `std::optional`'s member access to the value, unchecked like `operator*`. */
    ///@{
    constexpr V* operator->() noexcept(false) { return std::addressof(unchecked_impl(*this, std::source_location::current())); }
    constexpr const V* operator->() const noexcept(false) {
        return std::addressof(unchecked_impl(*this, std::source_location::current()));
    }
    ///@}

    /**
     * @brief The value, or `fallback` for `None`.
     *
     * @param fallback evaluated even for a `Some`; use `unwrap_or_else` to compute it lazily.
     * @return the value (copied from an lvalue, moved from an rvalue) or `fallback`.
     */
    ///@{
    template <class U>
        requires detail::payload_constructible<T, U&&> && (std::is_reference_v<T> || std::is_copy_constructible_v<T>)
    [[nodiscard]] constexpr Out unwrap_or(U&& fallback) const& noexcept(
        detail::nothrow_from_payload<Out, const Option&, T>() && std::is_nothrow_constructible_v<Out, U&&>) {
        return is_some() ? Out(value_of(*this)) : static_cast<Out>(std::forward<U>(fallback));
    }
    template <class U>
        requires detail::payload_constructible<T, U&&>
    [[nodiscard]] constexpr Out unwrap_or(U&& fallback) && noexcept(detail::nothrow_from_payload<Out, Option&&, T>() &&
                                                                     std::is_nothrow_constructible_v<Out, U&&>) {
        if (is_some()) {
            return value_of(std::move(*this));
        }
        return static_cast<Out>(std::forward<U>(fallback));
    }
    ///@}

    /** @brief `std::optional`'s spelling of `unwrap_or()`. */
    ///@{
    template <class U>
    [[nodiscard]] constexpr auto value_or(U&& fallback) const& noexcept(noexcept(this->unwrap_or(std::forward<U>(fallback))))
        -> decltype(this->unwrap_or(std::forward<U>(fallback))) {
        return unwrap_or(std::forward<U>(fallback));
    }
    template <class U>
    [[nodiscard]] constexpr auto value_or(U&& fallback) && noexcept(
        noexcept(std::move(*this).unwrap_or(std::forward<U>(fallback))))
        -> decltype(std::move(*this).unwrap_or(std::forward<U>(fallback))) {
        return std::move(*this).unwrap_or(std::forward<U>(fallback));
    }
    ///@}

    /**
     * @brief The value, or `f()` for `None`.
     *
     * @param f called only for `None`; returns something convertible to `T`.
     * @return the value (copied from an lvalue, moved from an rvalue) or `f()`.
     */
    ///@{
    template <class Fn>
        requires std::is_invocable_v<Fn>
    [[nodiscard]] constexpr Out unwrap_or_else(Fn&& f) const& {
        if (is_some()) {
            return value_of(*this);
        }
        return std::invoke(std::forward<Fn>(f));
    }
    template <class Fn>
        requires std::is_invocable_v<Fn>
    [[nodiscard]] constexpr Out unwrap_or_else(Fn&& f) && {
        if (is_some()) {
            return value_of(std::move(*this));
        }
        return std::invoke(std::forward<Fn>(f));
    }
    ///@}

    /** @brief The value, or `T{}` for `None`. */
    ///@{
    [[nodiscard]] constexpr std::remove_cv_t<T> unwrap_or_default() const& noexcept(
        detail::nothrow_from_payload<std::remove_cv_t<T>, const Option&, T>() &&
        std::is_nothrow_default_constructible_v<std::remove_cv_t<T>>)
        requires(!std::is_reference_v<T> && std::default_initializable<T> && std::is_copy_constructible_v<T>)
    {
        return is_some() ? std::remove_cv_t<T>(value_of(*this)) : std::remove_cv_t<T>{};
    }
    [[nodiscard]] constexpr std::remove_cv_t<T> unwrap_or_default() && noexcept(
        detail::nothrow_from_payload<std::remove_cv_t<T>, Option&&, T>() &&
        std::is_nothrow_default_constructible_v<std::remove_cv_t<T>>)
        requires(!std::is_reference_v<T> && std::default_initializable<T>)
    {
        return is_some() ? std::remove_cv_t<T>(value_of(std::move(*this))) : std::remove_cv_t<T>{};
    }
    ///@}

    // --- transforming ---------------------------------------------------------------------------

    /**
     * @brief Applies `f` to the value of a `Some`: Rust's `map()`.
     *
     * @param f called with the value as this `Option` is accessed, only for a `Some`. A `void`
     * result gives `Option<Unit>`.
     * @return `Option<U>` with `U` what `f` returns.
     */
    ///@{
    template <class Fn>
        requires std::is_invocable_v<Fn, detail::forward_like_t<Option&, T>>
    constexpr auto map(Fn&& f) & {
        return map_impl(*this, std::forward<Fn>(f));
    }
    template <class Fn>
        requires std::is_invocable_v<Fn, detail::forward_like_t<const Option&, T>>
    constexpr auto map(Fn&& f) const& {
        return map_impl(*this, std::forward<Fn>(f));
    }
    template <class Fn>
        requires std::is_invocable_v<Fn, detail::forward_like_t<Option&&, T>>
    constexpr auto map(Fn&& f) && {
        return map_impl(std::move(*this), std::forward<Fn>(f));
    }
    template <class Fn>
        requires std::is_invocable_v<Fn, detail::forward_like_t<const Option&&, T>>
    constexpr auto map(Fn&& f) const&& {
        return map_impl(std::move(*this), std::forward<Fn>(f));
    }
    ///@}

    /** @brief `std::optional`'s spelling of `map()`. */
    ///@{
    template <class Fn>
    constexpr auto transform(Fn&& f) & -> decltype(this->map(std::forward<Fn>(f))) {
        return map(std::forward<Fn>(f));
    }
    template <class Fn>
    constexpr auto transform(Fn&& f) const& -> decltype(this->map(std::forward<Fn>(f))) {
        return map(std::forward<Fn>(f));
    }
    template <class Fn>
    constexpr auto transform(Fn&& f) && -> decltype(std::move(*this).map(std::forward<Fn>(f))) {
        return std::move(*this).map(std::forward<Fn>(f));
    }
    ///@}

    /**
     * @brief Calls `f` with a `const` reference to the value of a `Some`: Rust's `inspect()`.
     *
     * @return this `Option` (a reference to an lvalue, moved from an rvalue).
     */
    ///@{
    template <class Fn>
        requires std::is_invocable_v<Fn, const V&>
    constexpr Option& inspect(Fn&& f) & {
        inspect_impl(std::forward<Fn>(f));
        return *this;
    }
    template <class Fn>
        requires std::is_invocable_v<Fn, const V&>
    constexpr const Option& inspect(Fn&& f) const& {
        inspect_impl(std::forward<Fn>(f));
        return *this;
    }
    template <class Fn>
        requires std::is_invocable_v<Fn, const V&>
    constexpr Option inspect(Fn&& f) && {
        inspect_impl(std::forward<Fn>(f));
        return std::move(*this);
    }
    ///@}

    /**
     * @brief `f(value)` for a `Some`, `fallback` for `None`: Rust's `map_or()`.
     *
     * @param fallback the result for `None`; evaluated even for a `Some`.
     * @param f called with the value, only for a `Some`.
     * @return `f(value)` or `fallback`, as `fallback`'s type.
     */
    ///@{
    template <class U, class Fn>
    [[nodiscard]] constexpr std::remove_cvref_t<U> map_or(U&& fallback, Fn&& f) & {
        return is_some() ? std::remove_cvref_t<U>(std::invoke(std::forward<Fn>(f), value_of(*this)))
                     : std::remove_cvref_t<U>(std::forward<U>(fallback));
    }
    template <class U, class Fn>
    [[nodiscard]] constexpr std::remove_cvref_t<U> map_or(U&& fallback, Fn&& f) const& {
        return is_some() ? std::remove_cvref_t<U>(std::invoke(std::forward<Fn>(f), value_of(*this)))
                     : std::remove_cvref_t<U>(std::forward<U>(fallback));
    }
    template <class U, class Fn>
    [[nodiscard]] constexpr std::remove_cvref_t<U> map_or(U&& fallback, Fn&& f) && {
        return is_some() ? std::remove_cvref_t<U>(std::invoke(std::forward<Fn>(f), value_of(std::move(*this))))
                     : std::remove_cvref_t<U>(std::forward<U>(fallback));
    }
    ///@}

    /**
     * @brief `f(value)` for a `Some`, `fallback()` for `None`: Rust's `map_or_else()`.
     *
     * @param fallback called with no arguments, only for `None`.
     * @param f called with the value, only for a `Some`.
     * @return what `f` returns (`fallback`'s result converted to it).
     */
    ///@{
    template <class D, class Fn>
        requires std::is_invocable_v<D> && std::is_invocable_v<Fn, detail::forward_like_t<const Option&, T>>
    [[nodiscard]] constexpr auto map_or_else(D&& fallback, Fn&& f) const& {
        using U = std::remove_cvref_t<std::invoke_result_t<Fn, detail::forward_like_t<const Option&, T>>>;
        if (is_some()) {
            return static_cast<U>(std::invoke(std::forward<Fn>(f), value_of(*this)));
        }
        return static_cast<U>(std::invoke(std::forward<D>(fallback)));
    }
    template <class D, class Fn>
        requires std::is_invocable_v<D> && std::is_invocable_v<Fn, detail::forward_like_t<Option&&, T>>
    [[nodiscard]] constexpr auto map_or_else(D&& fallback, Fn&& f) && {
        using U = std::remove_cvref_t<std::invoke_result_t<Fn, detail::forward_like_t<Option&&, T>>>;
        if (is_some()) {
            return static_cast<U>(std::invoke(std::forward<Fn>(f), value_of(std::move(*this))));
        }
        return static_cast<U>(std::invoke(std::forward<D>(fallback)));
    }
    ///@}

    /** @brief `f(value)` for a `Some`, a value-initialized result for `None`: Rust's `map_or_default()`. */
    ///@{
    template <class Fn>
        requires std::is_invocable_v<Fn, detail::forward_like_t<const Option&, T>>
    [[nodiscard]] constexpr auto map_or_default(Fn&& f) const& {
        using U = std::remove_cvref_t<std::invoke_result_t<Fn, detail::forward_like_t<const Option&, T>>>;
        return is_some() ? static_cast<U>(std::invoke(std::forward<Fn>(f), value_of(*this))) : U{};
    }
    template <class Fn>
        requires std::is_invocable_v<Fn, detail::forward_like_t<Option&&, T>>
    [[nodiscard]] constexpr auto map_or_default(Fn&& f) && {
        using U = std::remove_cvref_t<std::invoke_result_t<Fn, detail::forward_like_t<Option&&, T>>>;
        return is_some() ? static_cast<U>(std::invoke(std::forward<Fn>(f), value_of(std::move(*this)))) : U{};
    }
    ///@}

    /**
     * @brief `Ok(value)` for a `Some`, `Err(error)` for `None`: Rust's `ok_or()`.
     *
     * @param error the error; evaluated even for a `Some`.
     * @return `Result<T, G>`.
     */
    ///@{
    template <class G>
    [[nodiscard]] constexpr Result<T, std::unwrap_ref_decay_t<G>> ok_or(G&& error) const& noexcept(
        detail::nothrow_from_payload<T, const Option&, T>() && std::is_nothrow_constructible_v<std::unwrap_ref_decay_t<G>, G&&> &&
        detail::nothrow_error_constructible<std::unwrap_ref_decay_t<G>, std::unwrap_ref_decay_t<G>&&>()) {
        using R = Result<T, std::unwrap_ref_decay_t<G>>;
        return is_some() ? R(in_place_ok, value_of(*this)) : R(Err(std::forward<G>(error)));
    }
    template <class G>
    [[nodiscard]] constexpr Result<T, std::unwrap_ref_decay_t<G>> ok_or(G&& error) && noexcept(
        detail::nothrow_from_payload<T, Option&&, T>() && std::is_nothrow_constructible_v<std::unwrap_ref_decay_t<G>, G&&> &&
        detail::nothrow_error_constructible<std::unwrap_ref_decay_t<G>, std::unwrap_ref_decay_t<G>&&>()) {
        using R = Result<T, std::unwrap_ref_decay_t<G>>;
        return is_some() ? R(in_place_ok, value_of(std::move(*this))) : R(Err(std::forward<G>(error)));
    }
    ///@}

    /**
     * @brief `Ok(value)` for a `Some`, `Err(f())` for `None`: Rust's `ok_or_else()`.
     *
     * @param f called only for `None`; returns the error.
     * @return `Result<T, G>` with `G` what `f` returns.
     */
    ///@{
    template <class Fn>
        requires std::is_invocable_v<Fn>
    [[nodiscard]] constexpr auto ok_or_else(Fn&& f) const& {
        using R = Result<T, std::remove_cvref_t<std::invoke_result_t<Fn>>>;
        return is_some() ? R(in_place_ok, value_of(*this)) : R(in_place_err, std::invoke(std::forward<Fn>(f)));
    }
    template <class Fn>
        requires std::is_invocable_v<Fn>
    [[nodiscard]] constexpr auto ok_or_else(Fn&& f) && {
        using R = Result<T, std::remove_cvref_t<std::invoke_result_t<Fn>>>;
        return is_some() ? R(in_place_ok, value_of(std::move(*this))) : R(in_place_err, std::invoke(std::forward<Fn>(f)));
    }
    ///@}

    /**
     * @brief `None` if this is `None`, otherwise `other`: Rust's `and()`.
     *
     * @param other the result for a `Some`; evaluated even for `None`.
     * @return `other` or `None`.
     */
    template <class U>
    [[nodiscard]] constexpr Option<U> and_(Option<U> other) const noexcept(std::is_nothrow_move_constructible_v<Option<U>>) {
        return is_some() ? std::move(other) : Option<U>();
    }

    /**
     * @brief `f(value)` for a `Some`, `None` otherwise: Rust's `and_then()`.
     *
     * @param f called with the value (as this `Option` is accessed), only for a `Some`; returns an
     * `Option`.
     * @return what `f` returns, or `None`.
     */
    ///@{
    template <class Fn>
        requires std::is_invocable_v<Fn, detail::forward_like_t<Option&, T>>
    constexpr auto and_then(Fn&& f) & {
        return and_then_impl(*this, std::forward<Fn>(f));
    }
    template <class Fn>
        requires std::is_invocable_v<Fn, detail::forward_like_t<const Option&, T>>
    constexpr auto and_then(Fn&& f) const& {
        return and_then_impl(*this, std::forward<Fn>(f));
    }
    template <class Fn>
        requires std::is_invocable_v<Fn, detail::forward_like_t<Option&&, T>>
    constexpr auto and_then(Fn&& f) && {
        return and_then_impl(std::move(*this), std::forward<Fn>(f));
    }
    template <class Fn>
        requires std::is_invocable_v<Fn, detail::forward_like_t<const Option&&, T>>
    constexpr auto and_then(Fn&& f) const&& {
        return and_then_impl(std::move(*this), std::forward<Fn>(f));
    }
    ///@}

    /**
     * @brief This `Some` if its value matches `pred`, otherwise `None`: Rust's `filter()`.
     *
     * @param pred called with a `const` reference to the value, only for a `Some`.
     * @return a copy (from an lvalue) or this `Option` moved (from an rvalue), or `None`.
     */
    ///@{
    template <class Fn>
        requires std::is_invocable_v<Fn, const V&> && std::is_copy_constructible_v<S>
    [[nodiscard]] constexpr Option filter(Fn&& pred) const& {
        if (is_some() && static_cast<bool>(std::invoke(std::forward<Fn>(pred), std::as_const(value_of(*this))))) {
            return *this;
        }
        return Option();
    }
    template <class Fn>
        requires std::is_invocable_v<Fn, const V&>
    [[nodiscard]] constexpr Option filter(Fn&& pred) && {
        if (is_some() && static_cast<bool>(std::invoke(std::forward<Fn>(pred), std::as_const(value_of(*this))))) {
            return std::move(*this);
        }
        return Option();
    }
    ///@}

    /**
     * @brief Runs a check that can fail on the value, and keeps the value: `filter` whose check
     * may also be an `Option`-returning step.
     *
     * @code
     * Option<User> u = find_user(id).and_also([](const User& u) { return u.account(); });   // Option<Account>
     * @endcode
     *
     * @param f called with the value (`T&` on a non-`const` lvalue, otherwise `const T&`), only for
     * a `Some`. It returns an `Option<U>` (whose value is dropped) or a `bool`.
     * @return a copy of this `Option` (from an lvalue) or this `Option` moved (from an rvalue), or
     * `None` when `f` returned `None` or `false`.
     */
    ///@{
    template <class Fn>
        requires std::is_invocable_v<Fn, V&> && std::is_copy_constructible_v<S>
    [[nodiscard]] constexpr Option and_also(Fn&& f) & {
        return and_also_impl<V&>(*this, std::forward<Fn>(f));
    }
    template <class Fn>
        requires std::is_invocable_v<Fn, const V&> && std::is_copy_constructible_v<S>
    [[nodiscard]] constexpr Option and_also(Fn&& f) const& {
        return and_also_impl<const V&>(*this, std::forward<Fn>(f));
    }
    template <class Fn>
        requires std::is_invocable_v<Fn, const V&>
    [[nodiscard]] constexpr Option and_also(Fn&& f) && {
        return and_also_impl<const V&>(std::move(*this), std::forward<Fn>(f));
    }
    ///@}

    /**
     * @brief This `Some`, or `other` for `None`: Rust's `or()`.
     *
     * @param other the result for `None`; evaluated even for a `Some`.
     */
    ///@{
    [[nodiscard]] constexpr Option or_(Option other) const& noexcept(std::is_nothrow_copy_constructible_v<Option>)
        requires std::is_copy_constructible_v<S>
    {
        return is_some() ? *this : other;
    }
    [[nodiscard]] constexpr Option or_(Option other) && noexcept(std::is_nothrow_move_constructible_v<Option>) {
        return is_some() ? std::move(*this) : std::move(other);
    }
    ///@}

    /**
     * @brief This `Some`, or `f()` for `None`: Rust's `or_else()`.
     *
     * @param f called only for `None`; returns an `Option<T>`.
     */
    ///@{
    template <class Fn>
        requires std::is_invocable_v<Fn> && std::is_copy_constructible_v<S>
    [[nodiscard]] constexpr Option or_else(Fn&& f) const& {
        if (is_some()) {
            return *this;
        }
        return static_cast<Option>(std::invoke(std::forward<Fn>(f)));
    }
    template <class Fn>
        requires std::is_invocable_v<Fn>
    [[nodiscard]] constexpr Option or_else(Fn&& f) && {
        if (is_some()) {
            return std::move(*this);
        }
        return static_cast<Option>(std::invoke(std::forward<Fn>(f)));
    }
    ///@}

    /**
     * @brief The one `Some` of this and `other`, or `None` when both or neither are: Rust's
     * `xor()`, named `xor_` because `xor` is a C++ keyword.
     */
    ///@{
    [[nodiscard]] constexpr Option xor_(Option other) const& noexcept(std::is_nothrow_copy_constructible_v<Option> &&
                                                                       std::is_nothrow_move_constructible_v<Option>)
        requires std::is_copy_constructible_v<S>
    {
        if (is_some() && !other.is_some()) {
            return *this;
        }
        return !is_some() && other.is_some() ? std::move(other) : Option();
    }
    [[nodiscard]] constexpr Option xor_(Option other) && noexcept(std::is_nothrow_move_constructible_v<Option>) {
        if (is_some() && !other.is_some()) {
            return std::move(*this);
        }
        return !is_some() && other.is_some() ? std::move(other) : Option();
    }
    ///@}

    /**
     * @brief `Some(pair(value, other_value))` when both are `Some`: Rust's `zip()`.
     *
     * @param other the other `Option`.
     * @return `Option<std::pair<T, U>>`, or `None`.
     */
    ///@{
    template <class U>
    [[nodiscard]] constexpr Option<std::pair<Out, U>> zip(Option<U> other) const& noexcept(
        std::is_nothrow_constructible_v<std::pair<Out, U>, detail::forward_like_t<const Option&, T>,
                                        detail::forward_like_t<Option<U>&&, U>>) {
        using P = std::pair<Out, U>;
        if (is_some() && other.is_some()) {
            return Option<P>(std::in_place, value_of(*this), Option<U>::value_of(std::move(other)));
        }
        return Option<P>();
    }
    template <class U>
    [[nodiscard]] constexpr Option<std::pair<Out, U>> zip(Option<U> other) && noexcept(
        std::is_nothrow_constructible_v<std::pair<Out, U>, detail::forward_like_t<Option&&, T>,
                                        detail::forward_like_t<Option<U>&&, U>>) {
        using P = std::pair<Out, U>;
        if (is_some() && other.is_some()) {
            return Option<P>(std::in_place, value_of(std::move(*this)), Option<U>::value_of(std::move(other)));
        }
        return Option<P>();
    }
    ///@}

    /**
     * @brief `Some(f(value, other_value))` when both are `Some`: Rust's `zip_with()`.
     *
     * @param other the other `Option`.
     * @param f called with both values, only when both are `Some`.
     */
    ///@{
    template <class U, class Fn>
    [[nodiscard]] constexpr auto zip_with(Option<U> other, Fn&& f) const& {
        return zip(std::move(other)).map([&f](auto&& p) {
            return std::invoke(std::forward<Fn>(f), std::forward<decltype(p)>(p).first,
                               std::forward<decltype(p)>(p).second);
        });
    }
    template <class U, class Fn>
    [[nodiscard]] constexpr auto zip_with(Option<U> other, Fn&& f) && {
        return std::move(*this).zip(std::move(other)).map([&f](auto&& p) {
            return std::invoke(std::forward<Fn>(f), std::forward<decltype(p)>(p).first,
                               std::forward<decltype(p)>(p).second);
        });
    }
    ///@}

    /**
     * @brief Splits an `Option<std::pair<A, B>>` into a pair of `Option`s: Rust's `unzip()`.
     *
     * @return `pair(Some(a), Some(b))`, or `pair(None, None)`.
     */
    ///@{
    [[nodiscard]] constexpr auto unzip() const&
        requires requires { typename V::first_type; typename V::second_type; }
    {
        using R = std::pair<Option<typename V::first_type>, Option<typename V::second_type>>;
        if (!is_some()) {
            return R();
        }
        const V& p = value_of(*this);
        return R(Option<typename V::first_type>(std::in_place, p.first),
                 Option<typename V::second_type>(std::in_place, p.second));
    }
    [[nodiscard]] constexpr auto unzip() &&
        requires requires { typename V::first_type; typename V::second_type; }
    {
        using R = std::pair<Option<typename V::first_type>, Option<typename V::second_type>>;
        if (!is_some()) {
            return R();
        }
        auto&& p = value_of(std::move(*this));
        return R(Option<typename V::first_type>(std::in_place, std::forward<decltype(p)>(p).first),
                 Option<typename V::second_type>(std::in_place, std::forward<decltype(p)>(p).second));
    }
    ///@}

    /** @brief Copies the referenced value of an `Option<X&>`, for trivially copyable `X`: Rust's `copied()`. */
    [[nodiscard]] constexpr Option<std::remove_cv_t<V>> copied() const noexcept(
        detail::nothrow_from_payload<std::remove_cv_t<V>, const Option&, T>())
        requires std::is_reference_v<T> && std::is_trivially_copyable_v<V>
    {
        return is_some() ? Option<std::remove_cv_t<V>>(std::in_place, value_of(*this)) : Option<std::remove_cv_t<V>>();
    }

    /** @brief Copies the referenced value of an `Option<X&>`: Rust's `cloned()`. */
    [[nodiscard]] constexpr Option<std::remove_cv_t<V>> cloned() const noexcept(
        detail::nothrow_from_payload<std::remove_cv_t<V>, const Option&, T>())
        requires std::is_reference_v<T> && std::is_copy_constructible_v<V>
    {
        return is_some() ? Option<std::remove_cv_t<V>>(std::in_place, value_of(*this)) : Option<std::remove_cv_t<V>>();
    }

    /**
     * @brief Turns an `Option<Result<X, E>>` into a `Result<Option<X>, E>`: Rust's `transpose()`.
     *
     * @return `Ok(None)` for `None`, `Ok(Some(x))` for `Some(Ok(x))`, `Err(e)` for `Some(Err(e))`.
     */
    ///@{
    [[nodiscard]] constexpr auto transpose() const&
        requires(!std::is_reference_v<T> && detail::result_type<T>)
    {
        return transpose_impl(*this);
    }
    [[nodiscard]] constexpr auto transpose() &&
        requires(!std::is_reference_v<T> && detail::result_type<T>)
    {
        return transpose_impl(std::move(*this));
    }
    ///@}

    /** @brief Removes one level of nesting, `Option<Option<X>>` to `Option<X>`: Rust's `flatten()`. */
    ///@{
    [[nodiscard]] constexpr T flatten() const& noexcept(detail::nothrow_from_payload<T, const Option&, T>())
        requires(!std::is_reference_v<T> && detail::option_type<T>)
    {
        return is_some() ? T(value_of(*this)) : T();
    }
    [[nodiscard]] constexpr T flatten() && noexcept(detail::nothrow_from_payload<T, Option&&, T>())
        requires(!std::is_reference_v<T> && detail::option_type<T>)
    {
        return is_some() ? T(value_of(std::move(*this))) : T();
    }
    ///@}

    // --- changing the value in place ------------------------------------------------------------

    /**
     * @brief Makes this `Some(value)` and returns a reference to the value: Rust's `insert()`.
     * For a reference `T`, rebinds to `value`.
     */
    template <class U>
        requires detail::payload_constructible<T, U&&>
    constexpr V& insert(U&& value) noexcept(std::is_nothrow_constructible_v<T, U&&>) RESULT_LIFETIMEBOUND {
        reset();
        detail::construct_payload<T>(std::addressof(val_), std::forward<U>(value));
        set_some();
        return value_of(*this);
    }

    /** @brief The value, after storing `value` if this was `None`: Rust's `get_or_insert()`. */
    template <class U>
        requires detail::payload_constructible<T, U&&>
    constexpr V& get_or_insert(U&& value) noexcept(std::is_nothrow_constructible_v<T, U&&>) RESULT_LIFETIMEBOUND {
        if (!is_some()) {
            return insert(std::forward<U>(value));
        }
        return value_of(*this);
    }

    /** @brief The value, after storing `T{}` if this was `None`: Rust's `get_or_insert_default()`. */
    constexpr V& get_or_insert_default() noexcept(std::is_nothrow_default_constructible_v<T>) RESULT_LIFETIMEBOUND
        requires(!std::is_reference_v<T> && std::default_initializable<T>)
    {
        if (!is_some()) {
            std::construct_at(std::addressof(val_));
            set_some();
        }
        return value_of(*this);
    }

    /** @brief The value, after storing `f()` if this was `None`: Rust's `get_or_insert_with()`. */
    template <class Fn>
        requires std::is_invocable_v<Fn>
    constexpr V& get_or_insert_with(Fn&& f) RESULT_LIFETIMEBOUND {
        if (!is_some()) {
            return insert(std::invoke(std::forward<Fn>(f)));
        }
        return value_of(*this);
    }

    /**
     * @brief Moves the value out, leaving `None`: Rust's `take()`.
     *
     * @return what this was.
     */
    constexpr Option take() noexcept(std::is_nothrow_move_constructible_v<Option>) {
        Option out(std::move(*this));
        reset();
        return out;
    }

    /**
     * @brief Takes the value out if it matches `pred`: Rust's `take_if()`.
     *
     * @param pred called with a mutable reference to the value, only for a `Some`.
     * @return the value, or `None` (this is unchanged then).
     */
    template <class Fn>
        requires std::is_invocable_v<Fn, V&>
    constexpr Option take_if(Fn&& pred) {
        if (is_some() && static_cast<bool>(std::invoke(std::forward<Fn>(pred), value_of(*this)))) {
            return take();
        }
        return Option();
    }

    /**
     * @brief Stores `value`, returning what was there before: Rust's `replace()`.
     *
     * @return the old value, or `None`.
     */
    template <class U>
        requires detail::payload_constructible<T, U&&>
    constexpr Option replace(U&& value) noexcept(std::is_nothrow_move_constructible_v<Option> &&
                                                 std::is_nothrow_constructible_v<T, U&&>) {
        Option old = take();
        insert(std::forward<U>(value));
        return old;
    }

    /** @brief Makes this `None`: `std::optional`'s `reset()`. */
    constexpr void reset() noexcept {
        if constexpr (niche_) {
            std::construct_at(std::addressof(val_), detail::niche_empty<T>());
        } else if (flag_.value) {
            if constexpr (!std::is_trivially_destructible_v<S>) {
                std::destroy_at(std::addressof(val_));
            }
            flag_.value = false;
        }
    }

    /**
     * @brief Builds a new value in place, destroying the old one: `std::optional`'s `emplace()`.
     *
     * @return the new value.
     */
    template <class... Args>
        requires detail::in_place_constructible<T, Args&&...>
    constexpr V& emplace(Args&&... args) noexcept(std::is_nothrow_constructible_v<T, Args&&...>) RESULT_LIFETIMEBOUND {
        reset();
        detail::construct_payload<T>(std::addressof(val_), std::forward<Args>(args)...);
        set_some();
        return value_of(*this);
    }

    // --- iterating ------------------------------------------------------------------------------

    /** @brief A read-only view of zero or one value: Rust's `iter()`. */
    ///@{
    [[nodiscard]] constexpr Iter<V> iter() const& noexcept { return Iter<V>(is_some() ? std::addressof(value_of(*this)) : nullptr); }
    void iter() const&& = delete;
    ///@}

    /** @brief A mutable view of zero or one value: Rust's `iter_mut()`. */
    ///@{
    [[nodiscard]] constexpr IterMut<V> iter_mut() & noexcept {
        return IterMut<V>(is_some() ? std::addressof(value_of(*this)) : nullptr);
    }
    void iter_mut() && = delete;
    ///@}

    /** @brief A view that owns the value: Rust's `into_iter()` (refers to it for a reference `T`). */
    ///@{
    [[nodiscard]] constexpr auto into_iter() const& noexcept(detail::nothrow_from_payload<T, const Option&, T>()) {
        return into_iter_impl(*this);
    }
    [[nodiscard]] constexpr auto into_iter() && noexcept(detail::nothrow_from_payload<T, Option&&, T>()) {
        return into_iter_impl(std::move(*this));
    }
    ///@}

    /** @brief `Option` is a range of zero or one value: `for (auto& v : opt)`. */
    ///@{
    [[nodiscard]] constexpr V* begin() noexcept RESULT_LIFETIMEBOUND { return is_some() ? std::addressof(value_of(*this)) : nullptr; }
    [[nodiscard]] constexpr const V* begin() const noexcept RESULT_LIFETIMEBOUND { return is_some() ? std::addressof(value_of(*this)) : nullptr; }
    [[nodiscard]] constexpr V* end() noexcept RESULT_LIFETIMEBOUND { return is_some() ? std::addressof(value_of(*this)) + 1 : nullptr; }
    [[nodiscard]] constexpr const V* end() const noexcept RESULT_LIFETIMEBOUND {
        return is_some() ? std::addressof(value_of(*this)) + 1 : nullptr;
    }
    ///@}

    // --- std::optional --------------------------------------------------------------------------

    /**
     * @brief Converts to a `std::optional<U>`: `std::optional<int> o = opt;`. For a reference `T`,
     * `U` may be a `std::reference_wrapper`.
     */
    ///@{
    template <class U>
        requires std::is_constructible_v<U, detail::forward_like_t<const Option&, T>>
    constexpr operator std::optional<U>() const& noexcept( // NOLINT(google-explicit-constructor)
        std::is_nothrow_constructible_v<U, detail::forward_like_t<const Option&, T>>) {
        return is_some() ? std::optional<U>(std::in_place, value_of(*this)) : std::optional<U>();
    }
    template <class U>
        requires std::is_constructible_v<U, detail::forward_like_t<Option&&, T>>
    constexpr operator std::optional<U>() && noexcept( // NOLINT(google-explicit-constructor)
        std::is_nothrow_constructible_v<U, detail::forward_like_t<Option&&, T>>) {
        return is_some() ? std::optional<U>(std::in_place, value_of(std::move(*this))) : std::optional<U>();
    }
    ///@}

private:
    union {
        detail::Empty none_;
        S val_;
    };
    static constexpr bool niche_ = detail::niche_payload<T>;
    RESULT_DETAIL_NO_UNIQUE_ADDRESS detail::VariantFlag<!niche_> flag_;

    /** @brief Marks the value as present, after it was constructed. */
    constexpr void set_some() noexcept {
        if constexpr (!niche_) {
            flag_.value = true;
        }
    }

    /** @brief Constructs the stored "empty" value, in a constructor that made no value. */
    constexpr void init_none() noexcept {
        if constexpr (niche_) {
            std::construct_at(std::addressof(val_), detail::niche_empty<T>());
        }
    }

    static constexpr std::string_view unwrap_message = "called `Option::unwrap()` on a `None` value";

    template <class Self>
    static constexpr decltype(auto) value_of(Self&& self) noexcept {
        return detail::unwrap_stored<T, Self&&>(std::forward<Self>(self).val_);
    }

    template <class Other>
    constexpr void assign_from(Other&& other) {
        static_assert(!niche_, "a niche-stored Option is trivially copyable");
        if (is_some() && other.is_some()) {
            val_ = std::forward<Other>(other).val_;
        } else if (other.is_some()) {
            std::construct_at(std::addressof(val_), std::forward<Other>(other).val_);
            set_some();
        } else {
            reset();
        }
    }

    template <class Self>
    static constexpr detail::extract_t<Self&&, T> expect_impl(Self&& self, std::string_view msg,
                                                              const std::source_location& location) {
        if (!self.is_some()) {
            panic(msg, location);
        }
        return value_of(std::forward<Self>(self));
    }

    template <class Self>
    static constexpr detail::extract_t<Self&&, T> unchecked_impl(Self&& self,
                                                                 [[maybe_unused]] const std::source_location& location) {
        if (!self.is_some()) {
#ifndef NDEBUG
            panic("called `Option::unwrap_unchecked()` on a `None` value", location);
#else
            detail::unreachable();
#endif
        }
        return value_of(std::forward<Self>(self));
    }

    template <class Self, class Fn>
    static constexpr auto map_impl(Self&& self, Fn&& f) {
        using U = std::invoke_result_t<Fn, detail::forward_like_t<Self&&, T>>;
        using R = Option<detail::option_mapped_t<Self&&, U>>;
        if (!self.is_some()) {
            return R();
        }
        if constexpr (std::is_void_v<U>) {
            std::invoke(std::forward<Fn>(f), value_of(std::forward<Self>(self)));
            return R(std::in_place);
        } else {
            return R(std::in_place, std::invoke(std::forward<Fn>(f), value_of(std::forward<Self>(self))));
        }
    }

    template <class Fn>
    constexpr void inspect_impl(Fn&& f) const {
        if (is_some()) {
            std::invoke(std::forward<Fn>(f), std::as_const(value_of(*this)));
        }
    }

    template <class Self, class Fn>
    static constexpr auto and_then_impl(Self&& self, Fn&& f) {
        using R = std::remove_cvref_t<std::invoke_result_t<Fn, detail::forward_like_t<Self&&, T>>>;
        static_assert(detail::option_type<R>, "and_then: the function must return an Option");
        if (!self.is_some()) {
            return R();
        }
        return static_cast<R>(std::invoke(std::forward<Fn>(f), value_of(std::forward<Self>(self))));
    }

    template <class Look, class Self, class Fn>
    static constexpr Option and_also_impl(Self&& self, Fn&& f) {
        using X = std::remove_cvref_t<std::invoke_result_t<Fn, Look>>;
        static_assert(detail::option_type<X> || detail::is_optional_v<X> || std::is_same_v<X, bool>,
                      "and_also: the function must return an Option, a std::optional or a bool");
        if (!self.is_some()) {
            return Option();
        }
        const bool keep = [&] {
            if constexpr (std::is_same_v<X, bool>) {
                return static_cast<bool>(std::invoke(std::forward<Fn>(f), static_cast<Look>(value_of(self))));
            } else {
                return std::invoke(std::forward<Fn>(f), static_cast<Look>(value_of(self))).has_value();
            }
        }();
        if (!keep) {
            return Option();
        }
        return Option(std::forward<Self>(self));
    }

    template <class Self>
    static constexpr auto transpose_impl(Self&& self) {
        using X = typename T::value_type;
        using E = typename T::error_type;
        using R = Result<Option<X>, E>;
        if (!self.is_some()) {
            return R(in_place_ok);
        }
        auto&& inner = value_of(std::forward<Self>(self));
        if (inner.is_err()) {
            return R(in_place_err, std::forward<decltype(inner)>(inner).unwrap_err_unchecked());
        }
        if constexpr (std::is_void_v<X>) {
            static_assert(!std::is_void_v<X>, "transpose: Option<Result<void, E>> has no Option<void> to make");
        } else {
            return R(in_place_ok, std::in_place, std::forward<decltype(inner)>(inner).unwrap_unchecked());
        }
    }

    template <class Self>
    static constexpr auto into_iter_impl(Self&& self) {
        if constexpr (std::is_reference_v<T>) {
            return IterMut<V>(self.is_some() ? std::addressof(value_of(self)) : nullptr);
        } else if (self.is_some()) {
            return IntoIter<T>(std::optional<T>(std::in_place, value_of(std::forward<Self>(self))));
        } else {
            return IntoIter<T>();
        }
    }
};

/**
 * @brief Makes a `Some`: Rust's `Some(v)`.
 *
 * Wrap the argument in `std::ref` or `std::cref` to make an `Option` of a reference.
 *
 * @param value the value, copied or moved in.
 * @return `Option<X>` holding it.
 */
template <class X>
[[nodiscard]] constexpr Option<std::unwrap_ref_decay_t<X>> Some(X&& value) noexcept(
    std::is_nothrow_constructible_v<std::unwrap_ref_decay_t<X>, X&&>) {
    using T = std::unwrap_ref_decay_t<X>;
    if constexpr (std::is_reference_v<T>) {
        return Option<T>(std::in_place, static_cast<T>(value));
    } else {
        return Option<T>(std::in_place, std::forward<X>(value));
    }
}

// --- comparison ---------------------------------------------------------------------------------

/** @brief Whether two `Option`s are both `None`, or both `Some` with equal values. */
template <class T, class U>
    requires detail::weakly_equality_comparable<std::remove_reference_t<T>, std::remove_reference_t<U>>
[[nodiscard]] constexpr bool operator==(const Option<T>& a, const Option<U>& b) noexcept(detail::nothrow_equal<T, U>()) {
    if (a.is_some() != b.is_some()) {
        return false;
    }
    return a.is_none() || static_cast<bool>(*a.as_ref() == *b.as_ref());
}

/** @brief Whether an `Option` is `None`: `opt == None`. */
template <class T>
[[nodiscard]] constexpr bool operator==(const Option<T>& a, std::nullopt_t) noexcept {
    return a.is_none();
}

/** @brief Whether an `Option` is a `Some` equal to `value`, as `std::optional` allows: `opt == 3`. */
template <class T, class U>
    requires(!detail::option_type<U> && !detail::is_optional_v<std::remove_cvref_t<U>> &&
             !std::is_same_v<std::remove_cvref_t<U>, std::nullopt_t> &&
             detail::weakly_equality_comparable<std::remove_reference_t<T>, U>)
[[nodiscard]] constexpr bool operator==(const Option<T>& a, const U& value) noexcept(detail::nothrow_equal<T, U>()) {
    return a.is_some() && static_cast<bool>(*a.as_ref() == value);
}

/** @brief Whether an `Option` and a `std::optional` hold the same thing. */
template <class T, class U>
    requires detail::weakly_equality_comparable<std::remove_reference_t<T>, U>
[[nodiscard]] constexpr bool operator==(const Option<T>& a, const std::optional<U>& b) noexcept(
    detail::nothrow_equal<T, U>()) {
    if (a.is_some() != b.has_value()) {
        return false;
    }
    return a.is_none() || static_cast<bool>(*a.as_ref() == *b);
}

/** @brief Orders two `Option`s like Rust: `None` is less than every `Some`; two `Some`s compare their values. */
template <class T, class U>
    requires std::three_way_comparable_with<std::remove_reference_t<T>, std::remove_reference_t<U>>
[[nodiscard]] constexpr std::compare_three_way_result_t<std::remove_reference_t<T>, std::remove_reference_t<U>>
operator<=>(const Option<T>& a, const Option<U>& b) noexcept(detail::nothrow_three_way<T, U>()) {
    if (a.is_some() && b.is_some()) {
        return *a.as_ref() <=> *b.as_ref();
    }
    return a.is_some() <=> b.is_some();
}

/** @brief Orders an `Option` against `None`. */
template <class T>
[[nodiscard]] constexpr std::strong_ordering operator<=>(const Option<T>& a, std::nullopt_t) noexcept {
    return a.is_some() <=> false;
}

/**
 * @brief Writes the `Debug` text of an `Option` (`Some(3)`, `None`) to a stream.
 *
 * @param os the stream.
 * @param o the `Option`.
 * @return `os`.
 */
template <class Traits, class T>
    requires detail::debug_printable<std::remove_cvref_t<T>>
std::basic_ostream<char, Traits>& operator<<(std::basic_ostream<char, Traits>& os, const Option<T>& o) {
    const std::string text = detail::debug_string(o);
    return os << std::string_view(text);
}

// --- collecting ---------------------------------------------------------------------------------

namespace detail {

/** @brief Satisfied by input ranges whose elements are `Option`s. */
template <class Rng>
concept option_range = std::ranges::input_range<Rng> && option_type<std::ranges::range_reference_t<Rng>>;

/** @brief The value type of a range of `Option`s, without references. */
template <class Rng>
using option_range_value_t =
    std::remove_cvref_t<typename std::remove_cvref_t<std::ranges::range_reference_t<Rng>>::value_type>;

} // namespace detail

/**
 * @brief Collects a range of `Option`s into one `Option` of a container: Rust's
 * `iter.collect::<Option<C>>()`.
 *
 * Returns `None` at the first `None`, without reading further.
 *
 * @tparam C the container: anything with `emplace_back`, `push_back` or `insert`.
 * @param rng the range of `Option`s.
 * @return `Some(container)` with every value, or `None`.
 */
template <class C, detail::option_range Rng>
[[nodiscard]] constexpr Option<C> collect(Rng&& rng) {
    C out;
    for (auto&& o : rng) {
        if (o.is_none()) {
            return None;
        }
        detail::append(out, std::forward<decltype(o)>(o).unwrap_unchecked());
    }
    return Option<C>(std::in_place, std::move(out));
}

/** @brief Adds up a range of `Option`s: `None` at the first `None`, otherwise `Some(sum)`. */
template <class T = void, detail::option_range Rng>
[[nodiscard]] constexpr auto sum(Rng&& rng) {
    using V = std::conditional_t<std::is_void_v<T>, detail::option_range_value_t<Rng>, T>;
    V total{};
    for (auto&& o : rng) {
        if (o.is_none()) {
            return Option<V>();
        }
        total += std::forward<decltype(o)>(o).unwrap_unchecked();
    }
    return Option<V>(std::in_place, std::move(total));
}

/** @brief Multiplies a range of `Option`s: `None` at the first `None`, otherwise `Some(product)`. */
template <class T = void, detail::option_range Rng>
[[nodiscard]] constexpr auto product(Rng&& rng) {
    using V = std::conditional_t<std::is_void_v<T>, detail::option_range_value_t<Rng>, T>;
    V total(1);
    for (auto&& o : rng) {
        if (o.is_none()) {
            return Option<V>();
        }
        total *= std::forward<decltype(o)>(o).unwrap_unchecked();
    }
    return Option<V>(std::in_place, std::move(total));
}

/**
 * @brief Maps a range with a function that returns an `Option`, and collects the values: `collect`
 * over `rng | std::views::transform(f)`.
 *
 * @tparam C the container for the values.
 * @param rng the input range.
 * @param f called with each element, up to the first `None`; returns an `Option`.
 * @return `Some(container)` with every value in order, or `None`.
 */
template <class C, class Rng, class Fn>
    requires std::ranges::input_range<Rng> && std::is_invocable_v<Fn&, std::ranges::range_reference_t<Rng>> &&
             detail::option_type<std::invoke_result_t<Fn&, std::ranges::range_reference_t<Rng>>>
[[nodiscard]] constexpr Option<C> try_transform(Rng&& rng, Fn&& f) {
    return collect<C>(std::views::transform(std::forward<Rng>(rng), std::ref(f)));
}

/**
 * @brief The first `Some` of a range of `Option`s, read lazily up to it.
 *
 * @param rng the range of `Option`s.
 * @return the first `Some`'s value (copied out of an `Option<T&>`), or `None`.
 */
template <detail::option_range Rng>
[[nodiscard]] constexpr Option<detail::option_range_value_t<Rng>> first_ok(Rng&& rng) {
    for (auto&& o : rng) {
        if (o.is_some()) {
            return Option<detail::option_range_value_t<Rng>>(std::in_place,
                                                              std::forward<decltype(o)>(o).unwrap_unchecked());
        }
    }
    return None;
}

// --- from bool ----------------------------------------------------------------------------------

/**
 * @brief `Some(f())` if `cond` holds, otherwise `None`: Rust's `bool::then`.
 *
 * @code
 * Option<Level> level = result::then(args.verbose, [] { return Level::Debug; });
 * @endcode
 *
 * @param cond the condition.
 * @param f called only when `cond` is true; a `void` `f` gives `Option<Unit>`.
 * @return `Some` of what `f` returns, or `None`.
 */
template <class Fn>
    requires std::is_invocable_v<Fn>
[[nodiscard]] constexpr auto then(bool cond, Fn&& f) {
    using U = std::invoke_result_t<Fn>;
    using R = Option<std::conditional_t<std::is_void_v<U>, Unit,
                                        std::conditional_t<std::is_lvalue_reference_v<U>, U, std::remove_cvref_t<U>>>>;
    if (!cond) {
        return R();
    }
    if constexpr (std::is_void_v<U>) {
        std::invoke(std::forward<Fn>(f));
        return R(std::in_place);
    } else {
        return R(std::in_place, std::invoke(std::forward<Fn>(f)));
    }
}

/**
 * @brief `Some(value)` if `cond` holds, otherwise `None`: Rust's `bool::then_some`.
 *
 * `value` is evaluated either way, as in Rust; use `then` to compute it only when needed.
 *
 * @param cond the condition.
 * @param value the value, copied or moved in.
 * @return `Some(value)` or `None`.
 */
template <class X>
[[nodiscard]] constexpr Option<std::unwrap_ref_decay_t<X>> then_some(bool cond, X&& value) noexcept(
    std::is_nothrow_constructible_v<std::unwrap_ref_decay_t<X>, X&&>) {
    if (!cond) {
        return None;
    }
    return Some(std::forward<X>(value));
}

// --- the ? operator -----------------------------------------------------------------------------

/** @brief `?` on an `Option`: continues with the value, returns `None` (`std::nullopt`). */
template <class T>
struct try_traits<Option<T>> {
    /** @brief Whether `o` is `None`. */
    static constexpr bool is_break(const Option<T>& o) noexcept { return o.is_none(); }

    /** @brief The value: moved out of an rvalue, a reference for a reference `T`. */
    template <class X>
    static constexpr decltype(auto) continue_value(X&& o) noexcept(
        detail::nothrow_from_payload<decltype(std::declval<X&&>().unwrap_unchecked()), X&&, T>()) {
        return std::forward<X>(o).unwrap_unchecked();
    }

    /** @brief `None`. */
    template <class X>
    static constexpr std::nullopt_t residual(X&&) noexcept {
        return std::nullopt;
    }
};

} // namespace result

/// @cond RESULT_STD_SPECIALIZATIONS
// Hashes an `Option` from its value; `None` hashes to a fixed value.
template <class T>
    requires std::is_default_constructible_v<std::hash<std::remove_cvref_t<T>>>
struct std::hash<result::Option<T>> {
    [[nodiscard]] std::size_t operator()(const result::Option<T>& o) const {
        if (o.is_none()) {
            return std::size_t{0x6e6f6e65};
        }
        const std::size_t h = std::hash<std::remove_cvref_t<T>>{}(*o.as_ref());
        return h ^ (std::size_t{0x9e3779b9} + (h << 6) + (h >> 2));
    }
};
/// @endcond

#if RESULT_HAS_FORMAT
/**
 * @brief Formats an `Option` with `std::format`: Rust's `Debug` text, `Some(3)` or `None`. A
 * non-empty spec is applied to the value: `std::format("{:>4}", Some(3))` gives `Some(   3)`.
 */
template <class T>
    requires result::detail::debug_printable<std::remove_cvref_t<T>>
struct std::formatter<result::Option<T>, char> {
    /** @brief Reads the format spec, up to the closing brace. */
    constexpr auto parse(std::format_parse_context& ctx) {
        auto it = ctx.begin();
        while (it != ctx.end() && *it != '}') {
            ++it;
        }
        spec_ = std::string_view(ctx.begin(), it);
        if (spec_ == "?") {
            spec_ = {};
        }
        return it;
    }

    /** @brief Writes `o` to the output. */
    template <class Context>
    auto format(const result::Option<T>& o, Context& ctx) const {
        std::string text;
        if (spec_.empty() || o.is_none()) {
            text = result::detail::debug_string(o);
        } else {
            using X = std::remove_cvref_t<T>;
            if constexpr (result::detail::std_formattable<X>) {
                std::string fmt = "Some({:";
                fmt += spec_;
                fmt += "})";
                const X& value = *o.as_ref();
                text = std::vformat(fmt, std::make_format_args(value));
            } else {
#if RESULT_HAS_EXCEPTIONS
                throw std::format_error("this Option's value can't be formatted with a format spec");
#else
                result::panic("this Option's value can't be formatted with a format spec");
#endif
            }
        }
        return std::copy(text.begin(), text.end(), ctx.out());
    }

private:
    std::string_view spec_;
};

/** @brief Formats an `Option` into a wide string: `Some(3)`, `None`; as for `Result`. */
template <class T>
    requires result::detail::wide_formattable<std::remove_cvref_t<T>>
struct std::formatter<result::Option<T>, wchar_t> {
    /** @brief Reads the format spec, up to the closing brace. */
    constexpr auto parse(std::wformat_parse_context& ctx) {
        auto it = ctx.begin();
        while (it != ctx.end() && *it != L'}') {
            ++it;
        }
        spec_ = std::wstring_view(ctx.begin(), it);
        if (spec_ == L"?") {
            spec_ = {};
        }
        return it;
    }

    /** @brief Writes `o` to the output. */
    template <class Context>
    auto format(const result::Option<T>& o, Context& ctx) const {
        std::wstring text = L"None";
        if (o.is_some()) {
            text = L"Some(";
            result::detail::wide_debug_write_payload<T>(text, *o.as_ref(), spec_);
            text += L')';
        }
        return std::copy(text.begin(), text.end(), ctx.out());
    }

private:
    std::wstring_view spec_;
};

namespace result {
/** @brief Writes an `Option`'s wide `Debug` text to a wide stream. */
template <class Traits, class T>
    requires std::semiregular<std::formatter<Option<T>, wchar_t>>
std::basic_ostream<wchar_t, Traits>& operator<<(std::basic_ostream<wchar_t, Traits>& os, const Option<T>& o) {
    const std::wstring text = std::format(L"{}", o);
    return os << std::wstring_view(text);
}
} // namespace result

#if defined(__cpp_lib_format_ranges)
/** @brief An `Option` is a range of zero or one value, but formats as `Some(..)`/`None`, not as a range. */
template <class T>
inline constexpr std::range_format std::format_kind<result::Option<T>> = std::range_format::disabled;
#endif
#endif

#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic pop
#endif

#if defined(_MSC_VER) && !defined(__clang__)
#pragma warning(pop)
#endif
