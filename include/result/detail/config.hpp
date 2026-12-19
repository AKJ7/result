/**
 * @file config.hpp
 * @brief Feature detection and internal macros shared by every header of the library.
 */
#pragma once

#include <utility>
#include <version>

#include "macro_config.hpp"

/**
 * @def RESULT_HAS_EXCEPTIONS
 * @brief 1 when the library may throw, 0 otherwise.
 *
 * It is 0 when the compiler has exceptions disabled (`-fno-exceptions`) or when the user defines
 * `RESULT_NO_EXCEPTIONS` before including the library. Every translation unit of a program must
 * agree on it.
 */
#if defined(RESULT_NO_EXCEPTIONS) || !(defined(__cpp_exceptions) || defined(__EXCEPTIONS) || defined(_CPPUNWIND))
#define RESULT_HAS_EXCEPTIONS 0
#else
#define RESULT_HAS_EXCEPTIONS 1
#endif

/**
 * @def RESULT_HAS_FORMAT
 * @brief 1 when `<format>` is available and wanted, which enables `std::formatter` support.
 *
 * Define `RESULT_NO_FORMAT` before including the library to leave `<format>` out: it is most of
 * the library's compile time. Panic messages and `operator<<` keep working; only payloads that
 * the library can't print itself become `<unprintable T>`.
 */
#if !defined(RESULT_NO_FORMAT) && defined(__cpp_lib_format) && __cpp_lib_format >= 201907L
#define RESULT_HAS_FORMAT 1
#else
#define RESULT_HAS_FORMAT 0
#endif

/**
 * @def RESULT_LIFETIMEBOUND
 * @brief Marks a member function whose result refers into the object, so Clang warns
 * (`-Wdangling`) when it is called on a temporary: `std::string_view m = make_error().message();`.
 * Empty on other compilers.
 */
#if defined(__clang__)
#define RESULT_LIFETIMEBOUND [[clang::lifetimebound]]
#else
#define RESULT_LIFETIMEBOUND
#endif

/** @cond RESULT_INTERNAL */
#if defined(__GNUC__) || defined(__clang__)
#define RESULT_DETAIL_COLD [[gnu::cold, gnu::noinline]]
#elif defined(_MSC_VER)
#define RESULT_DETAIL_COLD __declspec(noinline)
#else
#define RESULT_DETAIL_COLD
#endif

#if defined(_MSC_VER) && !defined(__clang__)
#define RESULT_DETAIL_NO_UNIQUE_ADDRESS [[msvc::no_unique_address]]
#else
#define RESULT_DETAIL_NO_UNIQUE_ADDRESS [[no_unique_address]]
#endif

/** @endcond */

namespace result::detail {

/**
 * @brief Tells the optimizer that this point is never reached.
 *
 * Reaching it is undefined behaviour.
 */
[[noreturn]] inline void unreachable() noexcept {
#if defined(__cpp_lib_unreachable)
    std::unreachable();
#elif defined(__GNUC__) || defined(__clang__)
    __builtin_unreachable();
#elif defined(_MSC_VER)
    __assume(false);
#endif
}

} // namespace result::detail

