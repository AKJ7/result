/**
 * @file debug.hpp
 * @brief Rust's `Debug` text for payloads: what panic messages and `std::format` print.
 */
#pragma once

#include <charconv>
#include <concepts>
#include <cstdio>
#include <exception>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <variant>

#include "config.hpp"
#include "storage.hpp"
#include "type_name.hpp"

#if RESULT_HAS_FORMAT
#include <format>
#endif

namespace result::detail {

/** @brief Satisfied by the character types whose strings and characters are quoted. */
template <class C>
concept narrow_char = std::same_as<C, char> || std::same_as<C, char8_t>;

/** @brief Satisfied by the string types `Debug` prints quoted: strings, string views, C strings. */
template <class X>
concept string_like =
    std::same_as<X, std::string> || std::same_as<X, std::string_view> || std::same_as<X, std::u8string> ||
    std::same_as<X, std::u8string_view> || std::same_as<std::decay_t<X>, const char*> ||
    std::same_as<std::decay_t<X>, char*>;

/** @brief Satisfied by types that `std::format("{}", x)` accepts. */
template <class X>
concept std_formattable =
#if RESULT_HAS_FORMAT
    std::semiregular<std::formatter<X, char>>;
#else
    false;
#endif

/** @brief Satisfied by every type `debug_write` prints as more than `<unprintable T>`. */
template <class X>
concept debug_printable =
    std::is_void_v<X> || result_type<X> || is_optional_v<X> || is_option_v<X> || std::same_as<X, Unit> || std::same_as<X, bool> ||
    narrow_char<X> || string_like<X> || std::same_as<X, std::error_code> || std::derived_from<X, std::exception> ||
    std::is_enum_v<X> || std::is_pointer_v<X> || std::is_arithmetic_v<X> || std_formattable<X>;

/**
 * @brief Appends `c` to `out` escaped the way Rust's `Debug` escapes characters in quotes.
 *
 * @param out the text being built.
 * @param c the character; bytes of multi-byte UTF-8 sequences are copied unchanged.
 * @param quote the quote being used, `'` or `"`, which is escaped.
 */
inline void escape_into(std::string& out, char c, char quote) {
    switch (c) {
    case '\t': out += "\\t"; return;
    case '\r': out += "\\r"; return;
    case '\n': out += "\\n"; return;
    case '\\': out += "\\\\"; return;
    case '\0': out += "\\0"; return;
    default: break;
    }
    if (c == quote) {
        out += '\\';
        out += c;
        return;
    }
    const auto byte = static_cast<unsigned char>(c);
    if (byte < 0x20 || byte == 0x7f) {
        char buffer[12];
        const int n = std::snprintf(buffer, sizeof buffer, "\\u{%x}", static_cast<unsigned>(byte));
        out.append(buffer, static_cast<std::size_t>(n));
        return;
    }
    out += c;
}

/** @brief Appends `text` to `out` in double quotes, escaped. */
inline void quote_into(std::string& out, std::string_view text) {
    out += '"';
    for (char c : text) {
        escape_into(out, c, '"');
    }
    out += '"';
}

template <class X>
void debug_write(std::string& out, const X& x);

/**
 * @brief Appends the `Debug` text of a `Result` payload to `out`.
 *
 * @tparam T the payload type, possibly a reference or `void`.
 */
template <class T, class Payload>
void debug_write_payload(std::string& out, [[maybe_unused]] const Payload& payload) {
    if constexpr (std::is_void_v<T>) {
        out += "()";
    } else {
        debug_write(out, payload);
    }
}

/**
 * @brief Appends Rust's `Debug` text of `x` to `out`.
 *
 * - `Result`: `Ok(3)`, `Err("boom")`, `Ok(())`; `Option` and `std::optional`: `Some(3)`, `None`.
 * - Strings and characters are quoted and escaped: `"a\"b"`, `'x'`.
 * - `std::error_code`: its category, value and message. Exceptions: the type and `what()`.
 * - Numbers: the shortest text that reads back as the same value (`1.5`, `42`).
 * - Enumerations: the type and the underlying value, `my::Color(2)`.
 * - Anything else `std::format` accepts: its `{}` text.
 * - Anything else: `<unprintable T>`.
 *
 * @param out the text being built.
 * @param x the value to describe.
 */
template <class X>
void debug_write(std::string& out, [[maybe_unused]] const X& x) {
    using V = std::remove_cvref_t<X>;
    if constexpr (result_type<V>) {
        if (x.is_ok()) {
            out += "Ok(";
            if constexpr (std::is_void_v<typename V::value_type>) {
                out += "()";
            } else {
                debug_write(out, x.as_ref().unwrap_unchecked());
            }
        } else {
            out += "Err(";
            debug_write(out, x.as_ref().unwrap_err_unchecked());
        }
        out += ')';
    } else if constexpr (is_option_v<V>) {
        if (x.is_some()) {
            out += "Some(";
            debug_write(out, *x.as_ref());
            out += ')';
        } else {
            out += "None";
        }
    } else if constexpr (is_optional_v<V>) {
        if (x.has_value()) {
            out += "Some(";
            debug_write(out, *x);
            out += ')';
        } else {
            out += "None";
        }
    } else if constexpr (std::same_as<V, Unit>) {
        out += "()";
    } else if constexpr (std::same_as<V, bool>) {
        out += x ? "true" : "false";
    } else if constexpr (narrow_char<V>) {
        out += '\'';
        escape_into(out, static_cast<char>(x), '\'');
        out += '\'';
    } else if constexpr (string_like<V>) {
        if constexpr (std::is_pointer_v<std::decay_t<V>>) {
            if (x == nullptr) {
                out += "null";
                return;
            }
        }
        if constexpr (std::same_as<V, std::u8string> || std::same_as<V, std::u8string_view>) {
            quote_into(out, std::string_view(reinterpret_cast<const char*>(x.data()), x.size()));
        } else {
            quote_into(out, std::string_view(x));
        }
    } else if constexpr (std::same_as<V, std::error_code>) {
        out += "error_code { category: ";
        quote_into(out, x.category().name());
        out += ", value: ";
        out += std::to_string(x.value());
        out += ", message: ";
        quote_into(out, x.message());
        out += " }";
    } else if constexpr (std::derived_from<V, std::exception>) {
        out += type_name<V>();
        out += '(';
        quote_into(out, x.what());
        out += ')';
    } else if constexpr (std::is_enum_v<V>) {
        out += type_name<V>();
        out += '(';
        out += std::to_string(static_cast<std::underlying_type_t<V>>(x));
        out += ')';
    } else if constexpr (std::is_arithmetic_v<V>) {
        char buffer[64];
        const auto [end, ec] = std::to_chars(buffer, buffer + sizeof buffer, x);
        out.append(buffer, ec == std::errc{} ? static_cast<std::size_t>(end - buffer) : 0);
    } else if constexpr (std::is_pointer_v<V>) {
        if (x == nullptr) {
            out += "null";
        } else {
            char buffer[2 + 2 * sizeof(void*) + 1];
            const int n = std::snprintf(buffer, sizeof buffer, "%p", static_cast<const volatile void*>(x));
            out.append(buffer, static_cast<std::size_t>(n));
        }
    } else if constexpr (std_formattable<V>) {
#if RESULT_HAS_FORMAT
        std::format_to(std::back_inserter(out), "{}", x);
#endif
    } else {
        out += "<unprintable ";
        out += type_name<V>();
        out += '>';
    }
}

/**
 * @brief Rust's `Debug` text of `x`; see `debug_write` for the format.
 *
 * @param x the value to describe.
 * @return the text.
 */
template <class X>
[[nodiscard]] std::string debug_string(const X& x) {
    std::string out;
    debug_write(out, x);
    return out;
}

#if RESULT_HAS_FORMAT
/** @brief Satisfied by types that `std::format(L"{}", x)` accepts. */
template <class X>
concept wide_formattable = std::semiregular<std::formatter<X, wchar_t>>;

/** @brief Satisfied by the wide string types the wide `Debug` text quotes. */
template <class X>
concept wide_string_like = std::same_as<X, std::wstring> || std::same_as<X, std::wstring_view> ||
                           std::same_as<std::decay_t<X>, const wchar_t*> || std::same_as<std::decay_t<X>, wchar_t*>;

/** @brief Appends `x` to `out`, quoted and escaped for `Debug`, when it is a wide string or character. */
inline void wide_quote_into(std::wstring& out, std::wstring_view text, wchar_t quote) {
    out += quote;
    for (wchar_t c : text) {
        switch (c) {
        case L'\t': out += L"\\t"; continue;
        case L'\r': out += L"\\r"; continue;
        case L'\n': out += L"\\n"; continue;
        case L'\\': out += L"\\\\"; continue;
        case L'\0': out += L"\\0"; continue;
        default: break;
        }
        if (c == quote) {
            out += L'\\';
        }
        out += c;
    }
    out += quote;
}

/**
 * @brief Appends the wide `Debug` text of a payload to `out`: wide strings and characters quoted
 * and escaped, `()` for `void`, anything else with its `std::formatter<X, wchar_t>` and the format
 * spec `spec` (empty for `{}`).
 *
 * @tparam T the payload type, possibly a reference or `void`.
 */
template <class T, class Payload>
void wide_debug_write_payload(std::wstring& out, [[maybe_unused]] const Payload& payload, [[maybe_unused]] std::wstring_view spec) {
    using X = std::remove_cvref_t<T>;
    if constexpr (std::is_void_v<T>) {
        out += L"()";
    } else if constexpr (std::same_as<X, wchar_t>) {
        if (spec.empty()) {
            wide_quote_into(out, std::wstring_view(&payload, 1), L'\'');
            return;
        }
        std::wstring fmt = L"{:";
        fmt += spec;
        fmt += L'}';
        out += std::vformat(fmt, std::make_wformat_args(payload));
    } else if constexpr (wide_string_like<X>) {
        if (spec.empty()) {
            wide_quote_into(out, std::wstring_view(payload), L'"');
            return;
        }
        const std::wstring_view view(payload);
        std::wstring fmt = L"{:";
        fmt += spec;
        fmt += L'}';
        out += std::vformat(fmt, std::make_wformat_args(view));
    } else {
        std::wstring fmt = L"{:";
        fmt += spec;
        fmt += L'}';
        out += std::vformat(fmt, std::make_wformat_args(payload));
    }
}
#endif

} // namespace result::detail
