/**
 * @file result.hpp
 * @brief Rust's `std::result::Result<T, E>` for C++20.
 *
 * @code
 * #include <result/result.hpp>
 *
 * using result::Result, result::Ok, result::Err;
 *
 * Result<int, std::string> parse(std::string_view s) {
 *     if (s.empty()) return Err(std::string("empty"));
 *     return Ok(42);
 * }
 *
 * int port = parse(text).map([](int p) { return p + 1; }).unwrap_or(8080);
 * @endcode
 *
 * Methods keep Rust's names and meaning, except `and_` and `or_` (`and` and `or` are C++
 * keywords). Where Rust consumes `self`, the C++ method has overloads for each value category: on
 * an rvalue (a temporary, or `std::move(r)`) the payload is moved out; on an lvalue it is passed by
 * reference or copied, and the `Result` is left as it was.
 */
#pragma once

#include <version>

#include <algorithm>
#include <compare>
#include <concepts>
#include <exception>
#include <cstddef>
#include <functional>
#include <iosfwd>
#include <memory>
#include <optional>
#include <source_location>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <utility>

#if defined(__cpp_lib_expected)
#include <expected>
#endif

#include "detail/config.hpp"
#include "detail/debug.hpp"
#include "detail/deref.hpp"
#include "detail/iter.hpp"
#include "detail/panic.hpp"
#include "detail/storage.hpp"
#include "detail/tags.hpp"

// GCC can't follow the `ok_` flag through optimized code and reports reads of the inactive union
// member as "maybe uninitialized" (the same false positive std::optional and std::expected get).
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmaybe-uninitialized"
#endif

namespace result {

namespace detail {

/** @brief Satisfied by the types that can't be a payload of a `Result`. */
template <class T>
concept forbidden_payload =
    std::is_array_v<T> || std::is_function_v<T> || std::is_rvalue_reference_v<T> ||
    (!std::is_reference_v<T> && !std::is_void_v<T> && (std::is_const_v<T> || std::is_volatile_v<T>)) ||
    std::is_same_v<std::remove_cv_t<T>, InPlaceOk> || std::is_same_v<std::remove_cv_t<T>, InPlaceErr>;

template <class T>
inline constexpr bool is_tag_v = false;
template <class T>
inline constexpr bool is_tag_v<OkTag<T>> = true;
template <class T>
inline constexpr bool is_tag_v<ErrTag<T>> = true;

/** @brief Whether payload `T` can be built in place from `Args`: nothing for `void`, one lvalue for a reference. */
template <class T, class... Args>
concept in_place_constructible =
    (std::is_void_v<T> && sizeof...(Args) == 0) ||
    (std::is_reference_v<T> && sizeof...(Args) == 1 && (binds_reference<T, Args> && ...)) ||
    (!std::is_void_v<T> && !std::is_reference_v<T> && std::is_constructible_v<T, Args...>);

/**
 * @brief Whether a payload `T` built from a payload `U` can't dangle: a reference payload is only
 * built from another reference, never from a value held by a tag or another `Result`, which may be
 * a temporary. (`as_ref()` makes references to a `Result`'s own values.)
 */
template <class T, class U>
concept keeps_lifetime = !std::is_reference_v<T> || std::is_reference_v<U>;

/** @brief Whether payload `T` can be built from the payload `U` of a `Result` accessed as `Self`. */
template <class T, class U, class Self>
concept converts_payload =
    (std::is_void_v<T> && std::is_void_v<U>) ||
    (!std::is_void_v<T> && !std::is_void_v<U> && keeps_lifetime<T, U> && payload_constructible<T, forward_like_t<Self, U>>);

/** @brief Whether the conversion of `converts_payload` is implicit. */
template <class T, class U, class Self>
concept converts_payload_implicitly =
    (std::is_void_v<T> && std::is_void_v<U>) ||
    (!std::is_void_v<T> && !std::is_void_v<U> && payload_convertible<T, forward_like_t<Self, U>>);

/** @brief Whether error `E` can be built from the error `G` of a `Result` accessed as `Self`. */
template <class E, class G, class Self>
concept converts_error = keeps_lifetime<E, G> && error_constructible<E, forward_like_t<Self, G>>;

/** @brief Whether the conversion of `converts_error` is implicit. */
template <class E, class G, class Self>
concept converts_error_implicitly = error_convertible<E, forward_like_t<Self, G>>;

template <class S, class F>
concept copy_constructible_pair = std::is_copy_constructible_v<S> && std::is_copy_constructible_v<F>;
template <class S, class F>
concept trivially_copy_constructible_pair = copy_constructible_pair<S, F> && std::is_trivially_copy_constructible_v<S> &&
                                            std::is_trivially_copy_constructible_v<F>;
template <class S, class F>
concept move_constructible_pair = std::is_move_constructible_v<S> && std::is_move_constructible_v<F>;
template <class S, class F>
concept trivially_move_constructible_pair = move_constructible_pair<S, F> && std::is_trivially_move_constructible_v<S> &&
                                            std::is_trivially_move_constructible_v<F>;
template <class S, class F>
concept one_nothrow_movable = std::is_nothrow_move_constructible_v<S> || std::is_nothrow_move_constructible_v<F>;
template <class S, class F>
concept copy_assignable_pair = copy_constructible_pair<S, F> && std::is_copy_assignable_v<S> &&
                               std::is_copy_assignable_v<F> && one_nothrow_movable<S, F>;
template <class S, class F>
concept trivially_copy_assignable_pair =
    copy_assignable_pair<S, F> && std::is_trivially_copy_constructible_v<S> && std::is_trivially_copy_constructible_v<F> &&
    std::is_trivially_copy_assignable_v<S> && std::is_trivially_copy_assignable_v<F> &&
    std::is_trivially_destructible_v<S> && std::is_trivially_destructible_v<F>;
template <class S, class F>
concept move_assignable_pair = move_constructible_pair<S, F> && std::is_move_assignable_v<S> &&
                               std::is_move_assignable_v<F> && one_nothrow_movable<S, F>;
template <class S, class F>
concept trivially_move_assignable_pair =
    move_assignable_pair<S, F> && std::is_trivially_move_constructible_v<S> && std::is_trivially_move_constructible_v<F> &&
    std::is_trivially_move_assignable_v<S> && std::is_trivially_move_assignable_v<F> &&
    std::is_trivially_destructible_v<S> && std::is_trivially_destructible_v<F>;
template <class S, class F>
concept trivially_destructible_pair = std::is_trivially_destructible_v<S> && std::is_trivially_destructible_v<F>;

/** @brief What `as_ref()` turns a payload `T` into: a `const` reference, or `void`. */
template <class T>
struct as_ref {
    using type = const std::remove_reference_t<T>&;
};
template <>
struct as_ref<void> {
    using type = void;
};
/** @copydoc as_ref */
template <class T>
using as_ref_t = typename as_ref<T>::type;

/** @brief What `as_mut()` turns a payload `T` into: a reference, or `void`. */
template <class T>
struct as_mut {
    using type = std::remove_reference_t<T>&;
};
template <>
struct as_mut<void> {
    using type = void;
};
/** @copydoc as_mut */
template <class T>
using as_mut_t = typename as_mut<T>::type;

/** @brief The `std::optional` that `ok()` and `err()` return for a payload `T`. */
template <class T>
struct option {
    using type = std::optional<std::remove_cv_t<T>>;
};
template <class T>
struct option<T&> {
#if defined(__cpp_lib_optional) && __cpp_lib_optional >= 202506L
    using type = std::optional<T&>;
#else
    using type = std::optional<std::reference_wrapper<T>>;
#endif
};
template <>
struct option<void> {
    using type = std::optional<Unit>;
};
/** @copydoc option */
template <class T>
using option_t = typename option<T>::type;

/**
 * @brief The payload type of the `Result` that `map` (or `map_err`) returns, for a callback that
 * returned `U` from a `Result` accessed as `Self`.
 *
 * A returned lvalue reference is kept only when the `Result` was an lvalue: on an rvalue it could
 * point into the moved-from payload, so it is copied.
 */
template <class Self, class U>
using mapped_t = std::conditional_t<std::is_void_v<U>, void,
                                    std::conditional_t<std::is_lvalue_reference_v<U> && std::is_lvalue_reference_v<Self>,
                                                       U, std::remove_cvref_t<U>>>;

/** @brief The result of calling `f` with the payload `T` of a `Result` accessed as `Self` (no argument for `void`). */
template <class F, class Self, class T>
struct invoke_payload {
    using type = std::invoke_result_t<F, forward_like_t<Self, T>>;
};
template <class F, class Self>
struct invoke_payload<F, Self, void> {
    using type = std::invoke_result_t<F>;
};
/** @copydoc invoke_payload */
template <class F, class Self, class T>
using invoke_payload_t = typename invoke_payload<F, Self, T>::type;

/** @brief Whether `f` can be called with the payload `T` accessed as `Self` (no argument for `void`). */
template <class F, class Self, class T>
concept invocable_payload = (std::is_void_v<T> && std::is_invocable_v<F>) ||
                            (!std::is_void_v<T> && std::is_invocable_v<F, forward_like_t<Self, T>>);

/** @brief Whether `a == b` compiles and gives something convertible to `bool`. */
template <class A, class B>
concept weakly_equality_comparable = requires(const A& a, const B& b) {
    { a == b } -> std::convertible_to<bool>;
};

/** @brief The `<=>` category of two payloads, `std::strong_ordering` for two `void`s. */
template <class A, class B>
struct payload_ordering {
    using type = std::compare_three_way_result_t<std::remove_reference_t<A>, std::remove_reference_t<B>>;
};
template <>
struct payload_ordering<void, void> {
    using type = std::strong_ordering;
};

/** @brief Whether two payloads can be ordered with `<=>`. */
template <class A, class B>
concept payloads_ordered = (std::is_void_v<A> && std::is_void_v<B>) ||
                           (!std::is_void_v<A> && !std::is_void_v<B> &&
                            std::three_way_comparable_with<std::remove_reference_t<A>, std::remove_reference_t<B>>);

/** @brief Whether two payloads can be compared with `==`. */
template <class A, class B>
concept payloads_equal_comparable =
    (std::is_void_v<A> && std::is_void_v<B>) ||
    (!std::is_void_v<A> && !std::is_void_v<B> &&
     weakly_equality_comparable<std::remove_reference_t<A>, std::remove_reference_t<B>>);

} // namespace detail

/**
 * @brief Either a value (`Ok`) or an error (`Err`): Rust's `std::result::Result<T, E>`.
 *
 * Construct it from `Ok(value)` or `Err(error)`; a bare value doesn't convert, so
 * `Result<int, int>` is never ambiguous. Discarding a returned `Result` is a warning, like Rust's
 * `#[must_use]`.
 *
 * - `T` may be `void` (Rust's `()`) or an lvalue reference, which is stored as a pointer and
 *   rebinds on assignment.
 * - `E` may be an lvalue reference, but not `void`: use `Unit`.
 *
 * Copying, moving and destroying follow `T` and `E`: a `Result` of trivially copyable payloads is
 * trivially copyable (Rust's `Copy`). Assigning one variant over the other gives the strong
 * exception guarantee, which needs `T` or `E` to have a non-throwing move constructor.
 *
 * Methods that would panic in Rust call the panic handler (see `set_panic_handler`), which throws
 * `BadResultAccess` by default.
 *
 * @tparam T the value type.
 * @tparam E the error type.
 */
template <class T, class E>
class [[nodiscard]] Result {
    static_assert(!std::is_void_v<E>, "Result<T, void> is not supported: use result::Unit as the error type");
    static_assert(!detail::forbidden_payload<T>,
                  "Result's value type can't be an array, a function, an rvalue reference, cv-qualified or an "
                  "in-place tag");
    static_assert(!detail::forbidden_payload<E>,
                  "Result's error type can't be an array, a function, an rvalue reference, cv-qualified or an "
                  "in-place tag");
    static_assert(!detail::is_tag_v<std::remove_cvref_t<T>> && !detail::is_tag_v<std::remove_cvref_t<E>>,
                  "Result's payloads can't be OkTag or ErrTag: write Result<T, E> r = Ok(x), not Result<OkTag<T>, E>");

    using S = detail::stored_t<T>;
    using F = detail::stored_t<E>;

    template <class, class>
    friend class Result;

public:
    /** @brief The `Ok` type, `T`. */
    using value_type = T;
    /** @brief The `Err` type, `E`. */
    using error_type = E;
    /** @brief The same `Result` with another value type. */
    template <class U>
    using rebind = Result<U, E>;
#if defined(__cpp_lib_expected)
    /** @brief `std::expected`'s name for the error wrapper: `std::unexpected<E>` (C++23). */
    using unexpected_type = std::unexpected<E>;
#endif

    // --- construction ---------------------------------------------------------------------------

    /**
     * @brief Constructs the `Ok` value in place from `args`.
     *
     * @param args the value's constructor arguments; nothing for `void`, one lvalue for a reference.
     */
    template <class... Args>
        requires detail::in_place_constructible<T, Args&&...>
    constexpr explicit Result(InPlaceOk, Args&&... args) noexcept(std::is_nothrow_constructible_v<S, Args&&...> ||
                                                                  std::is_reference_v<T> || std::is_void_v<T>)
        : flag_(true) {
        if constexpr (std::is_void_v<T>) {
            construct_void_ok();
        } else {
            detail::construct_payload<T>(std::addressof(val_), std::forward<Args>(args)...);
        }
    }

    /**
     * @brief Constructs the `Err` value in place from `args`.
     *
     * @param args the error's constructor arguments; one lvalue for a reference.
     */
    template <class... Args>
        requires detail::in_place_constructible<E, Args&&...>
    constexpr explicit Result(InPlaceErr, Args&&... args) noexcept(std::is_nothrow_constructible_v<F, Args&&...> ||
                                                                   std::is_reference_v<E>)
        : flag_(false) {
        detail::construct_payload<E>(std::addressof(err_), std::forward<Args>(args)...);
    }

    /**
     * @brief Constructs an `Ok` from `Ok(value)`, moving the value.
     *
     * Explicit when the value doesn't convert to `T` implicitly.
     */
    template <class U>
        requires(!std::is_void_v<T> && !std::is_void_v<U> && detail::payload_constructible<T, U &&>)
    constexpr explicit(!detail::payload_convertible<T, U&&>) Result(OkTag<U>&& tag) noexcept(
        std::is_nothrow_constructible_v<S, U&&> || std::is_reference_v<T>)
        : flag_(true) {
        detail::construct_payload<T>(std::addressof(val_), std::forward<U>(tag.value));
    }

