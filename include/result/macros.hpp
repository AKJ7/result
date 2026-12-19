/**
 * @file macros.hpp
 * @brief The library's macros: Rust's `?` (`RESULT_TRY`, `RESULT_TRY_ASSIGN`, `RESULT_TRY_VOID`),
 * `RESULT_MAIN`, and `RESULT_ENSURE` and `RESULT_BAIL` for `<result/error.hpp>`.
 *
 * `<result/result.hpp>` includes it. Include it yourself after `import result;`, since a module
 * can't export macros:
 *
 * @code
 * import result;
 * #include <result/macros.hpp>
 * @endcode
 */
#pragma once

#include "detail/macro_config.hpp"

// --- the ? operator -----------------------------------------------------------------------------

/** @cond RESULT_INTERNAL */
#define RESULT_DETAIL_CHECK_RESULT(tmp)                                                                                   \
    static_assert(::result::detail::tryable<decltype(tmp)>,                                                               \
                  "RESULT_TRY needs a Result, std::expected, std::optional, result::Option or a type with a "             \
                  "result::try_traits specialization")

#define RESULT_DETAIL_RETURN_ERR(tmp)                                                                                     \
    if (::result::detail::try_is_break(tmp)) {                                                                            \
        return ::result::detail::try_residual(::std::move(tmp));                                                          \
    }

#define RESULT_DETAIL_TRY(tmp, ...)                                                                                       \
    __extension__({                                                                                                       \
        auto&& tmp = (__VA_ARGS__);                                                                                       \
        RESULT_DETAIL_CHECK_RESULT(tmp);                                                                                  \
        RESULT_DETAIL_RETURN_ERR(tmp)                                                                                     \
        ::result::detail::try_continue(::std::move(tmp));                                                                 \
    })

#define RESULT_DETAIL_TRY_ASSIGN(tmp, decl, ...)                                                                          \
    auto&& tmp = (__VA_ARGS__);                                                                                           \
    RESULT_DETAIL_CHECK_RESULT(tmp);                                                                                      \
    RESULT_DETAIL_RETURN_ERR(tmp)                                                                                         \
    decl = ::result::detail::try_continue(::std::move(tmp))

#define RESULT_DETAIL_TRY_VOID(tmp, ...)                                                                                  \
    do {                                                                                                                  \
        auto&& tmp = (__VA_ARGS__);                                                                                       \
        RESULT_DETAIL_CHECK_RESULT(tmp);                                                                                  \
        RESULT_DETAIL_RETURN_ERR(tmp)                                                                                     \
    } while (false)
/** @endcond */

#if RESULT_HAS_STATEMENT_EXPRESSIONS
/**
 * @def RESULT_TRY(expr)
 * @brief Rust's `?` operator: the `Ok` value of `expr`, or returns its error from the enclosing
 * function.
 *
 * `expr` may be a `Result`, a `std::expected`, a `std::optional`, a `result::Option` or any type
 * with a `result::try_traits` specialization. For a `Result` or a `std::expected`, the enclosing
 * function must return a `Result` (or, in C++23, a `std::expected`) whose error type can be built
 * from `expr`'s (directly, or through `error_from`); for an optional, an optional.
 *
 * @code
 * Result<Config, ConfigError> load(const std::filesystem::path& p) {
 *     auto text = RESULT_TRY(read_file(p));
 *     return Ok(parse(text));
 * }
 * @endcode
 *
 * It is an expression, so it can appear anywhere a value can. It uses GNU statement expressions,
 * so it is only available on GCC and Clang; `RESULT_TRY_ASSIGN` works everywhere. The value is
 * moved out of `expr`, also when `expr` names a variable. A reference value is copied; use
 * `RESULT_TRY_ASSIGN(auto& x, expr)` to keep the reference.
 */
#define RESULT_TRY(...) RESULT_DETAIL_TRY(RESULT_DETAIL_CAT(result_try_, __COUNTER__), __VA_ARGS__)
#else
// Without statement expressions (MSVC), using RESULT_TRY is an error that says what to use instead.
#define RESULT_TRY(...)                                                                                                   \
    ([] {                                                                                                                 \
        static_assert(false, "RESULT_TRY needs GNU statement expressions (GCC or Clang): use "                           \
                             "RESULT_TRY_ASSIGN, RESULT_TRY_VOID or co_await");                                           \
    }(),                                                                                                                  \
     0)
