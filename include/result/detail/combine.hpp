/**
 * @file combine.hpp
 * @brief Combining several `Result`s (`zip`, `zip_with`) and returning a `Result` from `main`
 * (Rust's `Termination`).
 *
 * Included by `result.hpp`; don't include it directly.
 */
#pragma once

#include <cstdio>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <tuple>
#include <type_traits>
#include <utility>

namespace result {

namespace detail {

/** @brief The part of `zip`'s tuple one argument contributes: nothing for `void`, its value otherwise. */
template <class R, class T = typename std::remove_cvref_t<R>::value_type>
struct zip_part {
    using type = std::tuple<std::conditional_t<std::is_reference_v<T>, T, std::remove_cv_t<T>>>;
};
template <class R>
struct zip_part<R, void> {
    using type = std::tuple<>;
};
/** @copydoc zip_part */
template <class R>
using zip_part_t = typename zip_part<R>::type;

/** @brief The value of an `Ok` argument of `zip`, as a tuple of zero or one element. */
template <class R>
constexpr zip_part_t<R> zip_value(R&& r) {
    if constexpr (std::is_void_v<typename std::remove_cvref_t<R>::value_type>) {
        return {};
    } else {
        return zip_part_t<R>(std::forward<R>(r).unwrap_unchecked());
    }
}

/** @brief Whether all the error types are the same, ignoring references and cv-qualifiers. */
template <class First, class... Rest>
inline constexpr bool same_errors_v =
    (std::is_same_v<std::remove_cvref_t<typename std::remove_cvref_t<First>::error_type>,
                    std::remove_cvref_t<typename std::remove_cvref_t<Rest>::error_type>> &&
     ...);

} // namespace detail

/**
 * @brief Combines several `Result`s with the same error type into one `Result` of a tuple of
 * their values.
 *
 * `void` results contribute nothing to the tuple. The first `Err`, in argument order, is returned.
 *
 * @code
 * Result<std::tuple<Host, Port>, ConfigError> both = result::zip(get_host(cfg), get_port(cfg));
 * auto [host, port] = std::move(both).unwrap();
 * @endcode
 *
 * @param first the first `Result`, copied from an lvalue and moved from an rvalue.
 * @param results the other `Result`s, likewise.
 * @return `Ok(tuple of the values)`, or the first `Err`.
 */
template <class First, class... Rest>
    requires detail::result_type<First> && (detail::result_type<Rest> && ...)
[[nodiscard]] constexpr auto zip(First&& first, Rest&&... results) {
    static_assert(detail::same_errors_v<First, Rest...>,
                  "zip: every Result must have the same error type; convert them with map_err first");
    using E = std::remove_cvref_t<typename std::remove_cvref_t<First>::error_type>;
    using Tuple = decltype(std::tuple_cat(std::declval<detail::zip_part_t<First>>(),
                                          std::declval<detail::zip_part_t<Rest>>()...));
    using R = Result<Tuple, E>;
    std::optional<R> error;
    auto take_error = [&error](auto&& r) {
        if (!error && r.is_err()) {
            error.emplace(in_place_err, std::forward<decltype(r)>(r).unwrap_err_unchecked());
        }
    };
    take_error(std::forward<First>(first));
    (take_error(std::forward<Rest>(results)), ...);
    if (error) {
        return std::move(*error);
    }
    return R(in_place_ok, std::tuple_cat(detail::zip_value(std::forward<First>(first)),
                                         detail::zip_value(std::forward<Rest>(results))...));
}

/**
 * @brief Calls `f` with the values of several `Result`s, if they are all `Ok`.
 *
 * @code
 * Result<Url, ConfigError> url = result::zip_with(make_url, get_host(cfg), get_port(cfg));
 * @endcode
 *
 * @param f called with every value (`void` results contribute no argument).
 * @param results the `Result`s, which must share their error type.
 * @return `Ok(f(values...))`, or the first `Err`.
 */
template <class Fn, class... Rs>
    requires(sizeof...(Rs) > 0 && (detail::result_type<Rs> && ...))
[[nodiscard]] constexpr auto zip_with(Fn&& f, Rs&&... results) {
    return zip(std::forward<Rs>(results)...).map([&f](auto&& values) {
        return std::apply(std::forward<Fn>(f), std::forward<decltype(values)>(values));
    });
}

/**
 * @brief The exit status for a `Result` returned from `main`: Rust's `Termination`.
 *
 * For an `Err` it prints `Error: <Debug of the error>` to `stderr`, as Rust does.
 *
 * @param r the `Result`.
 * @return 0 for an `Ok`, 1 for an `Err`.
 */
template <class T, class E>
[[nodiscard]] int exit_code(const Result<T, E>& r) {
    if (r.is_ok()) {
        return 0;
    }
    const std::string text = "Error: " + detail::debug_string(r.as_ref().unwrap_err_unchecked()) + "\n";
    std::fputs(text.c_str(), stderr);
    return 1;
}

namespace detail {

/** @brief Calls a `RESULT_MAIN` function with the arguments it takes: none, or the command line. */
template <class Fn>
int run_main(Fn&& f, int argc, char** argv) {
    if constexpr (std::is_invocable_v<Fn, std::span<char*>>) {
        return exit_code(std::invoke(std::forward<Fn>(f), std::span<char*>(argv, static_cast<std::size_t>(argc))));
    } else {
        static_assert(std::is_invocable_v<Fn>, "RESULT_MAIN: the function must take std::span<char*> or nothing");
        return exit_code(std::invoke(std::forward<Fn>(f)));
    }
}

} // namespace detail
} // namespace result

/**
 * @def RESULT_MAIN(fn)
 * @brief Defines `main` to call `fn` and exit like a Rust `main` returning a `Result`.
 *
 * `fn` takes the command line as `std::span<char*>`, or nothing, and returns a `Result`. `Ok`
 * exits with 0; `Err` prints `Error: <Debug of the error>` to `stderr` and exits with 1.
 *
 * @code
 * Result<void, AppError> run(std::span<char*> args);
 * RESULT_MAIN(run)
 * @endcode
 */
#define RESULT_MAIN(fn)                                                                                                   \
    int main(int argc, char** argv) { return ::result::detail::run_main(fn, argc, argv); }