    /**
     * @brief Constructs an `Ok` from `Ok(value)`, copying the value.
     *
     * Explicit when the value doesn't convert to `T` implicitly.
     */
    template <class U>
        requires(!std::is_void_v<T> && !std::is_void_v<U> && detail::keeps_lifetime<T, U> &&
                 detail::payload_constructible<T, const U&>)
    constexpr explicit(!detail::payload_convertible<T, const U&>) Result(const OkTag<U>& tag) noexcept(
        std::is_nothrow_constructible_v<S, const U&> || std::is_reference_v<T>)
        : flag_(true) {
        detail::construct_payload<T>(std::addressof(val_), tag.value);
    }

    /** @brief Constructs the `Ok` of a `Result<void, E>` from `Ok()`. */
    constexpr Result(OkTag<void>) noexcept
        requires std::is_void_v<T>
        : flag_(true) {
        construct_void_ok();
    }

    /**
     * @brief Constructs an `Err` from `Err(error)`, moving the error.
     *
     * The error may also be converted through an `error_from` specialization. Explicit when the
     * error doesn't convert to `E` implicitly.
     */
    template <class G>
        requires detail::error_constructible<E, G&&>
    constexpr explicit(!detail::error_convertible<E, G&&>) Result(ErrTag<G>&& tag) noexcept(
        detail::nothrow_error_constructible<E, G&&>())
        : flag_(false) {
        detail::construct_error<E>(std::addressof(err_), std::forward<G>(tag.value));
    }

    /**
     * @brief Constructs an `Err` from `Err(error)`, copying the error.
     *
     * The error may also be converted through an `error_from` specialization. Explicit when the
     * error doesn't convert to `E` implicitly.
     */
    template <class G>
        requires(detail::keeps_lifetime<E, G> && detail::error_constructible<E, const G&>)
    constexpr explicit(!detail::error_convertible<E, const G&>) Result(const ErrTag<G>& tag) noexcept(
        detail::nothrow_error_constructible<E, const G&>())
        : flag_(false) {
        detail::construct_error<E>(std::addressof(err_), tag.value);
    }

    /**
     * @brief `std::expected`'s spelling of `Result(in_place_ok, args...)`: constructs the `Ok`
     * value in place.
     *
     * @param args the value's constructor arguments; nothing for `void`, one lvalue for a reference.
     */
    template <class... Args>
        requires detail::in_place_constructible<T, Args&&...>
    constexpr explicit Result(std::in_place_t, Args&&... args) noexcept(
        std::is_nothrow_constructible_v<Result, InPlaceOk, Args&&...>)
        : Result(in_place_ok, std::forward<Args>(args)...) {}

#if defined(__cpp_lib_expected)
    /**
     * @brief `std::expected`'s spelling of `Result(in_place_err, args...)`: constructs the `Err`
     * value in place (C++23).
     *
     * @param args the error's constructor arguments; one lvalue for a reference.
     */
    template <class... Args>
        requires detail::in_place_constructible<E, Args&&...>
    constexpr explicit Result(std::unexpect_t, Args&&... args) noexcept(
        std::is_nothrow_constructible_v<Result, InPlaceErr, Args&&...>)
        : Result(in_place_err, std::forward<Args>(args)...) {}

    /**
     * @brief Constructs an `Err` from a `std::unexpected` (C++23), like `Err(u.error())`, so
     * `return std::unexpected(e);` works as it does for `std::expected`.
     *
     * The error may also be converted through an `error_from` specialization. Explicit when the
     * error doesn't convert to `E` implicitly. Assigning a `std::unexpected` goes through this
     * constructor, as assigning `Err(e)` does.
     */
    ///@{
    template <class G>
        requires(detail::keeps_lifetime<E, G> && detail::error_constructible<E, const G&>)
    constexpr explicit(!detail::error_convertible<E, const G&>) Result(const std::unexpected<G>& u) noexcept(
        detail::nothrow_error_constructible<E, const G&>())
        : flag_(false) {
        detail::construct_error<E>(std::addressof(err_), u.error());
    }
    template <class G>
        requires detail::error_constructible<E, G&&>
    constexpr explicit(!detail::error_convertible<E, G&&>) Result(std::unexpected<G>&& u) noexcept(
        detail::nothrow_error_constructible<E, G&&>())
        : flag_(false) {
        detail::construct_error<E>(std::addressof(err_), std::move(u).error());
    }
    ///@}
#endif

    /**
     * @brief Converts a `Result<U, G>`, copying its payload.
     *
     * Explicit when either payload doesn't convert implicitly. The error may be converted through
     * an `error_from` specialization.
     */
    template <class U, class G>
        requires(!std::is_same_v<Result<U, G>, Result> && detail::converts_payload<T, U, const Result<U, G>&> &&
                 detail::converts_error<E, G, const Result<U, G>&>)
    constexpr explicit(!detail::converts_payload_implicitly<T, U, const Result<U, G>&> ||
                       !detail::converts_error_implicitly<E, G, const Result<U, G>&>) Result(const Result<U, G>& other)
        noexcept(detail::nothrow_from_payload<T, const Result<U, G>&, U>() &&
                 detail::nothrow_error_constructible<E, detail::forward_like_t<const Result<U, G>&, G>>())
        : flag_(other.is_ok()) {
        if (other.is_ok()) {
            if constexpr (std::is_void_v<T>) {
                construct_void_ok();
            } else {
                detail::construct_payload<T>(std::addressof(val_), Result<U, G>::value_of(other));
            }
        } else {
            detail::construct_error<E>(std::addressof(err_), Result<U, G>::error_of(other));
        }
    }

    /**
     * @brief Converts a `Result<U, G>`, moving its payload.
     *
     * Explicit when either payload doesn't convert implicitly. The error may be converted through
     * an `error_from` specialization.
     */
    template <class U, class G>
        requires(!std::is_same_v<Result<U, G>, Result> && detail::converts_payload<T, U, Result<U, G> &&> &&
                 detail::converts_error<E, G, Result<U, G> &&>)
    constexpr explicit(!detail::converts_payload_implicitly<T, U, Result<U, G>&&> ||
                       !detail::converts_error_implicitly<E, G, Result<U, G>&&>) Result(Result<U, G>&& other)
        noexcept(detail::nothrow_from_payload<T, Result<U, G>&&, U>() &&
                 detail::nothrow_error_constructible<E, detail::forward_like_t<Result<U, G>&&, G>>())
        : flag_(other.is_ok()) {
        if (other.is_ok()) {
            if constexpr (std::is_void_v<T>) {
                construct_void_ok();
            } else {
                detail::construct_payload<T>(std::addressof(val_), Result<U, G>::value_of(std::move(other)));
            }
        } else {
            detail::construct_error<E>(std::addressof(err_), Result<U, G>::error_of(std::move(other)));
        }
    }

    /** @brief Copies `other`. Trivial when both payloads are trivially copyable. */
    constexpr Result(const Result&)
        requires detail::trivially_copy_constructible_pair<S, F>
    = default;

    /** @brief Copies `other`. */
    constexpr Result(const Result& other) noexcept(std::is_nothrow_copy_constructible_v<S> &&
                                                   std::is_nothrow_copy_constructible_v<F>)
        requires detail::copy_constructible_pair<S, F>
        : flag_(other.is_ok()) {
        if (is_ok()) {
            std::construct_at(std::addressof(val_), other.val_);
        } else {
            std::construct_at(std::addressof(err_), other.err_);
        }
    }

    /** @brief Moves `other`; the moved-from `Result` keeps its variant. Trivial when both payloads are. */
    constexpr Result(Result&&)
        requires detail::trivially_move_constructible_pair<S, F>
    = default;

    /** @brief Moves `other`; the moved-from `Result` keeps its variant, with a moved-from payload. */
    constexpr Result(Result&& other) noexcept(std::is_nothrow_move_constructible_v<S> &&
                                              std::is_nothrow_move_constructible_v<F>)
        requires detail::move_constructible_pair<S, F>
        : flag_(other.is_ok()) {
        if (is_ok()) {
            std::construct_at(std::addressof(val_), std::move(other.val_));
        } else {
            std::construct_at(std::addressof(err_), std::move(other.err_));
        }
    }

    /** @brief Copies `other` over this. Trivial when both payloads are trivially copyable. */
    constexpr Result& operator=(const Result&)
        requires detail::trivially_copy_assignable_pair<S, F>
    = default;

    /**
     * @brief Copies `other` over this.
     *
     * When the variants differ and constructing the new payload throws, this is unchanged.
     */
    constexpr Result& operator=(const Result& other) noexcept(
        std::is_nothrow_copy_constructible_v<S> && std::is_nothrow_copy_constructible_v<F> &&
        std::is_nothrow_copy_assignable_v<S> && std::is_nothrow_copy_assignable_v<F>)
        requires detail::copy_assignable_pair<S, F>
    {
        assign_from(other);
        return *this;
    }

    /** @brief Moves `other` over this. Trivial when both payloads are trivially movable. */
    constexpr Result& operator=(Result&&)
        requires detail::trivially_move_assignable_pair<S, F>
    = default;

    /**
     * @brief Moves `other` over this.
     *
     * When the variants differ and constructing the new payload throws, this is unchanged.
     */
    constexpr Result& operator=(Result&& other) noexcept(
        std::is_nothrow_move_constructible_v<S> && std::is_nothrow_move_constructible_v<F> &&
        std::is_nothrow_move_assignable_v<S> && std::is_nothrow_move_assignable_v<F>)
        requires detail::move_assignable_pair<S, F>
    {
        assign_from(std::move(other));
        return *this;
    }

    /** @brief Destroys the payload. Trivial when both payloads are trivially destructible. */
    constexpr ~Result()
        requires detail::trivially_destructible_pair<S, F>
    = default;

    /** @brief Destroys the payload. */
    constexpr ~Result() { destroy(); }

    /**
     * @brief Exchanges the contents of two `Result`s.
     *
     * @param other the other `Result`.
     */
    constexpr void swap(Result& other) noexcept(std::is_nothrow_move_constructible_v<Result> &&
                                                std::is_nothrow_move_assignable_v<Result>)
        requires std::is_move_constructible_v<Result> && std::is_move_assignable_v<Result>
    {
        Result tmp(std::move(other));
        other = std::move(*this);
        *this = std::move(tmp);
    }

    /** @brief Exchanges the contents of two `Result`s. */
    friend constexpr void swap(Result& a, Result& b) noexcept(noexcept(a.swap(b)))
        requires std::is_move_constructible_v<Result> && std::is_move_assignable_v<Result>
    {
        a.swap(b);
    }

    /**
     * @brief Returns a copy: useful to start a chain of moving (rvalue) methods from an lvalue
     * without changing it, as in `r.clone().map(f)`.
     *
     * @return a copy of this.
     */
    [[nodiscard]] constexpr Result clone() const& noexcept(std::is_nothrow_copy_constructible_v<Result>)
        requires std::is_copy_constructible_v<Result>
    {
        return *this;
    }

    /**
     * @brief Replaces the contents with an `Ok` value built in place from `args`, as
     * `std::expected::emplace` does.
     *
     * Like `std::expected`'s, it exists only when building the value can't throw, so the
     * `Result` is never left empty; otherwise assign `Ok(...)`.
     *
     * @code
     * Result<std::string_view, int> r = Err(1);
     * r.emplace("ready");                      // now Ok("ready")
     * @endcode
     *
     * @param args the value's constructor arguments; one lvalue for a reference, which rebinds it.
     * @return the new value.
     */
    template <class... Args>
        requires(!std::is_void_v<T> && detail::in_place_constructible<T, Args&&...> &&
                 (std::is_reference_v<T> || std::is_nothrow_constructible_v<S, Args&&...>))
    constexpr std::add_lvalue_reference_t<T> emplace(Args&&... args) noexcept RESULT_LIFETIMEBOUND {
        destroy();
        detail::construct_payload<T>(std::addressof(val_), std::forward<Args>(args)...);
        flag_.value = true;
        return value_of(*this);
    }

    /** @brief Makes a `Result<void, E>` an `Ok`, as `std::expected<void, E>::emplace()` does. */
    constexpr void emplace() noexcept
        requires std::is_void_v<T>
    {
        destroy();
        construct_void_ok();
        if constexpr (!niche_) {
            flag_.value = true;
        }
    }

    // --- querying the variant -------------------------------------------------------------------

    /**
     * @brief Whether this is an `Ok`.
     *
     * @code
     * Result<int, std::string> x = Ok(-3);
     * assert(x.is_ok());
     * @endcode
     */
    [[nodiscard]] constexpr bool is_ok() const noexcept {
        if constexpr (niche_) {
            return detail::niche_is_empty<E>(err_);
        } else {
            return flag_.value;
        }
    }

    /** @brief Whether this is an `Err`. */
    [[nodiscard]] constexpr bool is_err() const noexcept { return !is_ok(); }

    /**
     * @brief Whether this is an `Ok` whose value matches a predicate.
     *
     * The predicate gets the value as this `Result` is accessed: by reference from an lvalue,
     * moved from an rvalue. For `Result<void, E>` it takes no argument.
     *
     * @code
     * assert(Result<int, Error>(Ok(2)).is_ok_and([](int x) { return x > 1; }));
     * @endcode
     *
     * @param f the predicate.
     * @return `f(value)` for an `Ok`, `false` for an `Err`.
     */
    ///@{
    template <class Fn>
    [[nodiscard]] constexpr bool is_ok_and(Fn&& f) & { return is_ok_and_impl(*this, std::forward<Fn>(f)); }
    template <class Fn>
    [[nodiscard]] constexpr bool is_ok_and(Fn&& f) const& { return is_ok_and_impl(*this, std::forward<Fn>(f)); }
    template <class Fn>
    [[nodiscard]] constexpr bool is_ok_and(Fn&& f) && { return is_ok_and_impl(std::move(*this), std::forward<Fn>(f)); }
    template <class Fn>
    [[nodiscard]] constexpr bool is_ok_and(Fn&& f) const&& {
        return is_ok_and_impl(std::move(*this), std::forward<Fn>(f));
    }
    ///@}

    /**
     * @brief Whether this is an `Err` whose error matches a predicate.
     *
     * @param f the predicate, given the error as this `Result` is accessed.
     * @return `f(error)` for an `Err`, `false` for an `Ok`.
     */
    ///@{
    template <class Fn>
    [[nodiscard]] constexpr bool is_err_and(Fn&& f) & { return is_err_and_impl(*this, std::forward<Fn>(f)); }
    template <class Fn>
    [[nodiscard]] constexpr bool is_err_and(Fn&& f) const& { return is_err_and_impl(*this, std::forward<Fn>(f)); }
    template <class Fn>
    [[nodiscard]] constexpr bool is_err_and(Fn&& f) && { return is_err_and_impl(std::move(*this), std::forward<Fn>(f)); }
    template <class Fn>
    [[nodiscard]] constexpr bool is_err_and(Fn&& f) const&& {
        return is_err_and_impl(std::move(*this), std::forward<Fn>(f));
    }
    ///@}