#endif

/**
 * @def RESULT_TRY_ASSIGN(decl, expr)
 * @brief Rust's `let decl = expr?` statement: declares `decl` from the `Ok` value of `expr`, or
 * returns the error of `expr` from the enclosing function.
 *
 * @code
 * RESULT_TRY_ASSIGN(auto toml, parse_toml(text));
 * RESULT_TRY_ASSIGN(const User& user, find(users, id));
 * @endcode
 *
 * Works on every compiler, with the same operands as `RESULT_TRY`. It expands to several
 * statements, so it can't be the body of an `if` without braces.
 */
#define RESULT_TRY_ASSIGN(decl, ...)                                                                                      \
    RESULT_DETAIL_TRY_ASSIGN(RESULT_DETAIL_CAT(result_try_, __COUNTER__), decl, __VA_ARGS__)

/**
 * @def RESULT_TRY_VOID(expr)
 * @brief Rust's `expr?` statement, for a result whose value isn't needed: returns the error of
 * `expr` from the enclosing function, if it has one.
 *
 * @code
 * RESULT_TRY_VOID(validate(config));
 * @endcode
 */
#define RESULT_TRY_VOID(...) RESULT_DETAIL_TRY_VOID(RESULT_DETAIL_CAT(result_try_, __COUNTER__), __VA_ARGS__)

#if defined(RESULT_SHORT_MACROS)
#if RESULT_HAS_STATEMENT_EXPRESSIONS
/** @brief `RESULT_TRY`, when `RESULT_SHORT_MACROS` is defined. */
#define TRY(...) RESULT_TRY(__VA_ARGS__)
#endif
/** @brief `RESULT_TRY_ASSIGN`, when `RESULT_SHORT_MACROS` is defined. */
#define TRY_ASSIGN(decl, ...) RESULT_TRY_ASSIGN(decl, __VA_ARGS__)
/** @brief `RESULT_TRY_VOID`, when `RESULT_SHORT_MACROS` is defined. */
#define TRY_VOID(...) RESULT_TRY_VOID(__VA_ARGS__)
#endif

/**
 * @def RESULT_MAIN(fn)
 * @brief Defines `main` to call `fn` and exit like a Rust `main` returning a `Result`.
 *
 * `fn` takes the command line as `std::span<char*>`, or nothing, and returns a `Result` or an
 * `ExitCode`. `Ok` exits with 0 (or the status of an `Ok(ExitCode)`); `Err` prints
 * `Error: <Debug of the error>` to `stderr` and exits with 1, unless a `termination<E>`
 * specialization says otherwise. See `exit_code`.
 *
 * @code
 * Result<void, AppError> run(std::span<char*> args);
 * RESULT_MAIN(run)
 * @endcode
 */
#define RESULT_MAIN(fn)                                                                                                   \
    int main(int argc, char** argv) { return ::result::detail::run_main(fn, argc, argv); }

/**
 * @def RESULT_ENSURE(cond, fmt, ...)
 * @brief Rust's `anyhow::ensure!`: returns `fail(fmt, ...)` from the enclosing function unless
 * `cond` holds.
 *
 * @code
 * RESULT_ENSURE(port > 0, "port {} is out of range", port);
 * RESULT_ENSURE(ok, ErrorKind::Usage, "unknown flag `{}`", flag);    // with a kind
 * @endcode
 */
#define RESULT_ENSURE(cond, ...)                                                                                          \
    do {                                                                                                                  \
        if (!(cond)) {                                                                                                    \
            return ::result::fail(__VA_ARGS__);                                                                           \
        }                                                                                                                 \
    } while (false)

/**
 * @def RESULT_BAIL(fmt, ...)
 * @brief Rust's `anyhow::bail!`: returns `fail(fmt, ...)` from the enclosing function.
 */
#define RESULT_BAIL(...) return ::result::fail(__VA_ARGS__)
