/**
 * @file collect.hpp
 * @brief Collecting ranges of `Result`s: Rust's `FromIterator`, `Sum` and `Product` for `Result`.
 *
 * Included by `result.hpp`; don't include it directly.
 */
#pragma once

#include <concepts>
#include <cstddef>
#include <functional>
#include <iterator>
#include <limits>
#include <ranges>
#include <type_traits>
#include <utility>
#include <vector>

namespace result {

namespace detail {

/** @brief The `Result` type of a range's elements. */
template <class Rng>
using range_result_t = std::remove_cvref_t<std::ranges::range_reference_t<Rng>>;

/** @brief Satisfied by input ranges whose elements are `Result`s. */
template <class Rng>
concept result_range = std::ranges::input_range<Rng> && result_type<range_result_t<Rng>>;

/** @brief The error type a collected range reports: the elements' error type, without references. */
template <class Rng>
using range_error_t = std::remove_cvref_t<typename range_result_t<Rng>::error_type>;

/** @brief The value type a collected range holds: the elements' value type, without references. */
template <class Rng>
using range_value_t = std::remove_cvref_t<typename range_result_t<Rng>::value_type>;

/** @brief Appends `value` to `c` with the first of `emplace_back`, `push_back`, `insert(end, v)` and `insert(v)`. */
template <class C, class V>
constexpr void append(C& c, V&& value) {
    if constexpr (requires { c.emplace_back(std::forward<V>(value)); }) {
        c.emplace_back(std::forward<V>(value));
    } else if constexpr (requires { c.push_back(std::forward<V>(value)); }) {
        c.push_back(std::forward<V>(value));
    } else if constexpr (requires { c.insert(c.end(), std::forward<V>(value)); }) {
        c.insert(c.end(), std::forward<V>(value));
    } else {
        static_assert(requires { c.insert(std::forward<V>(value)); },
                      "collect: the container needs emplace_back, push_back or insert");
        c.insert(std::forward<V>(value));
    }
}

/** @brief The adaptor `collect_to` returns. */
template <template <class...> class C>
struct CollectTo {};

/** @brief The adaptor `collect_all_to` returns. */
template <template <class...> class C>
struct CollectAllTo {
    std::size_t max_errors;
};

/** @brief The error container `collect_all` returns: `Errors`, or `std::vector<E>` for `void`. */
template <class Errors, class Rng>
using errors_t = std::conditional_t<std::is_void_v<Errors>, std::vector<range_error_t<Rng>>, Errors>;

} // namespace detail

/**
 * @brief Collects a range of `Result`s into one `Result` of a container: Rust's
 * `iter.collect::<Result<C, E>>()`.
 *
 * Returns the first `Err` without reading further, so an input range (a generator, a stream) is
 * consumed only up to the error. Values are moved out of the range when it yields rvalues.
 *
 * @code
 * Result<std::vector<int>, ParseError> nums =
 *     result::collect<std::vector<int>>(fields | std::views::transform(parse_int));
 * @endcode
 *
 * @tparam C the container: anything with `emplace_back`, `push_back` or `insert`. `void`
 * collects a range of `Result<void, E>` (or discards the values) into a `Result<void, E>`.
 * @param rng the range of `Result`s.
 * @return `Ok(container)` with every value in order, or the first `Err`.
 */
template <class C, detail::result_range Rng>
[[nodiscard]] constexpr Result<C, detail::range_error_t<Rng>> collect(Rng&& rng) {
    using R = Result<C, detail::range_error_t<Rng>>;
    static_assert(!detail::result_type<C>,
                  "collect: name the container, not the Result: collect<std::vector<int>>(range)");
    if constexpr (std::is_void_v<C>) {
        for (auto&& r : rng) {
            if (r.is_err()) {
                return R(in_place_err, std::forward<decltype(r)>(r).unwrap_err_unchecked());
            }
        }
        return R(in_place_ok);
    } else {
        C out;
        if constexpr (std::ranges::sized_range<Rng> && requires { out.reserve(std::size_t{}); }) {
            out.reserve(static_cast<std::size_t>(std::ranges::size(rng)));
        }
        for (auto&& r : rng) {
            if (r.is_err()) {
                return R(in_place_err, std::forward<decltype(r)>(r).unwrap_err_unchecked());
            }
            detail::append(out, std::forward<decltype(r)>(r).unwrap_unchecked());
        }
        return R(in_place_ok, std::move(out));
    }
}

/**
 * @brief A range adaptor for `collect`, deducing the container's element type.
 *
 * @code
 * auto nums = fields | std::views::transform(parse_int) | result::collect_to<std::vector>();
 * // Result<std::vector<int>, ParseError>
 * @endcode
 *
 * @tparam C a container template taking the element type as its first argument.
 */
template <template <class...> class C>
[[nodiscard]] constexpr detail::CollectTo<C> collect_to() noexcept {
    return {};
}

/** @brief Applies `collect_to`: `range | result::collect_to<std::vector>()`. */
template <detail::result_range Rng, template <class...> class C>
[[nodiscard]] constexpr auto operator|(Rng&& rng, detail::CollectTo<C>) {
    return collect<C<detail::range_value_t<Rng>>>(std::forward<Rng>(rng));
}

/**
 * @brief Collects a range of `Result`s into one `Result`, keeping every error: for validation,
 * which should report all problems at once.
 *
 * Unlike `collect`, it reads the whole range (up to `max_errors` errors), so every side effect of
 * the range happens.
 *
 * @code
 * Result<std::vector<Package>, std::vector<ParseError>> all =
 *     result::collect_all<std::vector<Package>>(entries | std::views::transform(parse_entry));
 * @endcode
 *
 * @tparam C the container for the values, as for `collect`; `void` keeps none.
 * @tparam Errors the container for the errors; `std::vector` of the error type by default.
 * @param rng the range of `Result`s.
 * @param max_errors stop reading after this many errors; no limit by default.
 * @return `Ok(container)` with every value if there was no error, otherwise `Err` with every error
 * in order.
 */
template <class C, class Errors = void, detail::result_range Rng>
[[nodiscard]] constexpr Result<C, detail::errors_t<Errors, Rng>> collect_all(
    Rng&& rng, std::size_t max_errors = std::numeric_limits<std::size_t>::max()) {
    using Errs = detail::errors_t<Errors, Rng>;
    using R = Result<C, Errs>;
    static_assert(!detail::result_type<C>,
                  "collect_all: name the container, not the Result: collect_all<std::vector<int>>(range)");
    Errs errors;
    std::size_t error_count = 0;
    if constexpr (std::is_void_v<C>) {
        for (auto&& r : rng) {
            if (r.is_err()) {
                detail::append(errors, std::forward<decltype(r)>(r).unwrap_err_unchecked());
                if (++error_count >= max_errors) {
                    break;
                }
            }
        }
        if (error_count != 0) {
            return R(in_place_err, std::move(errors));
        }
        return R(in_place_ok);
    } else {
        C out;
        for (auto&& r : rng) {
            if (r.is_err()) {
                detail::append(errors, std::forward<decltype(r)>(r).unwrap_err_unchecked());
                if (++error_count >= max_errors) {
                    break;
                }
            } else if (error_count == 0) {
                detail::append(out, std::forward<decltype(r)>(r).unwrap_unchecked());
            }
        }
        if (error_count != 0) {
            return R(in_place_err, std::move(errors));
        }
        return R(in_place_ok, std::move(out));
    }
}

/**
 * @brief A range adaptor for `collect_all`, deducing the container's element type.
 *
 * @code
 * auto all = entries | std::views::transform(parse_entry) | result::collect_all_to<std::vector>();
 * // Result<std::vector<Package>, std::vector<ParseError>>
 * @endcode
 *
 * @tparam C a container template taking the element type as its first argument.
 * @param max_errors stop reading after this many errors; no limit by default.
 */
template <template <class...> class C>
[[nodiscard]] constexpr detail::CollectAllTo<C> collect_all_to(
    std::size_t max_errors = std::numeric_limits<std::size_t>::max()) noexcept {
    return {max_errors};
}

/** @brief Applies `collect_all_to`: `range | result::collect_all_to<std::vector>()`. */
template <detail::result_range Rng, template <class...> class C>
[[nodiscard]] constexpr auto operator|(Rng&& rng, detail::CollectAllTo<C> adaptor) {
    return collect_all<C<detail::range_value_t<Rng>>>(std::forward<Rng>(rng), adaptor.max_errors);
}

namespace detail {

/** @brief Satisfied when `f` maps the elements of `Rng` to `Result`s. */
template <class Rng, class Fn>
concept result_transform = std::ranges::input_range<Rng> && std::is_invocable_v<Fn&, std::ranges::range_reference_t<Rng>> &&
                           result_type<std::invoke_result_t<Fn&, std::ranges::range_reference_t<Rng>>>;

} // namespace detail

/**
 * @brief Maps a range with a function that can fail, and collects the values: `collect` over
 * `rng | std::views::transform(f)`.
 *
 * Stops at the first `Err` without calling `f` on the rest.
 *
 * @code
 * Result<std::vector<int>, ParseError> ports = result::try_transform<std::vector<int>>(args, parse_port);
 * @endcode
 *
 * @tparam C the container for the values, as for `collect`.
 * @param rng the input range.
 * @param f called with each element; returns a `Result` (or, with `<result/option.hpp>`, an
 * `Option`).
 * @return `Ok(container)` with every value in order, or the first `Err`.
 */
template <class C, class Rng, class Fn>
    requires detail::result_transform<Rng, Fn>
[[nodiscard]] constexpr auto try_transform(Rng&& rng, Fn&& f) {
    return collect<C>(std::views::transform(std::forward<Rng>(rng), std::ref(f)));
}

/**
 * @brief Maps a range with a function that can fail, keeping every error: `collect_all` over
 * `rng | std::views::transform(f)`.
 *
 * @tparam C the container for the values, as for `collect_all`.
 * @tparam Errors the container for the errors; `std::vector` of the error type by default.
 * @param rng the input range.
 * @param f called with each element (up to `max_errors` errors); returns a `Result`.
 * @param max_errors stop after this many errors; no limit by default.
 * @return `Ok(container)` with every value if there was no error, otherwise `Err` with every error
 * in order.
 */
template <class C, class Errors = void, class Rng, class Fn>
    requires detail::result_transform<Rng, Fn>
[[nodiscard]] constexpr auto try_transform_all(Rng&& rng, Fn&& f,
                                               std::size_t max_errors = std::numeric_limits<std::size_t>::max()) {
    return collect_all<C, Errors>(std::views::transform(std::forward<Rng>(rng), std::ref(f)), max_errors);
}

/**
 * @brief A range adaptor that maps with a function that can fail: `std::views::transform`, named
 * for its intent, for pipes that end in `collect_to` or `collect_all_to`.
 *
 * @code
 * auto ports = args | result::try_map(parse_port) | result::collect_to<std::vector>();
 * @endcode
 *
 * @param f the function; returns a `Result` or an `Option`.
 * @return the adaptor.
 */
template <class Fn>
[[nodiscard]] constexpr auto try_map(Fn&& f) {
    return std::views::transform(std::forward<Fn>(f));
}

/**
 * @brief The first success among candidates: the first `Ok` of a range of `Result`s, or every
 * error when none succeeds.
 *
 * Reads the range lazily and stops at the first `Ok`, so later candidates aren't computed.
 *
 * @code
 * auto lib = result::first_ok(search_paths | std::views::transform(try_load));
 * // Result<Library, std::vector<Error>>
 * @endcode
 *
 * @tparam Errors the container for the errors; `std::vector` of the error type by default.
 * @param rng the range of `Result`s.
 * @return the first `Ok`, or `Err` with every error in order (empty for an empty range).
 */
template <class Errors = void, detail::result_range Rng>
[[nodiscard]] constexpr Result<detail::range_value_t<Rng>, detail::errors_t<Errors, Rng>> first_ok(Rng&& rng) {
    using R = Result<detail::range_value_t<Rng>, detail::errors_t<Errors, Rng>>;
    detail::errors_t<Errors, Rng> errors;
    for (auto&& r : rng) {
        if (r.is_ok()) {
            if constexpr (std::is_void_v<detail::range_value_t<Rng>>) {
                return R(in_place_ok);
            } else {
                return R(in_place_ok, std::forward<decltype(r)>(r).unwrap_unchecked());
            }
        }
        detail::append(errors, std::forward<decltype(r)>(r).unwrap_err_unchecked());
    }
    return R(in_place_err, std::move(errors));
}

/**
 * @brief Adds up a range of `Result`s: Rust's `Sum` for `Result`.
 *
 * Starts from `T{}` and adds each value with `+=`; returns the first `Err` without reading further.
 *
 * @tparam T the sum's type; by default the elements' value type.
 * @param rng the range of `Result`s.
 * @return `Ok(sum)` or the first `Err`.
 */
template <class T = void, detail::result_range Rng>
[[nodiscard]] constexpr auto sum(Rng&& rng) {
    using V = std::conditional_t<std::is_void_v<T>, detail::range_value_t<Rng>, T>;
    using R = Result<V, detail::range_error_t<Rng>>;
    V total{};
    for (auto&& r : rng) {
        if (r.is_err()) {
            return R(in_place_err, std::forward<decltype(r)>(r).unwrap_err_unchecked());
        }
        total += std::forward<decltype(r)>(r).unwrap_unchecked();
    }
    return R(in_place_ok, std::move(total));
}

/**
 * @brief Multiplies a range of `Result`s: Rust's `Product` for `Result`.
 *
 * Starts from `T(1)` and multiplies with `*=`; returns the first `Err` without reading further.
 *
 * @tparam T the product's type; by default the elements' value type.
 * @param rng the range of `Result`s.
 * @return `Ok(product)` or the first `Err`.
 */
template <class T = void, detail::result_range Rng>
[[nodiscard]] constexpr auto product(Rng&& rng) {
    using V = std::conditional_t<std::is_void_v<T>, detail::range_value_t<Rng>, T>;
    using R = Result<V, detail::range_error_t<Rng>>;
    V total(1);
    for (auto&& r : rng) {
        if (r.is_err()) {
            return R(in_place_err, std::forward<decltype(r)>(r).unwrap_err_unchecked());
        }
        total *= std::forward<decltype(r)>(r).unwrap_unchecked();
    }
    return R(in_place_ok, std::move(total));
}

/**
 * @brief Splits a range of `Result`s into the values and the errors, keeping both: Rust's
 * `itertools::partition_result`.
 *
 * @param rng the range of `Result`s; every element is read.
 * @return the values and the errors, each in order.
 */
template <detail::result_range Rng>
    requires(!std::is_void_v<detail::range_value_t<Rng>>)
[[nodiscard]] constexpr std::pair<std::vector<detail::range_value_t<Rng>>, std::vector<detail::range_error_t<Rng>>>
partition(Rng&& rng) {
    std::pair<std::vector<detail::range_value_t<Rng>>, std::vector<detail::range_error_t<Rng>>> out;
    for (auto&& r : rng) {
        if (r.is_ok()) {
            out.first.push_back(std::forward<decltype(r)>(r).unwrap_unchecked());
        } else {
            out.second.push_back(std::forward<decltype(r)>(r).unwrap_err_unchecked());
        }
    }
    return out;
}

} // namespace result