    // --- extracting the Ok value ----------------------------------------------------------------

    /**
     * @brief The `Ok` value; panics with `msg` on an `Err`.
     *
     * The panic message is `<msg>: <Debug of the error>`. On an lvalue this returns a reference to
     * the value; on an rvalue it moves the value out.
     *
     * @code
     * auto& user = find(users, id).expect("id came from the user list");
     * @endcode
     *
     * @param msg what was expected, for the panic message.
     * @param location the caller's location, for the panic message.
     * @return the value.
     */
    ///@{
    constexpr detail::extract_t<Result&, T> expect(std::string_view msg,
                                                   std::source_location location = std::source_location::current()) & {
        return expect_impl(*this, msg, location);
    }
    constexpr detail::extract_t<const Result&, T> expect(
        std::string_view msg, std::source_location location = std::source_location::current()) const& {
        return expect_impl(*this, msg, location);
    }
    constexpr detail::extract_t<Result&&, T> expect(std::string_view msg,
                                                    std::source_location location = std::source_location::current()) && {
        return expect_impl(std::move(*this), msg, location);
    }
    constexpr detail::extract_t<const Result&&, T> expect(
        std::string_view msg, std::source_location location = std::source_location::current()) const&& {
        return expect_impl(std::move(*this), msg, location);
    }
    ///@}

    /**
     * @brief The `Ok` value; panics on an `Err`.
     *
     * The panic message is ``called `Result::unwrap()` on an `Err` value: <Debug of the error>``.
     * On an lvalue this returns a reference to the value; on an rvalue it moves the value out.
     *
     * @param location the caller's location, for the panic message.
     * @return the value.
     */
    ///@{
    constexpr detail::extract_t<Result&, T> unwrap(std::source_location location = std::source_location::current()) & {
        return unwrap_impl(*this, location);
    }
    constexpr detail::extract_t<const Result&, T> unwrap(
        std::source_location location = std::source_location::current()) const& {
        return unwrap_impl(*this, location);
    }
    constexpr detail::extract_t<Result&&, T> unwrap(std::source_location location = std::source_location::current()) && {
        return unwrap_impl(std::move(*this), location);
    }
    constexpr detail::extract_t<const Result&&, T> unwrap(
        std::source_location location = std::source_location::current()) const&& {
        return unwrap_impl(std::move(*this), location);
    }
    ///@}

    /**
     * @brief The `Ok` value, or `fallback` for an `Err`.
     *
     * `fallback` is evaluated even for an `Ok`; use `unwrap_or_else` to compute it only when
     * needed. For a reference `T`, `fallback` must be an lvalue that `T` can refer to.
     *
     * @param fallback the value returned for an `Err`.
     * @return the value (copied from an lvalue, moved from an rvalue) or `fallback`.
     */
    ///@{
    template <class U>
        requires(!std::is_void_v<T> && detail::payload_constructible<T, U &&> &&
                 (std::is_reference_v<T> || std::is_copy_constructible_v<T>))
    [[nodiscard]] constexpr std::conditional_t<std::is_reference_v<T>, T, std::remove_cv_t<T>> unwrap_or(
        U&& fallback) const& noexcept(detail::nothrow_from_payload<std::remove_cv_t<T>, const Result&, T>() &&
                                      std::is_nothrow_constructible_v<std::remove_cv_t<T>, U&&>) {
        if (is_ok()) {
            return value_of(*this);
        }
        return static_cast<std::conditional_t<std::is_reference_v<T>, T, std::remove_cv_t<T>>>(std::forward<U>(fallback));
    }
    template <class U>
        requires(!std::is_void_v<T> && detail::payload_constructible<T, U &&>)
    [[nodiscard]] constexpr std::conditional_t<std::is_reference_v<T>, T, std::remove_cv_t<T>> unwrap_or(
        U&& fallback) && noexcept(detail::nothrow_from_payload<std::remove_cv_t<T>, Result&&, T>() &&
                                  std::is_nothrow_constructible_v<std::remove_cv_t<T>, U&&>) {
        if (is_ok()) {
            return value_of(std::move(*this));
        }
        return static_cast<std::conditional_t<std::is_reference_v<T>, T, std::remove_cv_t<T>>>(std::forward<U>(fallback));
    }
    ///@}

    /**
     * @brief The `Err` error, or `fallback` for an `Ok`: `std::expected::error_or`, the mirror of
     * `unwrap_or`.
     *
     * For a reference `E`, `fallback` must be an lvalue that `E` can refer to.
     *
     * @param fallback the error returned for an `Ok`.
     * @return the error (copied from an lvalue, moved from an rvalue) or `fallback`.
     */
    ///@{
    template <class G>
        requires(detail::payload_constructible<E, G &&> && (std::is_reference_v<E> || std::is_copy_constructible_v<E>))
    [[nodiscard]] constexpr std::conditional_t<std::is_reference_v<E>, E, std::remove_cv_t<E>> error_or(
        G&& fallback) const& noexcept(detail::nothrow_from_payload<std::remove_cv_t<E>, const Result&, E>() &&
                                      std::is_nothrow_constructible_v<std::remove_cv_t<E>, G&&>) {
        if (!is_ok()) {
            return error_of(*this);
        }
        return static_cast<std::conditional_t<std::is_reference_v<E>, E, std::remove_cv_t<E>>>(std::forward<G>(fallback));
    }
    template <class G>
        requires detail::payload_constructible<E, G&&>
    [[nodiscard]] constexpr std::conditional_t<std::is_reference_v<E>, E, std::remove_cv_t<E>> error_or(
        G&& fallback) && noexcept(detail::nothrow_from_payload<std::remove_cv_t<E>, Result&&, E>() &&
                                  std::is_nothrow_constructible_v<std::remove_cv_t<E>, G&&>) {
        if (!is_ok()) {
            return error_of(std::move(*this));
        }
        return static_cast<std::conditional_t<std::is_reference_v<E>, E, std::remove_cv_t<E>>>(std::forward<G>(fallback));
    }
    ///@}

    /**
     * @brief The `Ok` value, or `f(error)` for an `Err`.
     *
     * @param f called with the error (by reference from an lvalue, moved from an rvalue) only
     * for an `Err`; returns something convertible to `T`.
     * @return the value (copied from an lvalue, moved from an rvalue) or `f(error)`.
     */
    ///@{
    template <class Fn>
        requires(!std::is_void_v<T> && std::is_invocable_v<Fn, detail::forward_like_t<const Result&, E>>)
    [[nodiscard]] constexpr std::conditional_t<std::is_reference_v<T>, T, std::remove_cv_t<T>> unwrap_or_else(
        Fn&& f) const& {
        if (is_ok()) {
            return value_of(*this);
        }
        return std::invoke(std::forward<Fn>(f), error_of(*this));
    }
    template <class Fn>
        requires(!std::is_void_v<T> && std::is_invocable_v<Fn, detail::forward_like_t<Result&&, E>>)
    [[nodiscard]] constexpr std::conditional_t<std::is_reference_v<T>, T, std::remove_cv_t<T>> unwrap_or_else(
        Fn&& f) && {
        if (is_ok()) {
            return value_of(std::move(*this));
        }
        return std::invoke(std::forward<Fn>(f), error_of(std::move(*this)));
    }
    ///@}

    /**
     * @brief The `Ok` value, or a value-initialized `T` (`T{}`) for an `Err`.
     *
     * @return the value (copied from an lvalue, moved from an rvalue) or `T{}`.
     */
    ///@{
    [[nodiscard]] constexpr std::remove_cv_t<T> unwrap_or_default() const& noexcept(
        detail::nothrow_from_payload<std::remove_cv_t<T>, const Result&, T>() &&
        std::is_nothrow_default_constructible_v<std::remove_cv_t<T>>)
        requires(!std::is_void_v<T> && !std::is_reference_v<T> && std::default_initializable<T> &&
                 std::is_copy_constructible_v<T>)
    {
        return is_ok() ? std::remove_cv_t<T>(value_of(*this)) : std::remove_cv_t<T>{};
    }
    [[nodiscard]] constexpr std::remove_cv_t<T> unwrap_or_default() && noexcept(
        detail::nothrow_from_payload<std::remove_cv_t<T>, Result&&, T>() &&
        std::is_nothrow_default_constructible_v<std::remove_cv_t<T>>)
        requires(!std::is_void_v<T> && !std::is_reference_v<T> && std::default_initializable<T>)
    {
        return is_ok() ? std::remove_cv_t<T>(value_of(std::move(*this))) : std::remove_cv_t<T>{};
    }
    ///@}

    /**
     * @brief The `Ok` value, without checking that there is one.
     *
     * Calling it on an `Err` is undefined behaviour. Builds without `NDEBUG` check it anyway and
     * panic like `unwrap()`.
     *
     * @param location the caller's location, for the debug check.
     * @return the value, like `unwrap()`.
     */
    ///@{
    constexpr detail::extract_t<Result&, T> unwrap_unchecked(
        std::source_location location = std::source_location::current()) & {
        return unwrap_unchecked_impl(*this, location);
    }
    constexpr detail::extract_t<const Result&, T> unwrap_unchecked(
        std::source_location location = std::source_location::current()) const& {
        return unwrap_unchecked_impl(*this, location);
    }
    constexpr detail::extract_t<Result&&, T> unwrap_unchecked(
        std::source_location location = std::source_location::current()) && {
        return unwrap_unchecked_impl(std::move(*this), location);
    }
    constexpr detail::extract_t<const Result&&, T> unwrap_unchecked(
        std::source_location location = std::source_location::current()) const&& {
        return unwrap_unchecked_impl(std::move(*this), location);
    }
    ///@}

    /**
     * @brief The `Ok` value of a `Result` that can't be an `Err`, because `E` is `Infallible`.
     *
     * Unlike `unwrap()`, it can't panic, and it only compiles when that is guaranteed.
     *
     * @return the value, like `unwrap()`.
     */
    ///@{
    constexpr detail::extract_t<Result&, T> into_ok() & noexcept
        requires std::is_same_v<std::remove_cvref_t<E>, Infallible>
    {
        return value_of(*this);
    }
    constexpr detail::extract_t<const Result&, T> into_ok() const& noexcept
        requires std::is_same_v<std::remove_cvref_t<E>, Infallible>
    {
        return value_of(*this);
    }
    constexpr detail::extract_t<Result&&, T> into_ok() &&
        noexcept(detail::nothrow_from_payload<detail::extract_t<Result&&, T>, Result&&, T>())
        requires std::is_same_v<std::remove_cvref_t<E>, Infallible>
    {
        return value_of(std::move(*this));
    }
    constexpr detail::extract_t<const Result&&, T> into_ok() const&&
        noexcept(detail::nothrow_from_payload<detail::extract_t<const Result&&, T>, const Result&&, T>())
        requires std::is_same_v<std::remove_cvref_t<E>, Infallible>
    {
        return value_of(std::move(*this));
    }
    ///@}

    // --- extracting the Err value ---------------------------------------------------------------

    /**
     * @brief The `Err` value; panics with `msg` on an `Ok`.
     *
     * The panic message is `<msg>: <Debug of the value>`.
     *
     * @param msg what was expected, for the panic message.
     * @param location the caller's location, for the panic message.
     * @return the error: a reference from an lvalue, moved out of an rvalue.
     */
    ///@{
    constexpr detail::extract_t<Result&, E> expect_err(
        std::string_view msg, std::source_location location = std::source_location::current()) & {
        return expect_err_impl(*this, msg, location);
    }
    constexpr detail::extract_t<const Result&, E> expect_err(
        std::string_view msg, std::source_location location = std::source_location::current()) const& {
        return expect_err_impl(*this, msg, location);
    }
    constexpr detail::extract_t<Result&&, E> expect_err(
        std::string_view msg, std::source_location location = std::source_location::current()) && {
        return expect_err_impl(std::move(*this), msg, location);
    }
    constexpr detail::extract_t<const Result&&, E> expect_err(
        std::string_view msg, std::source_location location = std::source_location::current()) const&& {
        return expect_err_impl(std::move(*this), msg, location);
    }
    ///@}

    /**
     * @brief The `Err` value; panics on an `Ok`.
     *
     * The panic message is ``called `Result::unwrap_err()` on an `Ok` value: <Debug of the value>``.
     *
     * @param location the caller's location, for the panic message.
     * @return the error: a reference from an lvalue, moved out of an rvalue.
     */
    ///@{
    constexpr detail::extract_t<Result&, E> unwrap_err(std::source_location location = std::source_location::current()) & {
        return unwrap_err_impl(*this, location);
    }
    constexpr detail::extract_t<const Result&, E> unwrap_err(
        std::source_location location = std::source_location::current()) const& {
        return unwrap_err_impl(*this, location);
    }
    constexpr detail::extract_t<Result&&, E> unwrap_err(
        std::source_location location = std::source_location::current()) && {
        return unwrap_err_impl(std::move(*this), location);
    }
    constexpr detail::extract_t<const Result&&, E> unwrap_err(
        std::source_location location = std::source_location::current()) const&& {
        return unwrap_err_impl(std::move(*this), location);
    }
    ///@}

    /**
     * @brief The error as an `Err(e)` tag, to return it from a function with another value type:
     * `forward_error` without a macro.
     *
     * @code
     * auto package = parse_entry(entry);
     * if (package.is_err()) {
     *     return std::move(package).propagate();    // converts to any Result<U, E>
     * }
     * @endcode
     *
     * Only on rvalues. Panics on an `Ok`, with ``called `Result::propagate()` on an `Ok` value``.
     *
     * @param location the caller's location, for the panic message.
     * @return `Err(error)`, with the error moved out.
     */
    ///@{
    [[nodiscard]] constexpr auto propagate(std::source_location location = std::source_location::current()) && {
        if (is_ok()) {
            detail::panic_with<T>("called `Result::propagate()` on an `Ok` value: ", val_for_debug(), location);
        }
        return Err(error_of(std::move(*this)));
    }
    [[nodiscard]] constexpr auto propagate(std::source_location location = std::source_location::current()) const&& {
        if (is_ok()) {
            detail::panic_with<T>("called `Result::propagate()` on an `Ok` value: ", val_for_debug(), location);
        }
        return Err(error_of(std::move(*this)));
    }
    void propagate() & = delete;
    void propagate() const& = delete;
    ///@}

