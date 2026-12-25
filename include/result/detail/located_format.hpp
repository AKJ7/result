/**
 * @file located_format.hpp
 * @brief `detail::LocatedFormat`: a format string checked at compile time that also records where
 * it was written, for `fail` and `Warnings::warn`.
 *
 * Included by `error.hpp` and `diagnosed.hpp`; don't include it directly.
 */
#pragma once

#include "config.hpp"

#if RESULT_HAS_FORMAT

#include <concepts>
#include <format>
#include <source_location>
#include <string_view>

namespace result::detail {

/**
 * @brief A format string that also records where it was written, for `fail` and
 * `Warnings::warn`.
 *
 * Its constructor is `consteval`, so the format string is checked at compile time as
 * `std::format`'s is.
 */
template <class... Args>
struct LocatedFormat {
    /** @brief The checked format string. */
    std::format_string<Args...> fmt;
    /** @brief Where the format string was written. */
    std::source_location location;

    template <class S>
        requires std::convertible_to<const S&, std::string_view>
    consteval LocatedFormat(const S& s, // NOLINT(google-explicit-constructor)
                            std::source_location loc = std::source_location::current())
        : fmt(s), location(loc) {}
};

} // namespace result::detail

#endif
