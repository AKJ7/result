/**
 * @file interop.hpp
 * @brief Conversions between `Result` and the other ways C++ reports errors: `std::expected`,
 * `std::optional`, exceptions, `errno` and `std::errc`.
 *
 * Included by `result.hpp`; don't include it directly.
 */
#pragma once

#include <cerrno>
#include <charconv>
#include <exception>
#include <functional>
#include <optional>
#include <system_error>
#include <type_traits>
#include <utility>

#if defined(__cpp_lib_expected)
#include <expected>
#endif

namespace result {

// --- std::expected ------------------------------------------------------------------------------

#if defined(__cpp_lib_expected)
namespace detail {

/** @brief True for every `std::expected<T, E>`. */
template <class T>
inline constexpr bool is_expected_v = false;
template <class T, class E>
inline constexpr bool is_expected_v<std::expected<T, E>> = true;

/** @brief Whether `from_expected` can't throw: building the `Result` from the `std::expected` `Exp`'s payload. */
template <class Exp>
[[nodiscard]] constexpr bool nothrow_from_expected() noexcept {
    using V = std::remove_cvref_t<Exp>;
    constexpr bool error = std::is_nothrow_constructible_v<typename V::error_type, decltype(std::declval<Exp&&>().error())>;
    if constexpr (std::is_void_v<typename V::value_type>) {
        return error;
    } else {
        return error && std::is_nothrow_constructible_v<typename V::value_type, decltype(*std::declval<Exp&&>())>;
    }
}

} // namespace detail

/**
 * @brief Converts a `std::expected<T, E>` (C++23) into a `Result<T, E>`.
 *
 * The other direction is `Result::to_expected()`.
 *
 * @param e the `std::expected`, copied or moved from.
 * @return the equivalent `Result`.
 */
template <class Exp>
    requires detail::is_expected_v<std::remove_cvref_t<Exp>>
[[nodiscard]] constexpr auto from_expected(Exp&& e) noexcept(detail::nothrow_from_expected<Exp>()) {
    using V = std::remove_cvref_t<Exp>;
    using R = Result<typename V::value_type, typename V::error_type>;
    if (!e.has_value()) {
        return R(in_place_err, std::forward<Exp>(e).error());
    }
    if constexpr (std::is_void_v<typename V::value_type>) {
        return R(in_place_ok);
    } else {
        return R(in_place_ok, *std::forward<Exp>(e));
    }
}
#endif

// --- std::optional ------------------------------------------------------------------------------

/**
 * @brief `Ok(value)` for an engaged optional, `Err(error)` for an empty one: Rust's
 * `Option::ok_or`.
 *
 * @code
 * Result<User, NotFound> u = result::ok_or(cache.find(id), NotFound{id});
 * @endcode
 *
 * @param opt the optional, copied or moved from.
 * @param error the error for an empty optional; evaluated even when it isn't used.
 * @return the `Result`.
 */
template <class Opt, class G>
    requires detail::is_optional_v<std::remove_cvref_t<Opt>>
[[nodiscard]] constexpr auto ok_or(Opt&& opt, G&& error) noexcept(
    std::is_nothrow_constructible_v<typename std::remove_cvref_t<Opt>::value_type, decltype(*std::declval<Opt&&>())> &&
    std::is_nothrow_constructible_v<std::remove_cvref_t<G>, G&&>) {
    using R = Result<typename std::remove_cvref_t<Opt>::value_type, std::remove_cvref_t<G>>;
    if (opt.has_value()) {
        return R(in_place_ok, *std::forward<Opt>(opt));
    }
    return R(in_place_err, std::forward<G>(error));
}

/**
 * @brief `Ok(value)` for an engaged optional, `Err(f())` for an empty one: Rust's
 * `Option::ok_or_else`.
 *
 * @param opt the optional, copied or moved from.
 * @param f makes the error; called only for an empty optional.
 * @return the `Result`.
 */
template <class Opt, class Fn>
    requires detail::is_optional_v<std::remove_cvref_t<Opt>> && std::is_invocable_v<Fn>
[[nodiscard]] constexpr auto ok_or_else(Opt&& opt, Fn&& f) {
    using R = Result<typename std::remove_cvref_t<Opt>::value_type, std::remove_cvref_t<std::invoke_result_t<Fn>>>;
    if (opt.has_value()) {
        return R(in_place_ok, *std::forward<Opt>(opt));
    }
    return R(in_place_err, std::invoke(std::forward<Fn>(f)));
}

// --- exceptions ---------------------------------------------------------------------------------

#if RESULT_HAS_EXCEPTIONS
/**
 * @brief Calls `f`, turning an exception of type `Ex` into an `Err`.
 *
 * Other exceptions propagate. To catch several types, name a common base class.
 *
 * @code
 * Result<Json, std::runtime_error> j = result::try_call<std::runtime_error>([&] { return Json::parse(s); });
 * @endcode
 *
 * @tparam Ex the exception type to catch (by `const&`; the error is a copy).
 * @param f the function; its return value (or `void`) becomes the `Ok`.
 * @param args the arguments for `f`.
 * @return `Ok(f(args...))`, or `Err(exception)`.
 */
template <class Ex, class Fn, class... Args>
    requires std::is_invocable_v<Fn, Args...>
[[nodiscard]] auto try_call(Fn&& f, Args&&... args) -> Result<std::invoke_result_t<Fn, Args...>, Ex> {
    using T = std::invoke_result_t<Fn, Args...>;
    using R = Result<T, Ex>;
    try {
        if constexpr (std::is_void_v<T>) {
            std::invoke(std::forward<Fn>(f), std::forward<Args>(args)...);
            return R(in_place_ok);
        } else {
            return R(in_place_ok, std::invoke(std::forward<Fn>(f), std::forward<Args>(args)...));
        }
    } catch (const Ex& e) {
        return R(in_place_err, e);
    }
}

/**
 * @brief Calls `f`, turning any exception into an `Err` holding its `std::exception_ptr`: like
 * Rust's `catch_unwind`.
 *
 * @param f the function; its return value (or `void`) becomes the `Ok`.
 * @param args the arguments for `f`.
 * @return `Ok(f(args...))`, or `Err(std::current_exception())`.
 */
template <class Fn, class... Args>
    requires std::is_invocable_v<Fn, Args...>
[[nodiscard]] auto catch_all(Fn&& f, Args&&... args) -> Result<std::invoke_result_t<Fn, Args...>, std::exception_ptr> {
    using T = std::invoke_result_t<Fn, Args...>;
    using R = Result<T, std::exception_ptr>;
    try {
        if constexpr (std::is_void_v<T>) {
            std::invoke(std::forward<Fn>(f), std::forward<Args>(args)...);
            return R(in_place_ok);
        } else {
            return R(in_place_ok, std::invoke(std::forward<Fn>(f), std::forward<Args>(args)...));
        }
    } catch (...) {
        return R(in_place_err, std::current_exception());
    }
}

/**
 * @brief Wraps a throwing function into one that returns a `Result`, catching `Ex`.
 *
 * Useful to put throwing code into a chain:
 * @code
 * auto json = read_file(path).and_then(result::catching<std::runtime_error>(&Json::parse));
 * @endcode
 * (The chain's error type must then be `Ex`.)
 *
 * @tparam Ex the exception type to catch.
 * @param f the throwing function.
 * @return a function object calling `try_call<Ex>(f, args...)`.
 */
template <class Ex, class Fn>
[[nodiscard]] auto catching(Fn&& f) {
    return [fn = std::forward<Fn>(f)](auto&&... args) {
        return try_call<Ex>(fn, std::forward<decltype(args)>(args)...);
    };
}
#endif

// --- error codes --------------------------------------------------------------------------------

/**
 * @brief Checks the return value of a C function that reports failure with `-1` (or a null
 * pointer) and `errno`.
 *
 * Pass the call's result directly, so `errno` is read right after it:
 * @code
 * Result<int, std::error_code> fd = result::from_errno(::open(path, O_RDONLY));
 * @endcode
 *
 * @param ret the return value.
 * @return `Ok(ret)`, or `Err(std::error_code(errno, std::generic_category()))`.
 */
template <class T>
    requires std::is_integral_v<T> || std::is_pointer_v<T>
[[nodiscard]] Result<T, std::error_code> from_errno(T ret) noexcept {
    const int saved = errno;
    bool failed = false;
    if constexpr (std::is_pointer_v<T>) {
        failed = ret == nullptr;
    } else {
        failed = ret == static_cast<T>(-1);
    }
    if (failed) {
        return Result<T, std::error_code>(in_place_err, saved, std::generic_category());
    }
    return Result<T, std::error_code>(in_place_ok, ret);
}

/**
 * @brief Like `from_errno`, for calls whose return value only says whether they failed.
 *
 * @code
 * RESULT_TRY_VOID(result::from_errno_void(::close(fd)));
 * @endcode
 *
 * @param ret the return value; `-1` means failure.
 * @return `Ok()`, or `Err(std::error_code(errno, std::generic_category()))`.
 */
[[nodiscard]] inline Result<void, std::error_code> from_errno_void(int ret) noexcept {
    const int saved = errno;
    if (ret == -1) {
        return Result<void, std::error_code>(in_place_err, saved, std::generic_category());
    }
    return Ok();
}

/**
 * @brief `Ok()` for `std::errc{}`, otherwise `Err(code)`.
 *
 * @param code the error code.
 */
[[nodiscard]] constexpr Result<void, std::errc> from_errc(std::errc code) noexcept {
    if (code == std::errc{}) {
        return Ok();
    }
    return Err(code);
}

/**
 * @brief The result of `std::from_chars`: `Ok(end of the parsed characters)` or `Err(ec)`.
 *
 * @code
 * int value = 0;
 * auto r = result::from_errc(std::from_chars(s.data(), s.data() + s.size(), value));
 * @endcode
 *
 * @param r what `std::from_chars` returned.
 */
[[nodiscard]] constexpr Result<const char*, std::errc> from_errc(std::from_chars_result r) noexcept {
    if (r.ec == std::errc{}) {
        return Ok(r.ptr);
    }
    return Err(r.ec);
}

/**
 * @brief The result of `std::to_chars`: `Ok(end of the written characters)` or `Err(ec)`.
 *
 * @param r what `std::to_chars` returned.
 */
[[nodiscard]] constexpr Result<char*, std::errc> from_errc(std::to_chars_result r) noexcept {
    if (r.ec == std::errc{}) {
        return Ok(r.ptr);
    }
    return Err(r.ec);
}

namespace detail {

/** @brief What `with_ec` returns for a function `Fn` called with an `EC&`: `Result<U, EC>`, `U` without references. */
template <class EC, class Fn>
struct with_ec_result {
    using type = Result<std::remove_cvref_t<std::invoke_result_t<Fn, EC&>>, EC>;
};
template <class EC, class Fn>
    requires std::is_void_v<std::invoke_result_t<Fn, EC&>>
struct with_ec_result<EC, Fn> {
    using type = Result<void, EC>;
};

} // namespace detail

/**
 * @brief Calls a function that reports errors through a `std::error_code&` out-parameter, as
 * `<filesystem>` does, and returns a `Result`.
 *
 * Creates a cleared error code, calls `f(ec)`, and returns `Err(ec)` if `f` set it, otherwise
 * `Ok(r)` with what `f` returned (`Ok()` for a `void` `f`). What `f` returns on failure (such as
 * `file_size`'s `static_cast<std::uintmax_t>(-1)`) is dropped, so it can't be mistaken for a value.
 *
 * @code
 * RESULT_TRY_VOID(result::with_ec([&](auto& ec) { std::filesystem::rename(tmp, file, ec); }));
 *
 * Result<std::uintmax_t, std::error_code> size =
 *     result::with_ec([&](auto& ec) { return std::filesystem::file_size(p, ec); });
 * @endcode
 *
 * @tparam EC the error code type: `std::error_code`, or one that works the same way, such as
 * `boost::system::error_code` (value-initialized means "no error", `bool` means "set").
 * @param f called once with the error code.
 * @return `Result<U, EC>`, with `U` what `f` returns, without references.
 */
template <class EC = std::error_code, class Fn>
[[nodiscard]] constexpr auto with_ec(Fn&& f) noexcept(
    std::is_nothrow_invocable_v<Fn, EC&> && std::is_nothrow_default_constructible_v<EC> &&
    std::is_nothrow_move_constructible_v<EC> &&
    (std::is_void_v<std::invoke_result_t<Fn, EC&>> ||
     std::is_nothrow_constructible_v<std::remove_cvref_t<std::invoke_result_t<Fn, EC&>>,
                                     std::invoke_result_t<Fn, EC&>>)) -> typename detail::with_ec_result<EC, Fn>::type {
    using R = typename detail::with_ec_result<EC, Fn>::type;
    EC ec{};
    if constexpr (std::is_void_v<typename R::value_type>) {
        std::invoke(std::forward<Fn>(f), ec);
        if (ec) {
            return R(in_place_err, std::move(ec));
        }
        return R(in_place_ok);
    } else {
        typename R::value_type value(std::invoke(std::forward<Fn>(f), ec));
        if (ec) {
            return R(in_place_err, std::move(ec));
        }
        return R(in_place_ok, std::move(value));
    }
}

/** @brief Gives `with_ec` a readable error for a function that doesn't take an error code. */
template <class EC = std::error_code, class Fn>
    requires(!std::is_invocable_v<Fn, EC&>)
void with_ec(Fn&&) {
    static_assert(std::is_invocable_v<Fn, EC&>,
                  "with_ec: the function must accept the error code it sets, as a std::error_code& (or EC&)");
}

/** @brief `std::errc` errors convert to `std::error_code`, so `RESULT_TRY` can pass them on. */
template <>
struct error_from<std::error_code, std::errc> {
    static std::error_code convert(std::errc e) noexcept { return std::make_error_code(e); }
};

/** @brief `std::error_code` errors convert to `std::system_error`. */
template <>
struct error_from<std::system_error, std::error_code> {
    static std::system_error convert(const std::error_code& e) { return std::system_error(e); }
};

} // namespace result
