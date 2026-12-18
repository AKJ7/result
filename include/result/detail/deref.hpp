/**
 * @file deref.hpp
 * @brief `deref_traits`: what `as_deref` and `as_deref_mut` turn a value into, standing in for
 * Rust's `Deref` trait.
 */
#pragma once

#include <array>
#include <cstddef>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace result {

/**
 * @brief What a value of type `T` dereferences to, for `Result::as_deref()` and
 * `Result::as_deref_mut()`.
 *
 * A specialization provides `deref(const T&)`, and `deref(T&)` for `as_deref_mut()`. The library
 * provides them for:
 * - anything with `operator*` (raw and smart pointers, `std::optional`): a reference to the
 *   pointee, `const` for `as_deref()`;
 * - `std::basic_string`: a `std::basic_string_view` (Rust's `String` to `&str`), and a
 *   `std::span` of its characters for `as_deref_mut()`;
 * - `std::vector` and `std::array`: a `std::span` (Rust's `Vec<T>` to `&[T]`).
 *
 * Specialize it for other handle types:
 * @code
 * template <>
 * struct result::deref_traits<Handle> {
 *     static const Widget& deref(const Handle& h) { return h.get(); }
 *     static Widget& deref(Handle& h) { return h.get(); }
 * };
 * @endcode
 *
 * The primary template is empty: `as_deref()` doesn't exist for such types.
 */
template <class T>
struct deref_traits {};

/** @brief Pointer-like types: dereferenced with `operator*`. */
template <class T>
    requires requires(T& t) { *t; }
struct deref_traits<T> {
    /** @brief The pointee, `const`. */
    static constexpr const std::remove_reference_t<decltype(*std::declval<T&>())>& deref(const T& t) noexcept(
        noexcept(*t)) {
        return *t;
    }
    /** @brief The pointee. */
    static constexpr decltype(auto) deref(T& t) noexcept(noexcept(*t)) { return *t; }
};

/** @brief Strings: a string view, or a span of the characters for `as_deref_mut()`. */
template <class C, class Traits, class Alloc>
struct deref_traits<std::basic_string<C, Traits, Alloc>> {
    /** @brief A view of the string. */
    static constexpr std::basic_string_view<C, Traits> deref(const std::basic_string<C, Traits, Alloc>& s) noexcept {
        return s;
    }
    /** @brief The characters, which can be changed but not added or removed. */
    static constexpr std::span<C> deref(std::basic_string<C, Traits, Alloc>& s) noexcept {
        return std::span<C>(s.data(), s.size());
    }
};

/** @brief Vectors: a span of the elements. */
template <class T, class Alloc>
struct deref_traits<std::vector<T, Alloc>> {
    /** @brief A read-only span of the elements. */
    static constexpr std::span<const T> deref(const std::vector<T, Alloc>& v) noexcept { return v; }
    /** @brief A span of the elements. */
    static constexpr std::span<T> deref(std::vector<T, Alloc>& v) noexcept { return v; }
};

/** @brief Arrays: a span of the elements. */
template <class T, std::size_t N>
struct deref_traits<std::array<T, N>> {
    /** @brief A read-only span of the elements. */
    static constexpr std::span<const T, N> deref(const std::array<T, N>& a) noexcept { return a; }
    /** @brief A span of the elements. */
    static constexpr std::span<T, N> deref(std::array<T, N>& a) noexcept { return a; }
};

namespace detail {

/** @brief Satisfied when `deref_traits<T>` can dereference a `const T&`. */
template <class T>
concept derefable = requires(const T& t) { deref_traits<T>::deref(t); };

/** @brief Satisfied when `deref_traits<T>` can dereference a `T&`. */
template <class T>
concept derefable_mut = requires(T& t) { deref_traits<T>::deref(t); };

} // namespace detail
} // namespace result
