/**
 * @file type_name.hpp
 * @brief The name of a type as a string, for messages about values that can't be printed.
 */
#pragma once

#include <cstddef>
#include <initializer_list>
#include <string_view>

namespace result::detail {

/** @brief The compiler's signature of this function, which contains the name of `T`. */
template <class T>
constexpr std::string_view signature() noexcept {
#if defined(__clang__) || defined(__GNUC__)
    return __PRETTY_FUNCTION__;
#elif defined(_MSC_VER)
    return __FUNCSIG__;
#else
    return {};
#endif
}

/** @brief Where the type's name starts and how much follows it, measured on a known type. */
struct SignatureShape {
    std::size_t prefix;
    std::size_t suffix;
    bool known;
};

constexpr SignatureShape signature_shape() noexcept {
    constexpr std::string_view probe = signature<double>();
    constexpr std::string_view name = "double";
    const std::size_t at = probe.find(name);
    if (at == std::string_view::npos) {
        return {0, 0, false};
    }
    return {at, probe.size() - at - name.size(), true};
}

/**
 * @brief The name of `T` as the compiler spells it, for example `my::Error`.
 *
 * Returns `"?"` on compilers this doesn't know.
 */
template <class T>
constexpr std::string_view type_name() noexcept {
    constexpr SignatureShape shape = signature_shape();
    if constexpr (!shape.known) {
        return "?";
    } else {
        constexpr std::string_view sig = signature<T>();
        std::string_view name = sig.substr(shape.prefix, sig.size() - shape.prefix - shape.suffix);
        for (std::string_view tag : {std::string_view("struct "), std::string_view("class "),
                                     std::string_view("enum ")}) {
            if (name.starts_with(tag)) {
                name.remove_prefix(tag.size());
            }
        }
        return name;
    }
}

} // namespace result::detail