    /**
     * @brief The `Err` value, without checking that there is one.
     *
     * Calling it on an `Ok` is undefined behaviour. Builds without `NDEBUG` check it anyway and
     * panic like `unwrap_err()`.
     *
     * @param location the caller's location, for the debug check.
     * @return the error, like `unwrap_err()`.
     */
    ///@{
    constexpr detail::extract_t<Result&, E> unwrap_err_unchecked(
        std::source_location location = std::source_location::current()) & {
        return unwrap_err_unchecked_impl(*this, location);
    }
    constexpr detail::extract_t<const Result&, E> unwrap_err_unchecked(
        std::source_location location = std::source_location::current()) const& {
        return unwrap_err_unchecked_impl(*this, location);
    }
    constexpr detail::extract_t<Result&&, E> unwrap_err_unchecked(
        std::source_location location = std::source_location::current()) && {
        return unwrap_err_unchecked_impl(std::move(*this), location);
    }
    constexpr detail::extract_t<const Result&&, E> unwrap_err_unchecked(
        std::source_location location = std::source_location::current()) const&& {
        return unwrap_err_unchecked_impl(std::move(*this), location);
    }
    ///@}

    /**
     * @brief The `Err` value of a `Result` that can't be an `Ok`, because `T` is `Infallible`.
     *
     * @return the error, like `unwrap_err()`.
     */
    ///@{
    constexpr detail::extract_t<Result&, E> into_err() & noexcept
        requires std::is_same_v<std::remove_cvref_t<T>, Infallible>
    {
        return error_of(*this);
    }
    constexpr detail::extract_t<const Result&, E> into_err() const& noexcept
        requires std::is_same_v<std::remove_cvref_t<T>, Infallible>
    {
        return error_of(*this);
    }
    constexpr detail::extract_t<Result&&, E> into_err() &&
        noexcept(detail::nothrow_from_payload<detail::extract_t<Result&&, E>, Result&&, E>())
        requires std::is_same_v<std::remove_cvref_t<T>, Infallible>
    {
        return error_of(std::move(*this));
    }
    constexpr detail::extract_t<const Result&&, E> into_err() const&&
        noexcept(detail::nothrow_from_payload<detail::extract_t<const Result&&, E>, const Result&&, E>())
        requires std::is_same_v<std::remove_cvref_t<T>, Infallible>
    {
        return error_of(std::move(*this));
    }
    ///@}

    // --- converting to std::optional ------------------------------------------------------------

    /**
     * @brief The `Ok` value as a `std::optional`, discarding the error: Rust's `ok()`.
     *
     * For a reference `T` the optional holds a `std::reference_wrapper` (a reference, from C++26).
     * For `void` it holds a `Unit`.
     *
     * @return the value (copied from an lvalue, moved from an rvalue), or `std::nullopt` for an `Err`.
     */
    ///@{
    [[nodiscard]] constexpr detail::option_t<T> ok() const& noexcept(
        detail::nothrow_from_payload<detail::option_t<T>, const Result&, T, std::in_place_t>()) {
        return ok_impl(*this);
    }
    [[nodiscard]] constexpr detail::option_t<T> ok() && noexcept(
        detail::nothrow_from_payload<detail::option_t<T>, Result&&, T, std::in_place_t>()) {
        return ok_impl(std::move(*this));
    }
    ///@}

    /**
     * @brief The `Err` value as a `std::optional`, discarding the value: Rust's `err()`.
     *
     * @return the error (copied from an lvalue, moved from an rvalue), or `std::nullopt` for an `Ok`.
     */
    ///@{
    [[nodiscard]] constexpr detail::option_t<E> err() const& noexcept(
        detail::nothrow_from_payload<detail::option_t<E>, const Result&, E, std::in_place_t>()) {
        return err_impl(*this);
    }
    [[nodiscard]] constexpr detail::option_t<E> err() && noexcept(
        detail::nothrow_from_payload<detail::option_t<E>, Result&&, E, std::in_place_t>()) {
        return err_impl(std::move(*this));
    }
    ///@}

    /**
     * @brief Turns a `Result<std::optional<X>, E>` into a `std::optional<Result<X, E>>`.
     *
     * `Ok(nullopt)` becomes `nullopt`, `Ok(x)` becomes `optional(Ok(x))` and `Err(e)` becomes
     * `optional(Err(e))`. The free function `result::transpose` goes the other way.
     *
     * @return the transposed value.
     */
    ///@{
    [[nodiscard]] constexpr auto transpose() const&
        requires detail::is_optional_v<T>
    {
        return transpose_impl(*this);
    }
    [[nodiscard]] constexpr auto transpose() &&
        requires detail::is_optional_v<T>
    {
        return transpose_impl(std::move(*this));
    }
    ///@}

    // --- references -----------------------------------------------------------------------------

    /**
     * @brief A `Result` of `const` references to this one's payload: Rust's `as_ref()`.
     *
     * Use it to call consuming methods without moving or copying, as in
     * `r.as_ref().map(f)`. It doesn't exist for rvalues, whose references would dangle.
     *
     * @return `Result<const T&, const E&>` (`Result<void, const E&>` for `void`).
     */
    ///@{
    [[nodiscard]] constexpr Result<detail::as_ref_t<T>, detail::as_ref_t<E>> as_ref() const& noexcept {
        using R = Result<detail::as_ref_t<T>, detail::as_ref_t<E>>;
        if (is_ok()) {
            if constexpr (std::is_void_v<T>) {
                return R(in_place_ok);
            } else {
                return R(in_place_ok, value_of(*this));
            }
        }
        return R(in_place_err, error_of(*this));
    }
    void as_ref() const&& = delete;
    ///@}

    /**
     * @brief A `Result` of mutable references to this one's payload: Rust's `as_mut()`.
     *
     * @return `Result<T&, E&>` (`Result<void, E&>` for `void`).
     */
    ///@{
    [[nodiscard]] constexpr Result<detail::as_mut_t<T>, detail::as_mut_t<E>> as_mut() & noexcept {
        using R = Result<detail::as_mut_t<T>, detail::as_mut_t<E>>;
        if (is_ok()) {
            if constexpr (std::is_void_v<T>) {
                return R(in_place_ok);
            } else {
                return R(in_place_ok, value_of(*this));
            }
        }
        return R(in_place_err, error_of(*this));
    }
    void as_mut() && = delete;
    ///@}

    /**
     * @brief A `Result` of what the value dereferences to, and a reference to the error: Rust's
     * `as_deref()`.
     *
     * What the value dereferences to is decided by `deref_traits`: the pointee of a pointer or
     * smart pointer, a `std::string_view` for a `std::string`, a `std::span` for a vector or array.
     *
     * @code
     * Result<std::string, Error> name = load_name();
     * Result<std::string_view, const Error&> view = name.as_deref();
     * @endcode
     *
     * @return `Result<D, const E&>` where `D` is what `deref_traits` gives for a `const` value.
     */
    ///@{
    template <class V = std::remove_cvref_t<T>>
        requires(!std::is_void_v<T> && detail::derefable<V>)
    [[nodiscard]] constexpr auto as_deref() const& {
        using D = decltype(deref_traits<V>::deref(std::declval<const V&>()));
        using R = Result<D, detail::as_ref_t<E>>;
        if (is_ok()) {
            return R(in_place_ok, deref_traits<V>::deref(static_cast<const V&>(value_of(*this))));
        }
        return R(in_place_err, error_of(*this));
    }
    void as_deref() const&& = delete;
    ///@}

    /**
     * @brief A `Result` of what the value dereferences to, mutably, and a mutable reference to the
     * error: Rust's `as_deref_mut()`.
     *
     * @return `Result<D, E&>` where `D` is what `deref_traits` gives for a mutable value.
     */
    ///@{
    template <class V = std::remove_reference_t<T>>
        requires(!std::is_void_v<T> && !std::is_const_v<V> && detail::derefable_mut<V>)
    [[nodiscard]] constexpr auto as_deref_mut() & {
        using D = decltype(deref_traits<V>::deref(std::declval<V&>()));
        using R = Result<D, detail::as_mut_t<E>>;
        if (is_ok()) {
            return R(in_place_ok, deref_traits<V>::deref(static_cast<V&>(value_of(*this))));
        }
        return R(in_place_err, error_of(*this));
    }
    void as_deref_mut() && = delete;
    ///@}

    /**
     * @brief Copies the referenced value of a `Result<X&, E>` into a `Result<X, E>`: Rust's
     * `copied()`.
     *
     * Only for trivially copyable `X` (Rust's `Copy`); `cloned()` works for any copyable `X`.
     *
     * @return a `Result` that owns a copy of the value; the error is copied or moved.
     */
    ///@{
    [[nodiscard]] constexpr Result<std::remove_cvref_t<T>, E> copied() const& noexcept(
        detail::nothrow_from_payload<std::remove_cvref_t<T>, const Result&, T>() &&
        detail::nothrow_from_payload<E, const Result&, E>())
        requires(std::is_reference_v<T> && std::is_trivially_copyable_v<std::remove_cvref_t<T>> &&
                 std::is_copy_constructible_v<F>)
    {
        return cloned_impl(*this);
    }
    [[nodiscard]] constexpr Result<std::remove_cvref_t<T>, E> copied() && noexcept(
        detail::nothrow_from_payload<std::remove_cvref_t<T>, const Result&, T>() &&
        detail::nothrow_from_payload<E, Result&&, E>())
        requires(std::is_reference_v<T> && std::is_trivially_copyable_v<std::remove_cvref_t<T>>)
    {
        return cloned_impl(std::move(*this));
    }
    ///@}

    /**
     * @brief Copies the referenced value of a `Result<X&, E>` into a `Result<X, E>`: Rust's
     * `cloned()`.
     *
     * @return a `Result` that owns a copy of the value; the error is copied or moved.
     */
    ///@{
    [[nodiscard]] constexpr Result<std::remove_cvref_t<T>, E> cloned() const& noexcept(
        detail::nothrow_from_payload<std::remove_cvref_t<T>, const Result&, T>() &&
        detail::nothrow_from_payload<E, const Result&, E>())
        requires(std::is_reference_v<T> && std::is_copy_constructible_v<std::remove_cvref_t<T>> &&
                 std::is_copy_constructible_v<F>)
    {
        return cloned_impl(*this);
    }
    [[nodiscard]] constexpr Result<std::remove_cvref_t<T>, E> cloned() && noexcept(
        detail::nothrow_from_payload<std::remove_cvref_t<T>, const Result&, T>() &&
        detail::nothrow_from_payload<E, Result&&, E>())
        requires(std::is_reference_v<T> && std::is_copy_constructible_v<std::remove_cvref_t<T>>)
    {
        return cloned_impl(std::move(*this));
    }
    ///@}

    // --- transforming ---------------------------------------------------------------------------

    /**
     * @brief Applies `f` to the `Ok` value and leaves an `Err` untouched: Rust's `map()`.
     *
     * `f` gets the value as this `Result` is accessed (by reference from an lvalue, moved from an
     * rvalue; nothing for `void`) and may return `void`. A returned lvalue reference is kept when
     * this is an lvalue, so `r.map(&User::name)` doesn't copy the name.
     *
     * @code
     * Result<std::size_t, Error> len = read_file(path).map(&std::string::size);
     * @endcode
     *
     * @param f the function, called only for an `Ok`. Anything `std::invoke` accepts.
     * @return `Result<U, E>` with `U` what `f` returns.
     */
    ///@{
    template <class Fn>
        requires detail::invocable_payload<Fn, Result&, T>
    constexpr auto map(Fn&& f) & {
        return map_impl(*this, std::forward<Fn>(f));
    }
    template <class Fn>
        requires detail::invocable_payload<Fn, const Result&, T>
    constexpr auto map(Fn&& f) const& {
        return map_impl(*this, std::forward<Fn>(f));
    }
    template <class Fn>
        requires detail::invocable_payload<Fn, Result&&, T>
    constexpr auto map(Fn&& f) && {
        return map_impl(std::move(*this), std::forward<Fn>(f));
    }
    template <class Fn>
        requires detail::invocable_payload<Fn, const Result&&, T>
    constexpr auto map(Fn&& f) const&& {
        return map_impl(std::move(*this), std::forward<Fn>(f));
    }
    ///@}

    /**
     * @brief Applies `f` to the `Err` value and leaves an `Ok` untouched: Rust's `map_err()`.
     *
     * @code
     * Result<Config, AppError> c = parse(text).map_err([](ParseError e) { return AppError(e); });
     * @endcode
     *
     * @param f the function, called only for an `Err`; must not return `void`.
     * @return `Result<T, G>` with `G` what `f` returns.
     */
    ///@{
    template <class Fn>
        requires std::is_invocable_v<Fn, detail::forward_like_t<Result&, E>>
    constexpr auto map_err(Fn&& f) & {
        return map_err_impl(*this, std::forward<Fn>(f));
    }
    template <class Fn>
        requires std::is_invocable_v<Fn, detail::forward_like_t<const Result&, E>>
    constexpr auto map_err(Fn&& f) const& {
        return map_err_impl(*this, std::forward<Fn>(f));
    }
    template <class Fn>
        requires std::is_invocable_v<Fn, detail::forward_like_t<Result&&, E>>
    constexpr auto map_err(Fn&& f) && {
        return map_err_impl(std::move(*this), std::forward<Fn>(f));
    }
    template <class Fn>
        requires std::is_invocable_v<Fn, detail::forward_like_t<const Result&&, E>>
    constexpr auto map_err(Fn&& f) const&& {
        return map_err_impl(std::move(*this), std::forward<Fn>(f));
    }
    ///@}

