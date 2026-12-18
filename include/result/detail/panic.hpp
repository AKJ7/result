/**
 * @file panic.hpp
 * @brief Panics: what `unwrap` and `expect` do when the `Result` holds the other variant.
 */
#pragma once

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <source_location>
#include <string>
#include <string_view>

#include "config.hpp"
#include "debug.hpp"

#if RESULT_HAS_EXCEPTIONS
#include <stdexcept>
#include <type_traits>
#include <utility>
#endif

namespace result {

/** @brief What a panic handler is told. */
struct PanicInfo {
    /** @brief The message, without the location: ``called `Result::unwrap()` on an `Err` value: "boom"``. */
    std::string_view message;
    /** @brief The user's call to the method that panicked. */
    std::source_location location;
};

/**
 * @brief A function called on a panic.
 *
 * It must not return: it throws, or ends the program. If it returns, the program is aborted.
 */
using PanicHandler = void (*)(const PanicInfo&);

#if RESULT_HAS_EXCEPTIONS
/**
 * @brief Thrown by the default panic handler when exceptions are enabled.
 *
 * `what()` is the message followed by the location, like Rust's panic output:
 * ``called `Result::unwrap()` on an `Err` value: "boom" at src/main.cpp:12:25``.
 */
class BadResultAccess : public std::logic_error {
public:
    /**
     * @param message the panic message, without the location.
     * @param location where the panicking method was called.
     */
    BadResultAccess(std::string_view message, const std::source_location& location)
        : std::logic_error(with_location(message, location)), message_length_(message.size()), location_(location) {}

    /** @brief The panic message, without the location. */
    [[nodiscard]] std::string_view message() const noexcept { return std::string_view(what(), message_length_); }

    /** @brief Where the panicking method was called. */
    [[nodiscard]] const std::source_location& location() const noexcept { return location_; }

private:
    static std::string with_location(std::string_view message, const std::source_location& location) {
        std::string text(message);
        text += " at ";
        text += location.file_name();
        text += ':';
        text += std::to_string(location.line());
        text += ':';
        text += std::to_string(location.column());
        return text;
    }

    std::size_t message_length_;
    std::source_location location_;
};

/**
 * @brief The exception `Result::unwrap_or_throw()` throws for an error that isn't an exception
 * itself.
 *
 * `what()` is the error's `Debug` text; `error()` is the error.
 *
 * @tparam E the error type.
 */
template <class E>
class ErrorException : public std::runtime_error {
public:
    /** @param error the error, copied or moved in. */
    explicit ErrorException(E error) : std::runtime_error(detail::debug_string(error)), error_(std::move(error)) {}

    /** @brief The error. */
    [[nodiscard]] const E& error() const& noexcept { return error_; }
    /** @brief The error, moved out. */
    [[nodiscard]] E error() && noexcept(std::is_nothrow_move_constructible_v<E>) { return std::move(error_); }

private:
    E error_;
};
#endif

namespace detail {

/**
 * @brief The default panic handler.
 *
 * With exceptions, it throws `BadResultAccess`. Without, it writes the message and location to
 * `stderr` and aborts.
 */
[[noreturn]] inline void default_panic_handler(const PanicInfo& info) {
#if RESULT_HAS_EXCEPTIONS
    throw BadResultAccess(info.message, info.location);
#else
    std::fprintf(stderr, "panicked at %s:%u:%u:\n%.*s\n", info.location.file_name(),
                 static_cast<unsigned>(info.location.line()), static_cast<unsigned>(info.location.column()),
                 static_cast<int>(info.message.size()), info.message.data());
    std::fflush(stderr);
    std::abort();
#endif
}

/** @brief The installed handler; `nullptr` means the default one. */
inline std::atomic<PanicHandler> panic_handler{nullptr};

} // namespace detail

/**
 * @brief Installs a panic handler for the whole program.
 *
 * @param handler the new handler, or `nullptr` for the default one.
 * @return the previous handler (`nullptr` if it was the default).
 */
inline PanicHandler set_panic_handler(PanicHandler handler) noexcept { return detail::panic_handler.exchange(handler); }

/** @brief The installed panic handler, or `nullptr` when it is the default one. */
[[nodiscard]] inline PanicHandler get_panic_handler() noexcept { return detail::panic_handler.load(); }

/**
 * @brief Panics: calls the installed handler with `message` and `location`.
 *
 * If the handler returns, the program is aborted.
 *
 * @param message what went wrong.
 * @param location where; the caller's location by default.
 */
[[noreturn]] RESULT_DETAIL_COLD inline void panic(std::string_view message,
                                                  std::source_location location = std::source_location::current()) {
    const PanicInfo info{message, location};
    if (PanicHandler handler = detail::panic_handler.load()) {
        handler(info);
        std::abort();
    }
    detail::default_panic_handler(info);
}

namespace detail {

/**
 * @brief Panics with `<prefix><Debug of payload>`, Rust's message for `unwrap`, `expect` and their
 * `_err` versions.
 *
 * @tparam T the payload type, possibly `void` (printed as `()`).
 * @param prefix the text before the payload, ending in `": "`.
 * @param payload the value of the variant that was not expected.
 * @param location the user's call.
 */
template <class T, class Payload>
[[noreturn]] RESULT_DETAIL_COLD void panic_with(std::string_view prefix, const Payload& payload,
                                                const std::source_location& location) {
    std::string message(prefix);
    debug_write_payload<T>(message, payload);
    panic(message, location);
}

/** @brief Like `panic_with`, for `expect(msg)`: `<msg>: <Debug of payload>`. */
template <class T, class Payload>
[[noreturn]] RESULT_DETAIL_COLD void panic_expect(std::string_view msg, const Payload& payload,
                                                  const std::source_location& location) {
    std::string message(msg);
    message += ": ";
    debug_write_payload<T>(message, payload);
    panic(message, location);
}

} // namespace detail
} // namespace result
