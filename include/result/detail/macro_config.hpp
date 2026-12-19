/**
 * @file macro_config.hpp
 * @brief The settings `<result/macros.hpp>` needs. It includes nothing, so the macros can be
 * included after `import result;`.
 */
#pragma once

/**
 * @def RESULT_HAS_STATEMENT_EXPRESSIONS
 * @brief 1 when the compiler supports GNU statement expressions, which `RESULT_TRY` needs.
 *
 * Detected (GCC and Clang have them, MSVC doesn't); define it to 0 before including the library
 * to check that code doesn't depend on them.
 */
#if !defined(RESULT_HAS_STATEMENT_EXPRESSIONS)
#if defined(__GNUC__) || defined(__clang__)
#define RESULT_HAS_STATEMENT_EXPRESSIONS 1
#else
#define RESULT_HAS_STATEMENT_EXPRESSIONS 0
#endif
#endif

/** @cond RESULT_INTERNAL */
#define RESULT_DETAIL_CAT_IMPL(a, b) a##b
#define RESULT_DETAIL_CAT(a, b) RESULT_DETAIL_CAT_IMPL(a, b)
/** @endcond */