    /**
     * @brief `f(value)` for an `Ok`, `fallback` for an `Err`: Rust's `map_or()`.
     *
     * `fallback` is evaluated even for an `Ok`; use `map_or_else` to compute it lazily.
     *
     * @param fallback the result for an `Err`; its type is the return type.
     * @param f the function, called only for an `Ok`; returns something convertible to it.
     * @return `f(value)` or `fallback`.
     */
    ///@{
    template <class U, class Fn>
        requires detail::invocable_payload<Fn, Result&, T>
    [[nodiscard]] constexpr std::remove_cvref_t<U> map_or(U&& fallback, Fn&& f) & {
        return map_or_impl(*this, std::forward<U>(fallback), std::forward<Fn>(f));
    }
    template <class U, class Fn>
        requires detail::invocable_payload<Fn, const Result&, T>
    [[nodiscard]] constexpr std::remove_cvref_t<U> map_or(U&& fallback, Fn&& f) const& {
        return map_or_impl(*this, std::forward<U>(fallback), std::forward<Fn>(f));
    }
    template <class U, class Fn>
        requires detail::invocable_payload<Fn, Result&&, T>
    [[nodiscard]] constexpr std::remove_cvref_t<U> map_or(U&& fallback, Fn&& f) && {
        return map_or_impl(std::move(*this), std::forward<U>(fallback), std::forward<Fn>(f));
    }
    template <class U, class Fn>
        requires detail::invocable_payload<Fn, const Result&&, T>
    [[nodiscard]] constexpr std::remove_cvref_t<U> map_or(U&& fallback, Fn&& f) const&& {
        return map_or_impl(std::move(*this), std::forward<U>(fallback), std::forward<Fn>(f));
    }
    ///@}

    /**
     * @brief `f(value)` for an `Ok`, `fallback(error)` for an `Err`: Rust's `map_or_else()`.
     *
     * As in Rust, the function for the `Err` comes first.
     *
     * @param fallback called with the error, only for an `Err`.
     * @param f called with the value, only for an `Ok`; its return type, without references, is
     * the return type.
     * @return `f(value)` or `fallback(error)`.
     */
    ///@{
    template <class D, class Fn>
        requires detail::invocable_payload<Fn, Result&, T>
    [[nodiscard]] constexpr auto map_or_else(D&& fallback, Fn&& f) & {
        return map_or_else_impl(*this, std::forward<D>(fallback), std::forward<Fn>(f));
    }
    template <class D, class Fn>
        requires detail::invocable_payload<Fn, const Result&, T>
    [[nodiscard]] constexpr auto map_or_else(D&& fallback, Fn&& f) const& {
        return map_or_else_impl(*this, std::forward<D>(fallback), std::forward<Fn>(f));
    }
    template <class D, class Fn>
        requires detail::invocable_payload<Fn, Result&&, T>
    [[nodiscard]] constexpr auto map_or_else(D&& fallback, Fn&& f) && {
        return map_or_else_impl(std::move(*this), std::forward<D>(fallback), std::forward<Fn>(f));
    }
    template <class D, class Fn>
        requires detail::invocable_payload<Fn, const Result&&, T>
    [[nodiscard]] constexpr auto map_or_else(D&& fallback, Fn&& f) const&& {
        return map_or_else_impl(std::move(*this), std::forward<D>(fallback), std::forward<Fn>(f));
    }
    ///@}

    /**
     * @brief `f(value)` for an `Ok`, a value-initialized result for an `Err`: Rust's `map_or_default()`.
     *
     * @param f called with the value, only for an `Ok`; its return type, without references, is
     * the return type, and must be default-initializable.
     * @return `f(value)` or `U{}`.
     */
    ///@{
    template <class Fn>
        requires detail::invocable_payload<Fn, Result&, T>
    [[nodiscard]] constexpr auto map_or_default(Fn&& f) & {
        return map_or_default_impl(*this, std::forward<Fn>(f));
    }
    template <class Fn>
        requires detail::invocable_payload<Fn, const Result&, T>
    [[nodiscard]] constexpr auto map_or_default(Fn&& f) const& {
        return map_or_default_impl(*this, std::forward<Fn>(f));
    }
    template <class Fn>
        requires detail::invocable_payload<Fn, Result&&, T>
    [[nodiscard]] constexpr auto map_or_default(Fn&& f) && {
        return map_or_default_impl(std::move(*this), std::forward<Fn>(f));
    }
    template <class Fn>
        requires detail::invocable_payload<Fn, const Result&&, T>
    [[nodiscard]] constexpr auto map_or_default(Fn&& f) const&& {
        return map_or_default_impl(std::move(*this), std::forward<Fn>(f));
    }
    ///@}

    /**
     * @brief Calls `f` with a `const` reference to the `Ok` value, and returns this: Rust's
     * `inspect()`.
     *
     * @code
     * auto cfg = load(path).inspect([](const Config& c) { log("loaded {}", c.name); });
     * @endcode
     *
     * @param f called only for an `Ok`, with no argument for `void`.
     * @return this `Result`: a reference for an lvalue, moved for an rvalue.
     */
    ///@{
    template <class Fn>
        requires detail::invocable_payload<Fn, const Result&, T>
    constexpr Result& inspect(Fn&& f) & {
        inspect_impl(*this, std::forward<Fn>(f));
        return *this;
    }
    template <class Fn>
        requires detail::invocable_payload<Fn, const Result&, T>
    constexpr const Result& inspect(Fn&& f) const& {
        inspect_impl(*this, std::forward<Fn>(f));
        return *this;
    }
    template <class Fn>
        requires detail::invocable_payload<Fn, const Result&, T>
    constexpr Result inspect(Fn&& f) && {
        inspect_impl(*this, std::forward<Fn>(f));
        return std::move(*this);
    }
    ///@}

    /**
     * @brief Calls `f` with a `const` reference to the `Err` value, and returns this: Rust's
     * `inspect_err()`.
     *
     * @param f called only for an `Err`.
     * @return this `Result`: a reference for an lvalue, moved for an rvalue.
     */
    ///@{
    template <class Fn>
        requires std::is_invocable_v<Fn, detail::as_ref_t<E>>
    constexpr Result& inspect_err(Fn&& f) & {
        inspect_err_impl(*this, std::forward<Fn>(f));
        return *this;
    }
    template <class Fn>
        requires std::is_invocable_v<Fn, detail::as_ref_t<E>>
    constexpr const Result& inspect_err(Fn&& f) const& {
        inspect_err_impl(*this, std::forward<Fn>(f));
        return *this;
    }
    template <class Fn>
        requires std::is_invocable_v<Fn, detail::as_ref_t<E>>
    constexpr Result inspect_err(Fn&& f) && {
        inspect_err_impl(*this, std::forward<Fn>(f));
        return std::move(*this);
    }
    ///@}

    /**
     * @brief `other` if this is an `Ok`, otherwise this `Err`: Rust's `and()`.
     *
     * Named `and_` because `and` is a C++ keyword. `other` is evaluated even for an `Err`; use
     * `and_then` to compute it lazily.
     *
     * @param other the `Result` returned for an `Ok`.
     * @return `other`, or `Err(error)`.
     */
    ///@{
    template <class U>
    constexpr Result<U, E> and_(Result<U, E> other) const& noexcept(
        std::is_nothrow_move_constructible_v<Result<U, E>> && detail::nothrow_from_payload<E, const Result&, E>()) {
        if (is_ok()) {
            return other;
        }
        return Result<U, E>(in_place_err, error_of(*this));
    }
    template <class U>
    constexpr Result<U, E> and_(Result<U, E> other) && noexcept(
        std::is_nothrow_move_constructible_v<Result<U, E>> && detail::nothrow_from_payload<E, Result&&, E>()) {
        if (is_ok()) {
            return other;
        }
        return Result<U, E>(in_place_err, error_of(std::move(*this)));
    }
    ///@}

    /**
     * @brief `f(value)` if this is an `Ok`, otherwise this `Err`: Rust's `and_then()`.
     *
     * The chaining method: each step runs only if the previous one succeeded.
     *
     * @code
     * auto port = read_file(path).and_then(parse_toml).and_then(get_port);
     * @endcode
     *
     * @param f called with the value (as this `Result` is accessed), only for an `Ok`. It must
     * return a `Result<U, E>` with the same error type; convert errors with `map_err` first.
     * @return what `f` returns, or `Err(error)`.
     */
    ///@{
    template <class Fn>
        requires detail::invocable_payload<Fn, Result&, T>
    constexpr auto and_then(Fn&& f) & {
        return and_then_impl(*this, std::forward<Fn>(f));
    }
    template <class Fn>
        requires detail::invocable_payload<Fn, const Result&, T>
    constexpr auto and_then(Fn&& f) const& {
        return and_then_impl(*this, std::forward<Fn>(f));
    }
    template <class Fn>
        requires detail::invocable_payload<Fn, Result&&, T>
    constexpr auto and_then(Fn&& f) && {
        return and_then_impl(std::move(*this), std::forward<Fn>(f));
    }
    template <class Fn>
        requires detail::invocable_payload<Fn, const Result&&, T>
    constexpr auto and_then(Fn&& f) const&& {
        return and_then_impl(std::move(*this), std::forward<Fn>(f));
    }
    ///@}

    /**
     * @brief This `Ok` if it is one, otherwise `other`: Rust's `or()`.
     *
     * Named `or_` because `or` is a C++ keyword. `other` is evaluated even for an `Ok`; use
     * `or_else` to compute it lazily.
     *
     * @param other the `Result` returned for an `Err`.
     * @return `Ok(value)`, or `other`.
     */
    ///@{
    template <class G>
    constexpr Result<T, G> or_(Result<T, G> other) const& noexcept(
        std::is_nothrow_move_constructible_v<Result<T, G>> && detail::nothrow_from_payload<T, const Result&, T>()) {
        if (!is_ok()) {
            return other;
        }
        if constexpr (std::is_void_v<T>) {
            return Result<T, G>(in_place_ok);
        } else {
            return Result<T, G>(in_place_ok, value_of(*this));
        }
    }
    template <class G>
    constexpr Result<T, G> or_(Result<T, G> other) && noexcept(
        std::is_nothrow_move_constructible_v<Result<T, G>> && detail::nothrow_from_payload<T, Result&&, T>()) {
        if (!is_ok()) {
            return other;
        }
        if constexpr (std::is_void_v<T>) {
            return Result<T, G>(in_place_ok);
        } else {
            return Result<T, G>(in_place_ok, value_of(std::move(*this)));
        }
    }
    ///@}

    /**
     * @brief This `Ok` if it is one, otherwise `f(error)`: Rust's `or_else()`.
     *
     * @code
     * auto cfg = load(user_path).or_else([&](const IoError&) { return load(system_path); });
     * @endcode
     *
     * @param f called with the error, only for an `Err`. It must return a `Result<T, G>` with the
     * same value type.
     * @return `Ok(value)`, or what `f` returns.
     */
    ///@{
    template <class Fn>
        requires std::is_invocable_v<Fn, detail::forward_like_t<Result&, E>>
    constexpr auto or_else(Fn&& f) & {
        return or_else_impl(*this, std::forward<Fn>(f));
    }
    template <class Fn>
        requires std::is_invocable_v<Fn, detail::forward_like_t<const Result&, E>>
    constexpr auto or_else(Fn&& f) const& {
        return or_else_impl(*this, std::forward<Fn>(f));
    }
    template <class Fn>
        requires std::is_invocable_v<Fn, detail::forward_like_t<Result&&, E>>
    constexpr auto or_else(Fn&& f) && {
        return or_else_impl(std::move(*this), std::forward<Fn>(f));
    }
    template <class Fn>
        requires std::is_invocable_v<Fn, detail::forward_like_t<const Result&&, E>>
    constexpr auto or_else(Fn&& f) const&& {
        return or_else_impl(std::move(*this), std::forward<Fn>(f));
    }
    ///@}

    /**
     * @brief Removes one level of nesting: `Result<Result<X, E>, E>` to `Result<X, E>`: Rust's
     * `flatten()`.
     *
     * @return the inner `Result` for an `Ok`, or `Err(error)`.
     */
    ///@{
    [[nodiscard]] constexpr auto flatten() const& noexcept(
        detail::nothrow_from_payload<T, const Result&, T>() && detail::nothrow_from_payload<E, const Result&, E>())
        requires(!std::is_reference_v<T> && detail::result_type<T>)
    {
        return flatten_impl(*this);
    }
    [[nodiscard]] constexpr auto flatten() && noexcept(
        detail::nothrow_from_payload<T, Result&&, T>() && detail::nothrow_from_payload<E, Result&&, E>())
        requires(!std::is_reference_v<T> && detail::result_type<T>)
    {
        return flatten_impl(std::move(*this));
    }
    ///@}

    // --- iterating ------------------------------------------------------------------------------

    /**
     * @brief A view of the `Ok` value, read-only: Rust's `iter()`.
     *
     * The view has one element for an `Ok` and none for an `Err`. It refers into this `Result`.
     *
     * @return a `result::Iter`.
     */
    ///@{
    [[nodiscard]] constexpr Iter<std::remove_reference_t<T>> iter() const& noexcept
        requires(!std::is_void_v<T>)
    {
        return Iter<std::remove_reference_t<T>>(is_ok() ? std::addressof(value_of(*this)) : nullptr);
    }
    void iter() const&& = delete;
    ///@}

    /**
     * @brief A view of the `Ok` value, mutable: Rust's `iter_mut()`.
     *
     * @return a `result::IterMut`.
     */
    ///@{
    [[nodiscard]] constexpr IterMut<std::remove_reference_t<T>> iter_mut() & noexcept
        requires(!std::is_void_v<T>)
    {
        return IterMut<std::remove_reference_t<T>>(is_ok() ? std::addressof(value_of(*this)) : nullptr);
    }
    void iter_mut() && = delete;
    ///@}

    /**
     * @brief A view that owns the `Ok` value: Rust's `into_iter()`.
     *
     * For a reference `T` the view refers to the referenced object, like `iter_mut()`.
     *
     * @return a `result::IntoIter` (a `result::IterMut` for references) with the value moved or copied in.
     */
    ///@{
    [[nodiscard]] constexpr auto into_iter() const& noexcept(detail::nothrow_from_payload<T, const Result&, T>())
        requires(!std::is_void_v<T>)
    {
        return into_iter_impl(*this);
    }
    [[nodiscard]] constexpr auto into_iter() && noexcept(detail::nothrow_from_payload<T, Result&&, T>())
        requires(!std::is_void_v<T>)
    {
        return into_iter_impl(std::move(*this));
    }
    ///@}

    /**
     * @brief Makes a `Result` a range of zero or one value, as Rust's `&Result` is
     * `IntoIterator`: `for (auto& v : r)` runs once for an `Ok`.
     *
     * @return a pointer to the value, or `nullptr` for an `Err`.
     */
    ///@{
    [[nodiscard]] constexpr std::remove_reference_t<T>* begin() noexcept RESULT_LIFETIMEBOUND
        requires(!std::is_void_v<T>)
    {
        return is_ok() ? std::addressof(value_of(*this)) : nullptr;
    }
    [[nodiscard]] constexpr const std::remove_reference_t<T>* begin() const noexcept RESULT_LIFETIMEBOUND
        requires(!std::is_void_v<T>)
    {
        return is_ok() ? std::addressof(value_of(*this)) : nullptr;
    }
    ///@}

