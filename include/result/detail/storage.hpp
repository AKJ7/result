/**
 * @file storage.hpp
 * @brief How a `Result` stores `void` and reference payloads, and the concepts that decide which
 * constructors exist.
 */
#pragma once

#include <compare>
#include <memory>
#include <optional>
#include <type_traits>
#include <utility>

#include "tags.hpp"

namespace result::detail {

/** @brief What a `void` payload is stored as. */
struct Empty {
    /** @brief All empty payloads are equal. */
    friend constexpr bool operator==(Empty, Empty) noexcept { return true; }
};

/**
 * @brief What a reference payload `R` (an lvalue reference type) is stored as: a pointer.
 *
 * Assigning a `RefBox` rebinds it, like `std::reference_wrapper`.
 */
template <class R>
struct RefBox {
    /** @brief The referenced object. Never null. */
    std::remove_reference_t<R>* ptr;
};

/** @brief The type a payload `T` is stored as. */
template <class T>
using stored_t = std::conditional_t<std::is_void_v<T>, Empty,
                                    std::conditional_t<std::is_reference_v<T>, RefBox<T>, T>>;

/** @brief True for every `Result<T, E>`. */
template <class T>
inline constexpr bool is_result_v = false;
template <class T, class E>
inline constexpr bool is_result_v<Result<T, E>> = true;

/** @brief Satisfied by `Result` types, ignoring references and cv-qualifiers. */
template <class T>
concept result_type = is_result_v<std::remove_cvref_t<T>>;

/** @brief True for every `std::optional<T>`. */
template <class T>
inline constexpr bool is_optional_v = false;
template <class T>
inline constexpr bool is_optional_v<std::optional<T>> = true;

/** @brief True for every `result::Option<T>`. */
template <class T>
inline constexpr bool is_option_v = false;
template <class T>
inline constexpr bool is_option_v<Option<T>> = true;

/** @brief Satisfied by `Option` types, ignoring references and cv-qualifiers. */
template <class T>
concept option_type = is_option_v<std::remove_cvref_t<T>>;

/** @brief Whether a pointer to `From` converts to a pointer to `To`: a reference can bind without a temporary. */
template <class To, class From>
concept binds_reference = std::is_lvalue_reference_v<From> &&
                          std::is_convertible_v<std::remove_reference_t<From>*, std::remove_reference_t<To>*>;

/**
 * @brief Whether a payload of type `T` can be constructed from `Arg`.
 *
 * A reference payload only binds to lvalues of a compatible type, never to a temporary that would
 * dangle.
 */
template <class T, class Arg>
concept payload_constructible = (std::is_reference_v<T> && binds_reference<T, Arg>) ||
                                (!std::is_reference_v<T> && std::is_constructible_v<T, Arg>);

/** @brief Whether the construction of `payload_constructible` is implicit. */
template <class T, class Arg>
concept payload_convertible = (std::is_reference_v<T> && binds_reference<T, Arg>) ||
                              (!std::is_reference_v<T> && std::is_convertible_v<Arg, T>);

/** @brief Whether `error_from<To, From>` has a usable `convert`. */
template <class To, class From>
concept has_error_from = requires(From&& from) {
    { error_from<To, std::remove_cvref_t<From>>::convert(std::forward<From>(from)) } -> std::convertible_to<To>;
};

/** @brief Whether an error payload of type `E` can be constructed from `Arg`, directly or through `error_from`. */
template <class E, class Arg>
concept error_constructible = payload_constructible<E, Arg> || (!std::is_reference_v<E> && has_error_from<E, Arg>);

/** @brief Whether the construction of `error_constructible` is implicit. */
template <class E, class Arg>
concept error_convertible = payload_convertible<E, Arg> || (!std::is_reference_v<E> && has_error_from<E, Arg>);

/** @brief Whether `T` has a usable `niche_traits` specialization. */
template <class T>
concept has_niche = !std::is_reference_v<T> && std::is_trivially_copyable_v<T> && requires(const T& t) {
    { niche_traits<T>::invalid() } -> std::convertible_to<T>;
    { niche_traits<T>::is_invalid(t) } -> std::convertible_to<bool>;
};

/** @brief Whether the payload `T` (a reference, or a type with a niche) has a stored value meaning "empty". */
template <class T>
concept niche_payload = std::is_lvalue_reference_v<T> || has_niche<T>;

/** @brief The stored form of payload `T` that means "empty": a null `RefBox`, or `niche_traits<T>::invalid()`. */
template <class T>
    requires niche_payload<T>
[[nodiscard]] constexpr stored_t<T> niche_empty() noexcept {
    if constexpr (std::is_reference_v<T>) {
        return RefBox<T>{nullptr};
    } else {
        return static_cast<T>(niche_traits<T>::invalid());
    }
}

/** @brief Whether a stored payload `T` is the "empty" value. */
template <class T>
    requires niche_payload<T>
[[nodiscard]] constexpr bool niche_is_empty(const stored_t<T>& stored) noexcept {
    if constexpr (std::is_reference_v<T>) {
        return stored.ptr == nullptr;
    } else {
        return static_cast<bool>(niche_traits<T>::is_invalid(stored));
    }
}

/**
 * @brief The flag a `Result` or `Option` stores for its variant: a `bool`, or nothing when the
 * payload's niche says it.
 */
template <bool Stored>
struct VariantFlag {
    bool value;
};
template <>
struct VariantFlag<false> {
    constexpr explicit VariantFlag(bool) noexcept {}
};

/**
 * @brief How `Result::context` turns an error `E` into an error that carries context: defined by
 * `<result/error.hpp>` (`using error = ...; static error convert(E)`). Empty here, which leaves
 * `context`, `with_context` and `with_kind` out until that header is included.
 */
template <class E>
struct context_traits {};

/** @brief Whether `Result::context` can add context to an error of type `E`. */
template <class E>
concept context_error = requires { typename context_traits<std::remove_cvref_t<E>>::error; };

/** @brief Whether an error of type `E` has a kind of type `K` (see `BasicError`). */
template <class E, class K>
concept kinded_error = requires(std::remove_cvref_t<E> e, K k) { std::move(e).with_kind(k); };

/**
 * @brief Whether constructing the error payload `E` from `Arg`, directly or through
 * `error_from`, can't throw.
 */
template <class E, class Arg>
[[nodiscard]] constexpr bool nothrow_error_constructible() noexcept {
    if constexpr (std::is_reference_v<E>) {
        return true;
    } else if constexpr (std::is_constructible_v<E, Arg>) {
        return std::is_nothrow_constructible_v<E, Arg>;
    } else if constexpr (has_error_from<E, Arg>) {
        using Converted = decltype(error_from<E, std::remove_cvref_t<Arg>>::convert(std::declval<Arg>()));
        return noexcept(error_from<E, std::remove_cvref_t<Arg>>::convert(std::declval<Arg>())) &&
               std::is_nothrow_constructible_v<E, Converted>;
    } else {
        return false;
    }
}

/**
 * @brief Constructs the stored form of payload `T` at `where` from `args`.
 *
 * @param where the union member to construct.
 * @param args nothing for `void`, one lvalue for a reference, constructor arguments otherwise.
 */
template <class T, class... Args>
constexpr void construct_payload(stored_t<T>* where, [[maybe_unused]] Args&&... args) noexcept(
    std::is_void_v<T> || std::is_reference_v<T> || std::is_nothrow_constructible_v<stored_t<T>, Args&&...>) {
    if constexpr (std::is_void_v<T>) {
        std::construct_at(where);
    } else if constexpr (std::is_reference_v<T>) {
        static_assert(sizeof...(Args) == 1, "a reference payload is bound to exactly one lvalue");
        std::remove_reference_t<T>& ref = (args, ...);
        std::construct_at(where, RefBox<T>{std::addressof(ref)});
    } else {
        std::construct_at(where, std::forward<Args>(args)...);
    }
}

/**
 * @brief Constructs the stored form of error payload `E` at `where` from one argument, through
 * `error_from` when `E` can't be constructed from it directly.
 */
template <class E, class Arg>
constexpr void construct_error(stored_t<E>* where, Arg&& arg) noexcept(nothrow_error_constructible<E, Arg&&>()) {
    if constexpr (payload_constructible<E, Arg&&>) {
        construct_payload<E>(where, std::forward<Arg>(arg));
    } else {
        std::construct_at(where, error_from<E, std::remove_cvref_t<Arg>>::convert(std::forward<Arg>(arg)));
    }
}

/**
 * @brief Copies the cv- and reference qualification of `Self` onto `T`: what a payload looks like
 * through a `Result` of that value category.
 *
 * A reference payload `T` stays `T`: a `Result<int&, E>` gives `int&` however it is accessed.
 */
template <class Self, class T>
using forward_like_t = std::conditional_t<
    std::is_reference_v<T>, T,
    std::conditional_t<std::is_lvalue_reference_v<Self>,
                       std::conditional_t<std::is_const_v<std::remove_reference_t<Self>>, const T&, T&>,
                       std::conditional_t<std::is_const_v<std::remove_reference_t<Self>>, const T&&, T&&>>>;

/** @brief Gets the payload `T` out of its stored form, qualified like `Self`. */
template <class T, class Self, class Stored>
constexpr forward_like_t<Self, T> unwrap_stored(Stored&& stored) noexcept {
    if constexpr (std::is_reference_v<T>) {
        return *stored.ptr;
    } else {
        return static_cast<forward_like_t<Self, T>>(stored);
    }
}

/**
 * @brief What a payload `T`, accessed as `Self`, is returned as when it leaves the `Result` for
 * good: a reference into the `Result` for lvalues, a value (moved or copied) for rvalues.
 */
template <class Self, class T>
struct extract {
    using type = std::conditional_t<std::is_reference_v<T> || std::is_lvalue_reference_v<Self>,
                                    forward_like_t<Self, T>, std::remove_cv_t<T>>;
};
template <class Self>
struct extract<Self, void> {
    using type = void;
};
/** @copydoc extract */
template <class Self, class T>
using extract_t = typename extract<Self, T>::type;

/**
 * @brief Whether building a `To` from the payload `P` of a `Result` or `Option` accessed as `Self`
 * can't throw: what `noexcept` says for the members that copy or move a payload out.
 *
 * A `void` payload has nothing to construct from, so it never throws; neither does binding a
 * reference.
 *
 * @tparam Pre arguments that come before the payload, such as `std::in_place_t`.
 */
template <class To, class Self, class P, class... Pre>
[[nodiscard]] constexpr bool nothrow_from_payload() noexcept {
    if constexpr (std::is_void_v<P>) {
        return true;
    } else {
        return std::is_nothrow_constructible_v<To, Pre..., forward_like_t<Self, P>>;
    }
}

/** @brief Whether comparing payloads `A` and `B` with `==` can't throw; `void` payloads are always equal. */
template <class A, class B>
[[nodiscard]] constexpr bool nothrow_equal() noexcept {
    if constexpr (std::is_void_v<A> || std::is_void_v<B>) {
        return true;
    } else {
        return noexcept(static_cast<bool>(std::declval<const std::remove_reference_t<A>&>() ==
                                          std::declval<const std::remove_reference_t<B>&>()));
    }
}

/** @brief Whether comparing payloads `A` and `B` with `<=>` can't throw; `void` payloads are always equal. */
template <class A, class B>
[[nodiscard]] constexpr bool nothrow_three_way() noexcept {
    if constexpr (std::is_void_v<A> || std::is_void_v<B>) {
        return true;
    } else {
        return noexcept(std::declval<const std::remove_reference_t<A>&>() <=>
                        std::declval<const std::remove_reference_t<B>&>());
    }
}

} // namespace result::detail