    /**
     * @brief The end of the range `begin()` starts.
     *
     * @return past the value, or `nullptr` for an `Err`.
     */
    ///@{
    [[nodiscard]] constexpr std::remove_reference_t<T>* end() noexcept RESULT_LIFETIMEBOUND
        requires(!std::is_void_v<T>)
    {
        return is_ok() ? std::addressof(value_of(*this)) + 1 : nullptr;
    }
    [[nodiscard]] constexpr const std::remove_reference_t<T>* end() const noexcept RESULT_LIFETIMEBOUND
        requires(!std::is_void_v<T>)
    {
        return is_ok() ? std::addressof(value_of(*this)) + 1 : nullptr;
    }
    ///@}

    // --- C++ extras -----------------------------------------------------------------------------

    /**
     * @brief Calls one of two functions, depending on the variant: Rust's `match` over a `Result`.
     *
     * @code
     * std::string msg = parse(s).match(
     *     [](int v)               { return std::format("got {}", v); },
     *     [](const ParseError& e) { return std::format("failed: {}", e); });
     * @endcode
     *
     * @param on_ok called with the value (nothing for `void`) for an `Ok`.
     * @param on_err called with the error for an `Err`.
     * @return what the called function returns, converted to the common type of both (or `void`).
     */
    ///@{
    template <class OnOk, class OnErr>
    constexpr decltype(auto) match(OnOk&& on_ok, OnErr&& on_err) & {
        return match_impl(*this, std::forward<OnOk>(on_ok), std::forward<OnErr>(on_err));
    }
    template <class OnOk, class OnErr>
    constexpr decltype(auto) match(OnOk&& on_ok, OnErr&& on_err) const& {
        return match_impl(*this, std::forward<OnOk>(on_ok), std::forward<OnErr>(on_err));
    }
    template <class OnOk, class OnErr>
    constexpr decltype(auto) match(OnOk&& on_ok, OnErr&& on_err) && {
        return match_impl(std::move(*this), std::forward<OnOk>(on_ok), std::forward<OnErr>(on_err));
    }
    template <class OnOk, class OnErr>
    constexpr decltype(auto) match(OnOk&& on_ok, OnErr&& on_err) const&& {
        return match_impl(std::move(*this), std::forward<OnOk>(on_ok), std::forward<OnErr>(on_err));
    }
    ///@}

    /**
     * @brief Whether this is an `Ok` holding a value equal to `x`; the same as `*this == Ok(x)`.
     *
     * @param x the value to compare with.
     */
    template <class U>
        requires(!std::is_void_v<T> && detail::weakly_equality_comparable<std::remove_reference_t<T>, U>)
    [[nodiscard]] constexpr bool contains(const U& x) const noexcept(detail::nothrow_equal<T, U>()) {
        return is_ok() && static_cast<bool>(value_of(*this) == x);
    }

    /**
     * @brief Whether this is an `Err` holding an error equal to `e`; the same as `*this == Err(e)`.
     *
     * @param e the error to compare with.
     */
    template <class G>
        requires detail::weakly_equality_comparable<std::remove_reference_t<E>, G>
    [[nodiscard]] constexpr bool contains_err(const G& e) const noexcept(detail::nothrow_equal<E, G>()) {
        return !is_ok() && static_cast<bool>(error_of(*this) == e);
    }

    /** @brief `std::expected`'s spelling of `is_ok()`. */
    [[nodiscard]] constexpr bool has_value() const noexcept { return is_ok(); }

    /** @brief `std::expected`'s `if (r)`: whether this is an `Ok`. Prefer `is_ok()`. */
    constexpr explicit operator bool() const noexcept { return is_ok(); }

    /**
     * @brief `std::expected`'s spelling of `unwrap()`. It panics on an `Err` instead of throwing
     * `std::bad_expected_access`.
     */
    ///@{
    constexpr detail::extract_t<Result&, T> value(std::source_location location = std::source_location::current()) & {
        return unwrap_impl(*this, location);
    }
    constexpr detail::extract_t<const Result&, T> value(
        std::source_location location = std::source_location::current()) const& {
        return unwrap_impl(*this, location);
    }
    constexpr detail::extract_t<Result&&, T> value(std::source_location location = std::source_location::current()) && {
        return unwrap_impl(std::move(*this), location);
    }
    constexpr detail::extract_t<const Result&&, T> value(
        std::source_location location = std::source_location::current()) const&& {
        return unwrap_impl(std::move(*this), location);
    }
    ///@}

    /** @brief `std::expected`'s spelling of `unwrap_err()`. It panics on an `Ok`. */
    ///@{
    constexpr detail::extract_t<Result&, E> error(std::source_location location = std::source_location::current()) & {
        return unwrap_err_impl(*this, location);
    }
    constexpr detail::extract_t<const Result&, E> error(
        std::source_location location = std::source_location::current()) const& {
        return unwrap_err_impl(*this, location);
    }
    constexpr detail::extract_t<Result&&, E> error(std::source_location location = std::source_location::current()) && {
        return unwrap_err_impl(std::move(*this), location);
    }
    constexpr detail::extract_t<const Result&&, E> error(
        std::source_location location = std::source_location::current()) const&& {
        return unwrap_err_impl(std::move(*this), location);
    }
    ///@}

    /** @brief `std::expected`'s spelling of `unwrap_or()`. */
    ///@{
    template <class U>
        requires requires(const Result& r, U&& u) { r.unwrap_or(std::forward<U>(u)); }
    [[nodiscard]] constexpr auto value_or(U&& fallback) const& {
        return unwrap_or(std::forward<U>(fallback));
    }
    template <class U>
        requires requires(Result&& r, U&& u) { std::move(r).unwrap_or(std::forward<U>(u)); }
    [[nodiscard]] constexpr auto value_or(U&& fallback) && {
        return std::move(*this).unwrap_or(std::forward<U>(fallback));
    }
    ///@}

    /**
     * @brief `std::expected`'s unchecked access to the value: `unwrap_unchecked()`.
     *
     * Undefined behaviour on an `Err`, checked (a panic) in builds without `NDEBUG`. New code
     * should prefer `unwrap()`.
     */
    ///@{
    constexpr detail::extract_t<Result&, T> operator*() & requires(!std::is_void_v<T>) {
        return unwrap_unchecked_impl(*this, std::source_location::current());
    }
    constexpr detail::extract_t<const Result&, T> operator*() const& requires(!std::is_void_v<T>) {
        return unwrap_unchecked_impl(*this, std::source_location::current());
    }
    constexpr detail::extract_t<Result&&, T> operator*() && requires(!std::is_void_v<T>) {
        return unwrap_unchecked_impl(std::move(*this), std::source_location::current());
    }
    constexpr detail::extract_t<const Result&&, T> operator*() const&& requires(!std::is_void_v<T>) {
        return unwrap_unchecked_impl(std::move(*this), std::source_location::current());
    }
    ///@}

    /**
     * @brief `std::expected`'s member access to the value, unchecked like `operator*`.
     */
    ///@{
    constexpr std::remove_reference_t<T>* operator->() noexcept(false) requires(!std::is_void_v<T>) {
        return std::addressof(unwrap_unchecked_impl(*this, std::source_location::current()));
    }
    constexpr const std::remove_reference_t<T>* operator->() const noexcept(false) requires(!std::is_void_v<T>) {
        return std::addressof(unwrap_unchecked_impl(*this, std::source_location::current()));
    }
    ///@}

    /** @brief `std::expected`'s spelling of `map()`. */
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
    template <class Fn>
    constexpr auto transform(Fn&& f) const&& -> decltype(std::move(*this).map(std::forward<Fn>(f))) {
        return std::move(*this).map(std::forward<Fn>(f));
    }
    ///@}

    /** @brief `std::expected`'s spelling of `map_err()`. */
    ///@{
    template <class Fn>
    constexpr auto transform_error(Fn&& f) & -> decltype(this->map_err(std::forward<Fn>(f))) {
        return map_err(std::forward<Fn>(f));
    }
    template <class Fn>
    constexpr auto transform_error(Fn&& f) const& -> decltype(this->map_err(std::forward<Fn>(f))) {
        return map_err(std::forward<Fn>(f));
    }
    template <class Fn>
    constexpr auto transform_error(Fn&& f) && -> decltype(std::move(*this).map_err(std::forward<Fn>(f))) {
        return std::move(*this).map_err(std::forward<Fn>(f));
    }
    template <class Fn>
    constexpr auto transform_error(Fn&& f) const&& -> decltype(std::move(*this).map_err(std::forward<Fn>(f))) {
        return std::move(*this).map_err(std::forward<Fn>(f));
    }
    ///@}

    // --- error context (with <result/error.hpp>) ------------------------------------------------

    /**
     * @brief Adds a message to the error, keeping the old one as its cause: anyhow's `context()`.
     *
     * Needs `<result/error.hpp>`. The error becomes a `result::Error` (a `BasicError<Kind>` stays
     * one), so any error that converts to `Error` works: strings, exceptions, `std::error_code`,
     * formattable types.
     *
     * @code
     * RESULT_TRY_ASSIGN(auto text, read_file(p).context("failed to read the config"));
     * @endcode
     *
     * @param msg the message, anything a `std::string` can be built from.
     * @return `Result<T, Error>`: the value unchanged, or the error with `msg` outermost.
     */
    ///@{
    template <class Msg>
        requires detail::context_error<E> && std::constructible_from<std::string, Msg &&>
    [[nodiscard]] constexpr auto context(Msg&& msg) const& {
        // The message becomes a std::string only for an Err, so the Ok path never allocates.
        return context_impl(*this, [&msg] { return std::string(std::forward<Msg>(msg)); });
    }
    template <class Msg>
        requires detail::context_error<E> && std::constructible_from<std::string, Msg &&>
    [[nodiscard]] constexpr auto context(Msg&& msg) && {
        return context_impl(std::move(*this), [&msg] { return std::string(std::forward<Msg>(msg)); });
    }
    ///@}

    /**
     * @brief Like `context`, with the message computed only for an `Err`: anyhow's
     * `with_context()`.
     *
     * @code
     * parse(text).with_context([&] { return std::format("failed to parse `{}`", path); });
     * @endcode
     *
     * @param f called with no arguments, only for an `Err`; returns the message.
     * @return `Result<T, Error>`: the value unchanged, or the error with `f()` outermost.
     */
    ///@{
    template <class Fn>
        requires detail::context_error<E> && std::is_invocable_v<Fn &&>
    [[nodiscard]] constexpr auto with_context(Fn&& f) const& {
        return context_impl(*this, std::forward<Fn>(f));
    }
    template <class Fn>
        requires detail::context_error<E> && std::is_invocable_v<Fn &&>
    [[nodiscard]] constexpr auto with_context(Fn&& f) && {
        return context_impl(std::move(*this), std::forward<Fn>(f));
    }
    ///@}

    /**
     * @brief Gives the error a kind, unless it already has one (the innermost kind wins): for
     * `Result<T, BasicError<Kind>>`, with `<result/error.hpp>`.
     *
     * @param kind the kind for an error that has none yet.
     * @return the same `Result`, with the kind set on an `Err`.
     */
    ///@{
    template <class K>
        requires detail::kinded_error<E, K> && (!std::is_reference_v<E>) && std::is_copy_constructible_v<Result>
    [[nodiscard]] constexpr Result with_kind(K kind) const& {
        return clone().with_kind(kind);
    }
    template <class K>
        requires detail::kinded_error<E, K> && (!std::is_reference_v<E>)
    [[nodiscard]] constexpr Result with_kind(K kind) && {
        if (is_ok()) {
            return std::move(*this);
        }
        return Result(in_place_err, std::move(err_).with_kind(kind));
    }
    ///@}

#if defined(__cpp_lib_expected)
    /**
     * @brief Converts to `std::expected<T, E>` (C++23), copying or moving the payload.
     *
     * Only for value (non-reference) payloads; `void` maps to `std::expected<void, E>`.
     *
     * @return the equivalent `std::expected`.
     */
    ///@{
    [[nodiscard]] constexpr std::expected<T, E> to_expected() const& noexcept(
        detail::nothrow_from_payload<T, const Result&, T>() && detail::nothrow_from_payload<E, const Result&, E>())
        requires(!std::is_reference_v<T> && !std::is_reference_v<E>)
    {
        return to_expected_impl(*this);
    }
    [[nodiscard]] constexpr std::expected<T, E> to_expected() && noexcept(
        detail::nothrow_from_payload<T, Result&&, T>() && detail::nothrow_from_payload<E, Result&&, E>())
        requires(!std::is_reference_v<T> && !std::is_reference_v<E>)
    {
        return to_expected_impl(std::move(*this));
    }
    ///@}

    /** @brief Converts to `std::expected<T, E>` explicitly: `static_cast<std::expected<T, E>>(r)`. */
    ///@{
    constexpr explicit operator std::expected<T, E>() const&
        requires(!std::is_reference_v<T> && !std::is_reference_v<E>)
    {
        return to_expected_impl(*this);
    }
    constexpr explicit operator std::expected<T, E>() &&
        requires(!std::is_reference_v<T> && !std::is_reference_v<E>)
    {
        return to_expected_impl(std::move(*this));
    }
    ///@}
#endif

#if RESULT_HAS_EXCEPTIONS
    /**
     * @brief The `Ok` value, or throws the error: for API boundaries that report errors with
     * exceptions.
     *
     * What is thrown depends on `E`:
     * - an exception type (derived from `std::exception`): the error itself;
     * - `std::exception_ptr`: the exception it holds, rethrown;
     * - `std::error_code`: a `std::system_error`;
     * - anything else: `result::ErrorException<E>`, holding the error.
     *
     * @return the value, like `unwrap()`.
     */
    ///@{
    constexpr detail::extract_t<const Result&, T> unwrap_or_throw() const& {
        if (!is_ok()) {
            throw_error(error_of(*this));
        }
        if constexpr (!std::is_void_v<T>) {
            return value_of(*this);
        }
    }
    constexpr detail::extract_t<Result&&, T> unwrap_or_throw() && {
        if (!is_ok()) {
            throw_error(error_of(std::move(*this)));
        }
        if constexpr (!std::is_void_v<T>) {
            return value_of(std::move(*this));
        }
    }
    ///@}
#endif

private:
    union {
        S val_;
        F err_;
    };
    static constexpr bool niche_ = std::is_void_v<T> && detail::has_niche<E>;
    RESULT_DETAIL_NO_UNIQUE_ADDRESS detail::VariantFlag<!niche_> flag_;

    /** @brief The value of an `Ok`, qualified like `self`. Undefined for an `Err`. */
    template <class Self>
    static constexpr decltype(auto) value_of(Self&& self) noexcept {
        return detail::unwrap_stored<T, Self&&>(std::forward<Self>(self).val_);
    }

    /** @brief The error of an `Err`, qualified like `self`. Undefined for an `Ok`. */
    template <class Self>
    static constexpr decltype(auto) error_of(Self&& self) noexcept {
        return detail::unwrap_stored<E, Self&&>(std::forward<Self>(self).err_);
    }

    /** @brief Constructs the `Ok` of a `Result<void, E>`: an `Empty`, or `E`'s niche value. */
    constexpr void construct_void_ok() noexcept {
        if constexpr (niche_) {
            std::construct_at(std::addressof(err_), detail::niche_empty<E>());
        } else {
            detail::construct_payload<T>(std::addressof(val_));
        }
    }

    constexpr void destroy() noexcept {
        if constexpr (niche_) {
            std::destroy_at(std::addressof(err_));
            return;
        }
        if (is_ok()) {
            std::destroy_at(std::addressof(val_));
        } else {
            std::destroy_at(std::addressof(err_));
        }
    }

    /**
     * @brief Replaces the active member `old` with `fresh`, built from `args`, keeping `old` if
     * that throws.
     */
    template <class New, class Old, class... Args>
    static constexpr void reinit(New& fresh, Old& old, Args&&... args) {
        if constexpr (std::is_nothrow_constructible_v<New, Args&&...>) {
            std::destroy_at(std::addressof(old));
            std::construct_at(std::addressof(fresh), std::forward<Args>(args)...);
        } else if constexpr (std::is_nothrow_move_constructible_v<New>) {
            New tmp(std::forward<Args>(args)...);
            std::destroy_at(std::addressof(old));
            std::construct_at(std::addressof(fresh), std::move(tmp));
        } else {
            static_assert(std::is_nothrow_move_constructible_v<Old>);
            Old saved(std::move(old));
            std::destroy_at(std::addressof(old));
#if RESULT_HAS_EXCEPTIONS
            try {
                std::construct_at(std::addressof(fresh), std::forward<Args>(args)...);
            } catch (...) {
                std::construct_at(std::addressof(old), std::move(saved));
                throw;
            }
#else
            std::construct_at(std::addressof(fresh), std::forward<Args>(args)...);
#endif
        }
    }

    template <class Other>
    constexpr void assign_from(Other&& other) {
        static_assert(!niche_, "a niche-stored Result is trivially copyable");
        if (is_ok() && other.is_ok()) {
            val_ = std::forward<Other>(other).val_;
        } else if (!is_ok() && !other.is_ok()) {
            err_ = std::forward<Other>(other).err_;
        } else if (is_ok()) {
            reinit(err_, val_, std::forward<Other>(other).err_);
            flag_.value = false;
        } else {
            reinit(val_, err_, std::forward<Other>(other).val_);
            flag_.value = true;
        }
    }

    template <class Self, class Fn>
    static constexpr bool is_ok_and_impl(Self&& self, Fn&& f) {
        if (!self.is_ok()) {
            return false;
        }
        if constexpr (std::is_void_v<T>) {
            return static_cast<bool>(std::invoke(std::forward<Fn>(f)));
        } else {
            return static_cast<bool>(std::invoke(std::forward<Fn>(f), value_of(std::forward<Self>(self))));
        }
    }

    template <class Self, class Fn>
    static constexpr bool is_err_and_impl(Self&& self, Fn&& f) {
        if (self.is_ok()) {
            return false;
        }
        return static_cast<bool>(std::invoke(std::forward<Fn>(f), error_of(std::forward<Self>(self))));
    }

    template <class Self>
    static constexpr detail::extract_t<Self&&, T> expect_impl(Self&& self, std::string_view msg,
                                                              const std::source_location& location) {
        if (!self.is_ok()) {
            detail::panic_expect<E>(msg, error_of(self), location);
        }
        if constexpr (!std::is_void_v<T>) {
            return value_of(std::forward<Self>(self));
        }
    }

    template <class Self>
    static constexpr detail::extract_t<Self&&, T> unwrap_impl(Self&& self, const std::source_location& location) {
        if (!self.is_ok()) {
            detail::panic_with<E>("called `Result::unwrap()` on an `Err` value: ", error_of(self), location);
        }
        if constexpr (!std::is_void_v<T>) {
            return value_of(std::forward<Self>(self));
        }
    }

    template <class Self>
    static constexpr detail::extract_t<Self&&, T> unwrap_unchecked_impl(Self&& self,
                                                                        [[maybe_unused]] const std::source_location& location) {
        if (!self.is_ok()) {
#ifndef NDEBUG
            detail::panic_with<E>("called `Result::unwrap_unchecked()` on an `Err` value: ", error_of(self), location);
#else
            detail::unreachable();
#endif
        }
        if constexpr (!std::is_void_v<T>) {
            return value_of(std::forward<Self>(self));
        }
    }

    template <class Self>
    static constexpr detail::extract_t<Self&&, E> expect_err_impl(Self&& self, std::string_view msg,
                                                                  const std::source_location& location) {
        if (self.is_ok()) {
            detail::panic_expect<T>(msg, self.val_for_debug(), location);
        }
        return error_of(std::forward<Self>(self));
    }

    template <class Self>
    static constexpr detail::extract_t<Self&&, E> unwrap_err_impl(Self&& self, const std::source_location& location) {
        if (self.is_ok()) {
            detail::panic_with<T>("called `Result::unwrap_err()` on an `Ok` value: ", self.val_for_debug(), location);
        }
        return error_of(std::forward<Self>(self));
    }

    template <class Self>
    static constexpr detail::extract_t<Self&&, E> unwrap_err_unchecked_impl(
        Self&& self, [[maybe_unused]] const std::source_location& location) {
        if (self.is_ok()) {
#ifndef NDEBUG
            detail::panic_with<T>("called `Result::unwrap_err_unchecked()` on an `Ok` value: ", self.val_for_debug(),
                                  location);
#else
            detail::unreachable();
#endif
        }
        return error_of(std::forward<Self>(self));
    }

    /** @brief The value as `debug_write_payload` takes it: the referent for references, `Empty` for `void`. */
    constexpr decltype(auto) val_for_debug() const noexcept {
        if constexpr (std::is_void_v<T>) {
            return detail::Empty{};
        } else {
            return value_of(*this);
        }
    }

    template <class Self>
    static constexpr detail::option_t<T> ok_impl(Self&& self) {
        if (!self.is_ok()) {
            return std::nullopt;
        }
        if constexpr (std::is_void_v<T>) {
            return Unit{};
        } else {
            return detail::option_t<T>(std::in_place, value_of(std::forward<Self>(self)));
        }
    }

    template <class Self>
    static constexpr detail::option_t<E> err_impl(Self&& self) {
        if (self.is_ok()) {
            return std::nullopt;
        }
        return detail::option_t<E>(std::in_place, error_of(std::forward<Self>(self)));
    }

    template <class Self>
    static constexpr auto transpose_impl(Self&& self) {
        using R = Result<typename T::value_type, E>;
        if (!self.is_ok()) {
            return std::optional<R>(std::in_place, in_place_err, error_of(std::forward<Self>(self)));
        }
        auto&& inner = value_of(std::forward<Self>(self));
        if (!inner.has_value()) {
            return std::optional<R>();
        }
        return std::optional<R>(std::in_place, in_place_ok, *std::forward<decltype(inner)>(inner));
    }

    template <class Self>
    static constexpr Result<std::remove_cvref_t<T>, E> cloned_impl(Self&& self) {
        using R = Result<std::remove_cvref_t<T>, E>;
        if (self.is_ok()) {
            return R(in_place_ok, value_of(self));
        }
        return R(in_place_err, error_of(std::forward<Self>(self)));
    }

    template <class Self, class Fn>
    static constexpr auto map_impl(Self&& self, Fn&& f) {
        using U = detail::invoke_payload_t<Fn, Self&&, T>;
        using R = Result<detail::mapped_t<Self&&, U>, E>;
        // [[unlikely]] keeps this a branch. Without it, Clang turns the two cheap paths into a
        // select on the flag before map is inlined, and the caller then has to rebuild the whole
        // Result where it could have folded the branch away (about 10% in an and_then chain).
        if (!self.is_ok()) [[unlikely]] {
            return R(in_place_err, error_of(std::forward<Self>(self)));
        }
        if constexpr (std::is_void_v<T> && std::is_void_v<U>) {
            std::invoke(std::forward<Fn>(f));
            return R(in_place_ok);
        } else if constexpr (std::is_void_v<T>) {
            return R(in_place_ok, std::invoke(std::forward<Fn>(f)));
        } else if constexpr (std::is_void_v<U>) {
            std::invoke(std::forward<Fn>(f), value_of(std::forward<Self>(self)));
            return R(in_place_ok);
        } else {
            return R(in_place_ok, std::invoke(std::forward<Fn>(f), value_of(std::forward<Self>(self))));
        }
    }

    template <class Self, class Fn>
    static constexpr auto map_err_impl(Self&& self, Fn&& f) {
        using G = std::invoke_result_t<Fn, detail::forward_like_t<Self&&, E>>;
        static_assert(!std::is_void_v<G>, "map_err: the function must return the new error, not void");
        using R = Result<T, detail::mapped_t<Self&&, G>>;
        if (self.is_ok()) {
            if constexpr (std::is_void_v<T>) {
                return R(in_place_ok);
            } else {
                return R(in_place_ok, value_of(std::forward<Self>(self)));
            }
        }
        return R(in_place_err, std::invoke(std::forward<Fn>(f), error_of(std::forward<Self>(self))));
    }

    template <class Self, class Fn>
    static constexpr decltype(auto) call_with_value(Self&& self, Fn&& f) {
        if constexpr (std::is_void_v<T>) {
            return std::invoke(std::forward<Fn>(f));
        } else {
            return std::invoke(std::forward<Fn>(f), value_of(std::forward<Self>(self)));
        }
    }

    template <class Self, class U, class Fn>
    static constexpr std::remove_cvref_t<U> map_or_impl(Self&& self, U&& fallback, Fn&& f) {
        using Ret = detail::invoke_payload_t<Fn, Self&&, T>;
        static_assert(std::is_convertible_v<Ret, std::remove_cvref_t<U>>,
                      "map_or: the function must return the type of the fallback value");
        if (!self.is_ok()) {
            return std::forward<U>(fallback);
        }
        return call_with_value(std::forward<Self>(self), std::forward<Fn>(f));
    }

    template <class Self, class D, class Fn>
    static constexpr auto map_or_else_impl(Self&& self, D&& fallback, Fn&& f) {
        using U = std::remove_cvref_t<detail::invoke_payload_t<Fn, Self&&, T>>;
        static_assert(std::is_invocable_v<D, detail::forward_like_t<Self&&, E>>,
                      "map_or_else: the first function must accept the error");
        static_assert(std::is_void_v<U> ||
                          std::is_convertible_v<std::invoke_result_t<D, detail::forward_like_t<Self&&, E>>, U>,
                      "map_or_else: the first function must return the type the second one returns");
        if (!self.is_ok()) {
            return static_cast<U>(std::invoke(std::forward<D>(fallback), error_of(std::forward<Self>(self))));
        }
        return static_cast<U>(call_with_value(std::forward<Self>(self), std::forward<Fn>(f)));
    }

    template <class Self, class Fn>
    static constexpr auto map_or_default_impl(Self&& self, Fn&& f) {
        using U = std::remove_cvref_t<detail::invoke_payload_t<Fn, Self&&, T>>;
        static_assert(std::default_initializable<U>,
                      "map_or_default: the function's return type must be default-initializable");
        if (!self.is_ok()) {
            return U{};
        }
        return static_cast<U>(call_with_value(std::forward<Self>(self), std::forward<Fn>(f)));
    }

    template <class Fn>
    static constexpr void inspect_impl(const Result& self, Fn&& f) {
        if (self.is_ok()) {
            call_with_value(self, std::forward<Fn>(f));
        }
    }

    template <class Fn>
    static constexpr void inspect_err_impl(const Result& self, Fn&& f) {
        if (!self.is_ok()) {
            std::invoke(std::forward<Fn>(f), error_of(self));
        }
    }

    template <class Self, class Fn>
    static constexpr auto and_then_impl(Self&& self, Fn&& f) {
        using R = std::remove_cvref_t<detail::invoke_payload_t<Fn, Self&&, T>>;
        static_assert(detail::result_type<R>, "and_then: the function must return a Result");
        if constexpr (detail::result_type<R>) {
            static_assert(std::is_same_v<std::remove_cvref_t<typename R::error_type>, std::remove_cvref_t<E>>,
                          "and_then: the function must return a Result with the same error type; convert the "
                          "error with map_err first");
            if (!self.is_ok()) {
                return R(in_place_err, error_of(std::forward<Self>(self)));
            }
            return static_cast<R>(call_with_value(std::forward<Self>(self), std::forward<Fn>(f)));
        }
    }

    template <class Self, class Fn>
    static constexpr auto or_else_impl(Self&& self, Fn&& f) {
        using R = std::remove_cvref_t<std::invoke_result_t<Fn, detail::forward_like_t<Self&&, E>>>;
        static_assert(detail::result_type<R>, "or_else: the function must return a Result");
        if constexpr (detail::result_type<R>) {
            static_assert(std::is_same_v<std::remove_cvref_t<typename R::value_type>, std::remove_cvref_t<T>>,
                          "or_else: the function must return a Result with the same value type");
            if (self.is_ok()) {
                if constexpr (std::is_void_v<T>) {
                    return R(in_place_ok);
                } else {
                    return R(in_place_ok, value_of(std::forward<Self>(self)));
                }
            }
            return static_cast<R>(std::invoke(std::forward<Fn>(f), error_of(std::forward<Self>(self))));
        }
    }

    template <class Self>
    static constexpr auto flatten_impl(Self&& self) {
        static_assert(std::is_same_v<std::remove_cvref_t<typename T::error_type>, std::remove_cvref_t<E>>,
                      "flatten: the inner Result must have the same error type as the outer one");
        using R = Result<typename T::value_type, E>;
        if (!self.is_ok()) {
            return R(in_place_err, error_of(std::forward<Self>(self)));
        }
        return R(value_of(std::forward<Self>(self)));
    }

    template <class Self, class OnOk, class OnErr>
    static constexpr decltype(auto) match_impl(Self&& self, OnOk&& on_ok, OnErr&& on_err) {
        static_assert(detail::invocable_payload<OnOk, Self&&, T>,
                      "match: the first function must accept the value (no argument for Result<void, E>)");
        static_assert(std::is_invocable_v<OnErr, detail::forward_like_t<Self&&, E>>,
                      "match: the second function must accept the error");
        using A = detail::invoke_payload_t<OnOk, Self&&, T>;
        using B = std::invoke_result_t<OnErr, detail::forward_like_t<Self&&, E>>;
        if constexpr (std::is_void_v<A> && std::is_void_v<B>) {
            if (self.is_ok()) {
                call_with_value(std::forward<Self>(self), std::forward<OnOk>(on_ok));
            } else {
                std::invoke(std::forward<OnErr>(on_err), error_of(std::forward<Self>(self)));
            }
        } else {
            static_assert(requires { typename std::common_type_t<A, B>; },
                          "match: the two functions must return compatible types");
            using C = std::common_type_t<A, B>;
            if (self.is_ok()) {
                return static_cast<C>(call_with_value(std::forward<Self>(self), std::forward<OnOk>(on_ok)));
            }
            return static_cast<C>(std::invoke(std::forward<OnErr>(on_err), error_of(std::forward<Self>(self))));
        }
    }

    template <class Self, class Fn>
    static constexpr auto context_impl(Self&& self, Fn&& message) {
        using Traits = detail::context_traits<std::remove_cvref_t<E>>;
        using R = Result<T, typename Traits::error>;
        if (self.is_ok()) {
            if constexpr (std::is_void_v<T>) {
                return R(in_place_ok);
            } else {
                return R(in_place_ok, value_of(std::forward<Self>(self)));
            }
        }
        return R(in_place_err, Traits::convert(error_of(std::forward<Self>(self)))
                                   .context(std::string(std::invoke(std::forward<Fn>(message)))));
    }

#if defined(__cpp_lib_expected)
    template <class Self>
    static constexpr std::expected<T, E> to_expected_impl(Self&& self) {
        if (!self.is_ok()) {
            return std::expected<T, E>(std::unexpect, error_of(std::forward<Self>(self)));
        }
        if constexpr (std::is_void_v<T>) {
            return std::expected<T, E>();
        } else {
            return std::expected<T, E>(std::in_place, value_of(std::forward<Self>(self)));
        }
    }
#endif

#if RESULT_HAS_EXCEPTIONS
    template <class Error>
    [[noreturn]] static void throw_error(Error&& error) {
        using V = std::remove_cvref_t<Error>;
        if constexpr (std::is_same_v<V, std::exception_ptr>) {
            std::rethrow_exception(error);
        } else if constexpr (std::derived_from<V, std::exception>) {
            throw V(std::forward<Error>(error));
        } else if constexpr (std::is_same_v<V, std::error_code>) {
            throw std::system_error(error);
        } else {
            throw ErrorException<V>(V(std::forward<Error>(error)));
        }
    }
#endif

    template <class Self>
    static constexpr auto into_iter_impl(Self&& self) {
        if constexpr (std::is_reference_v<T>) {
            return IterMut<std::remove_reference_t<T>>(self.is_ok() ? std::addressof(value_of(self)) : nullptr);
        } else if (self.is_ok()) {
            return IntoIter<T>(std::optional<T>(std::in_place, value_of(std::forward<Self>(self))));
        } else {
            return IntoIter<T>();
        }
    }
};

// --- free functions -----------------------------------------------------------------------------

/**
 * @brief Turns a `std::optional<Result<T, E>>` into a `Result<std::optional<T>, E>`; the inverse of
 * `Result::transpose()`.
 *
 * `nullopt` becomes `Ok(nullopt)`, `optional(Ok(x))` becomes `Ok(optional(x))` and
 * `optional(Err(e))` becomes `Err(e)`.
 *
 * @param opt the optional `Result`, copied or moved from.
 * @return the transposed value.
 */
template <class Opt>
    requires detail::is_optional_v<std::remove_cvref_t<Opt>> &&
             detail::result_type<typename std::remove_cvref_t<Opt>::value_type>
[[nodiscard]] constexpr auto transpose(Opt&& opt) {
    using Inner = typename std::remove_cvref_t<Opt>::value_type;
    using T = typename Inner::value_type;
    using E = typename Inner::error_type;
    static_assert(!std::is_void_v<T> && !std::is_reference_v<T>,
                  "transpose: std::optional can't hold void or a reference");
    using R = Result<std::optional<T>, E>;
    if (!opt.has_value()) {
        return R(in_place_ok, std::nullopt);
    }
    auto&& inner = *std::forward<Opt>(opt);
    if (inner.is_ok()) {
        return R(in_place_ok, std::in_place, std::forward<decltype(inner)>(inner).unwrap_unchecked());
    }
    return R(in_place_err, std::forward<decltype(inner)>(inner).unwrap_err_unchecked());
}

/**
 * @brief Whether two `Result`s hold the same variant with equal payloads.
 *
 * The payload types may differ when they compare with `==`.
 */
template <class T, class E, class U, class G>
    requires detail::payloads_equal_comparable<T, U> && detail::weakly_equality_comparable<std::remove_reference_t<E>,
                                                                                            std::remove_reference_t<G>>
[[nodiscard]] constexpr bool operator==(const Result<T, E>& a, const Result<U, G>& b) noexcept(
    detail::nothrow_equal<T, U>() && detail::nothrow_equal<E, G>()) {
    if (a.is_ok() != b.is_ok()) {
        return false;
    }
    if (a.is_ok()) {
        if constexpr (std::is_void_v<T>) {
            return true;
        } else {
            return static_cast<bool>(a.as_ref().unwrap_unchecked() == b.as_ref().unwrap_unchecked());
        }
    }
    return static_cast<bool>(a.as_ref().unwrap_err_unchecked() == b.as_ref().unwrap_err_unchecked());
}

/**
 * @brief Whether `r` is an `Ok` equal to `tag`'s value: `r == Ok(3)`.
 */
template <class T, class E, class U>
    requires detail::payloads_equal_comparable<T, U>
[[nodiscard]] constexpr bool operator==(const Result<T, E>& r, const OkTag<U>& tag) noexcept(
    detail::nothrow_equal<T, U>()) {
    if (!r.is_ok()) {
        return false;
    }
    if constexpr (std::is_void_v<T>) {
        return true;
    } else {
        return static_cast<bool>(r.as_ref().unwrap_unchecked() == tag.value);
    }
}

/**
 * @brief Whether `r` is an `Err` equal to `tag`'s error: `r == Err(e)`.
 */
template <class T, class E, class G>
    requires detail::weakly_equality_comparable<std::remove_reference_t<E>, std::remove_reference_t<G>>
[[nodiscard]] constexpr bool operator==(const Result<T, E>& r, const ErrTag<G>& tag) noexcept(
    detail::nothrow_equal<E, G>()) {
    return r.is_err() && static_cast<bool>(r.as_ref().unwrap_err_unchecked() == tag.value);
}

#if defined(__cpp_lib_expected)
/**
 * @brief Whether `r` is an `Err` equal to `u.error()`, as `std::expected` compares with a
 * `std::unexpected` (C++23).
 */
template <class T, class E, class G>
    requires detail::weakly_equality_comparable<std::remove_reference_t<E>, G>
[[nodiscard]] constexpr bool operator==(const Result<T, E>& r, const std::unexpected<G>& u) noexcept(
    detail::nothrow_equal<E, G>()) {
    return r.is_err() && static_cast<bool>(r.as_ref().unwrap_err_unchecked() == u.error());
}
#endif

/**
 * @brief Orders two `Result`s like Rust: every `Ok` is less than every `Err`; two `Ok`s compare
 * their values and two `Err`s their errors.
 *
 * @return the common comparison category of the two payload comparisons.
 */
template <class T, class E, class U, class G>
    requires detail::payloads_ordered<T, U> && detail::payloads_ordered<E, G>
[[nodiscard]] constexpr std::common_comparison_category_t<typename detail::payload_ordering<T, U>::type,
                                                          typename detail::payload_ordering<E, G>::type>
operator<=>(const Result<T, E>& a, const Result<U, G>& b) noexcept(detail::nothrow_three_way<T, U>() &&
                                                                   detail::nothrow_three_way<E, G>()) {
    if (a.is_ok() != b.is_ok()) {
        return a.is_ok() ? std::strong_ordering::less : std::strong_ordering::greater;
    }
    if (a.is_ok()) {
        if constexpr (std::is_void_v<T>) {
            return std::strong_ordering::equal;
        } else {
            return a.as_ref().unwrap_unchecked() <=> b.as_ref().unwrap_unchecked();
        }
    }
    return a.as_ref().unwrap_err_unchecked() <=> b.as_ref().unwrap_err_unchecked();
}

/**
 * @brief Writes the `Debug` text of `r` (`Ok(3)`, `Err("boom")`) to a stream.
 *
 * @param os the stream.
 * @param r the `Result`.
 * @return `os`.
 */
template <class Traits, class T, class E>
    requires(detail::debug_printable<std::remove_cvref_t<T>> && detail::debug_printable<std::remove_cvref_t<E>>)
std::basic_ostream<char, Traits>& operator<<(std::basic_ostream<char, Traits>& os, const Result<T, E>& r) {
    const std::string text = detail::debug_string(r);
    return os << std::string_view(text);
}

} // namespace result

#include "detail/collect.hpp"
#include "detail/combine.hpp"
#include "detail/interop.hpp"
#include "detail/try.hpp"

/// @cond RESULT_STD_SPECIALIZATIONS
// Hashes a `Result` from its variant and payload, when both payloads are hashable. `Ok(x)` and
// `Err(x)` hash differently.
template <class T, class E>
    requires(std::is_void_v<T> || std::is_default_constructible_v<std::hash<std::remove_cvref_t<T>>>) &&
            std::is_default_constructible_v<std::hash<std::remove_cvref_t<E>>>
struct std::hash<result::Result<T, E>> {
    [[nodiscard]] std::size_t operator()(const result::Result<T, E>& r) const {
        std::size_t payload = 0;
        if (r.is_ok()) {
            if constexpr (!std::is_void_v<T>) {
                payload = std::hash<std::remove_cvref_t<T>>{}(r.as_ref().unwrap_unchecked());
            }
        } else {
            payload = std::hash<std::remove_cvref_t<E>>{}(r.as_ref().unwrap_err_unchecked());
        }
        std::size_t seed = r.is_ok() ? std::size_t{0x51ed27} : std::size_t{0x2c1b3c6d};
        seed ^= payload + std::size_t{0x9e3779b9} + (seed << 6) + (seed >> 2);
        return seed;
    }
};
/// @endcond

#if RESULT_HAS_FORMAT
/**
 * @brief Formats a `Result` with `std::format`.
 *
 * With an empty spec (or `?`), it prints Rust's `Debug` text: `Ok(3)`, `Err("boom")`, `Ok(())`.
 * Any other spec is applied to the payload: `std::format("{:>4}", r)` gives `Ok(   3)`.
 */
template <class T, class E>
    requires(result::detail::debug_printable<std::remove_cvref_t<T>> &&
             result::detail::debug_printable<std::remove_cvref_t<E>>)
struct std::formatter<result::Result<T, E>, char> {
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

    /** @brief Writes `r` to the output. */
    template <class Context>
    auto format(const result::Result<T, E>& r, Context& ctx) const {
        std::string text;
        if (spec_.empty()) {
            text = result::detail::debug_string(r);
        } else if (r.is_ok()) {
            text = "Ok(";
            if constexpr (std::is_void_v<T>) {
                text += "()";
            } else {
                append_with_spec(text, r.as_ref().unwrap_unchecked());
            }
            text += ')';
        } else {
            text = "Err(";
            append_with_spec(text, r.as_ref().unwrap_err_unchecked());
            text += ')';
        }
        return std::copy(text.begin(), text.end(), ctx.out());
    }

private:
    template <class X>
    void append_with_spec(std::string& text, const X& x) const {
        if constexpr (result::detail::std_formattable<X>) {
            std::string fmt = "{:";
            fmt += spec_;
            fmt += '}';
            text += std::vformat(fmt, std::make_format_args(x));
        } else {
#if RESULT_HAS_EXCEPTIONS
            throw std::format_error("this Result's payload can't be formatted with a format spec");
#else
            result::panic("this Result's payload can't be formatted with a format spec");
#endif
        }
    }

    std::string_view spec_;
};

/**
 * @brief Formats a `Result` into a wide string: `std::format(L"{}", r)` gives `Ok(3)` or
 * `Err(L"boom")`'s text, `Err("boom")`.
 *
 * Each payload must have a `std::formatter<X, wchar_t>`; wide strings and characters are quoted.
 * A non-empty spec is applied to the payload, as with `char`.
 */
template <class T, class E>
    requires((std::is_void_v<T> || result::detail::wide_formattable<std::remove_cvref_t<T>>) &&
             result::detail::wide_formattable<std::remove_cvref_t<E>>)
struct std::formatter<result::Result<T, E>, wchar_t> {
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

    /** @brief Writes `r` to the output. */
    template <class Context>
    auto format(const result::Result<T, E>& r, Context& ctx) const {
        std::wstring text;
        if (r.is_ok()) {
            text = L"Ok(";
            if constexpr (std::is_void_v<T>) {
                text += L"()";
            } else {
                result::detail::wide_debug_write_payload<T>(text, r.as_ref().unwrap_unchecked(), spec_);
            }
        } else {
            text = L"Err(";
            result::detail::wide_debug_write_payload<E>(text, r.as_ref().unwrap_err_unchecked(), spec_);
        }
        text += L')';
        return std::copy(text.begin(), text.end(), ctx.out());
    }

private:
    std::wstring_view spec_;
};

/**
 * @brief Writes a `Result`'s wide `Debug` text to a wide stream.
 *
 * @param os the stream.
 * @param r the `Result`.
 * @return `os`.
 */
namespace result {
template <class Traits, class T, class E>
    requires std::semiregular<std::formatter<Result<T, E>, wchar_t>>
std::basic_ostream<wchar_t, Traits>& operator<<(std::basic_ostream<wchar_t, Traits>& os, const Result<T, E>& r) {
    const std::wstring text = std::format(L"{}", r);
    return os << std::wstring_view(text);
}
} // namespace result

#if defined(__cpp_lib_format_ranges)
/** @brief A `Result` is a range of zero or one value, but formats as `Ok(..)`/`Err(..)`, not as a range. */
template <class T, class E>
inline constexpr std::range_format std::format_kind<result::Result<T, E>> = std::range_format::disabled;
#endif
#endif

#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic pop
#endif

#include "macros.hpp"
