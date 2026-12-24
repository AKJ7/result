/**
 * @file error.hpp
 * @brief `result::Error`: an owning error with a chain of context messages, like Rust's `anyhow`;
 * `fail`, `RESULT_ENSURE` and `RESULT_BAIL` to create one; and `BasicError<Kind>`, which adds a
 * category such as an exit code.
 *
 * @code
 * #include <result/error.hpp>
 *
 * using result::Error, result::Ok, result::Result;
 *
 * Result<Port, Error> parse_port(std::string_view s) {
 *     RESULT_TRY_ASSIGN(int port, parse_int(s));
 *     RESULT_ENSURE(port > 0 && port < 65536, "port {} is out of range", port);
 *     return Ok(Port{port});
 * }
 *
 * Result<Config, Error> load(const std::filesystem::path& p) {
 *     RESULT_TRY_ASSIGN(auto text, read_file(p).context("failed to read the config"));
 *     return parse(text).with_context([&] { return std::format("failed to parse `{}`", p.string()); });
 * }
 * @endcode
 *
 * `std::format("{}", e)` prints the chain on one line (`failed to parse `cx.toml`: port 0 is out
 * of range`); `"{:#}"` prints one message per line, with the place the error was created.
 *
 * Any error that can describe itself converts to `Error`, so `RESULT_TRY` in a function returning
 * `Result<T, Error>` accepts it, like `?` with anyhow: exceptions (their `what()`),
 * `std::error_code` and error-code enums (their `message()`), and anything `std::format` accepts.
 * The original is kept and can be read back with `downcast<T>()`.
 *
 * This header needs `<format>`, so it can't be used with `RESULT_NO_FORMAT`.
 */
#pragma once

#include <cstddef>
#include <cstdio>
#include <iterator>
#include <memory>
#include <source_location>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <utility>
#include <vector>

#include "result.hpp"

#if !RESULT_HAS_FORMAT
#error "<result/error.hpp> needs <format>: don't define RESULT_NO_FORMAT when you use it"
#endif

#include <format>

namespace result {

template <class Kind = void>
class BasicError;

/** @brief An error with a chain of messages and no kind: anyhow's `Error`. */
using Error = BasicError<void>;

namespace detail {

/**
 * @brief An address unique to the type `T`, which identifies it without RTTI. Not `const`, so a
 * linker can't fold two of them into one.
 */
template <class T>
struct type_id {
    static inline char tag = 0;
};

/** @brief The kind stored by a `BasicError<void>`: nothing. */
struct NoKind {
    friend constexpr bool operator==(NoKind, NoKind) noexcept { return true; }
};

/** @brief True for every `BasicError<Kind>`. */
template <class T>
inline constexpr bool is_basic_error_v = false;
template <class K>
inline constexpr bool is_basic_error_v<BasicError<K>> = true;

/**
 * @brief Satisfied by the error types that convert into a `BasicError` and are kept as its
 * original: exceptions, `std::error_code`, error-code enums and formattable types.
 */
template <class From>
concept describable_error =
    !is_basic_error_v<From> && !std::is_reference_v<From> && std::is_move_constructible_v<From> &&
    (std::derived_from<From, std::exception> || std::same_as<From, std::error_code> ||
     std::is_error_code_enum_v<From> || std::is_error_condition_enum_v<From> || std_formattable<From>);

/** @brief The message a `describable_error` converts to. */
template <class From>
[[nodiscard]] std::string describe_error(const From& e) {
    if constexpr (std::derived_from<From, std::exception>) {
        return e.what();
    } else if constexpr (std::same_as<From, std::error_code>) {
        return e.message();
    } else if constexpr (std::is_error_code_enum_v<From>) {
        return std::make_error_code(e).message();
    } else if constexpr (std::is_error_condition_enum_v<From>) {
        return std::make_error_condition(e).message();
    } else {
        return std::format("{}", e);
    }
}

/**
 * @brief A format string that also records where it was written, for `fail`.
 *
 * Its constructor is `consteval`, so the format string is checked at compile time as
 * `std::format`'s is.
 */
template <class... Args>
struct LocatedFormat {
    /** @brief The checked format string. */
    std::format_string<Args...> fmt;
    /** @brief Where `fail` was called. */
    std::source_location location;

    template <class S>
        requires std::convertible_to<const S&, std::string_view>
    consteval LocatedFormat(const S& s, // NOLINT(google-explicit-constructor)
                            std::source_location loc = std::source_location::current())
        : fmt(s), location(loc) {}
};

} // namespace detail

/**
 * @brief An owning error: a chain of messages (outermost first), where it was created, an
 * optional kind, and the original error it was converted from, if any.
 *
 * It is one pointer, so a `Result<T, Error>` is barely bigger than a `Result<T, int>`, and moving
 * it is cheap. Copying copies the messages and shares the original. A moved-from error has no
 * messages.
 *
 * @tparam Kind `void` for no kind, or an enumeration whose value-initialized value (`Kind{}`) means
 * "no kind yet". The innermost kind wins: `with_kind` only sets one when there is none.
 */
template <class Kind>
class BasicError {
    static_assert(std::is_void_v<Kind> || std::is_enum_v<Kind>,
                  "BasicError's Kind must be void or an enumeration whose zero value means \"no kind\"");

    template <class>
    friend class BasicError;

public:
    /** @brief The kind type: `Kind`, or an empty placeholder for `void`. */
    using kind_type = std::conditional_t<std::is_void_v<Kind>, detail::NoKind, Kind>;

    /**
     * @brief An error with one message, recording where it was created.
     *
     * @param message what went wrong.
     * @param location where; the caller's location by default.
     */
    explicit BasicError(std::string message, std::source_location location = std::source_location::current())
        : node_(std::make_unique<Node>()) {
        node_->messages.push_back(std::move(message));
        node_->location = location;
    }

    /**
     * @brief An error of a kind with one message, recording where it was created.
     *
     * @param kind the kind.
     * @param message what went wrong.
     * @param location where; the caller's location by default.
     */
    template <class K = Kind>
        requires(!std::is_void_v<K>)
    BasicError(K kind, std::string message, std::source_location location = std::source_location::current())
        : BasicError(std::move(message), location) {
        node_->kind = kind;
    }

    /** @brief An error of a kind from an error without one; it has no kind yet. */
    ///@{
    // Not noexcept: the node of an error with a kind is another type, so it is allocated anew.
    template <class K = Kind>
        requires(!std::is_void_v<K>)
    BasicError(BasicError<void>&& other) // NOLINT(google-explicit-constructor)
        : node_(other.node_ ? std::make_unique<Node>() : nullptr) {
        if (node_) {
            node_->messages = std::move(other.node_->messages);
            node_->location = other.node_->location;
            node_->source = std::move(other.node_->source);
            node_->source_type = other.node_->source_type;
            node_->notes = std::move(other.node_->notes);
            other.node_.reset();
        }
    }
    template <class K = Kind>
        requires(!std::is_void_v<K>)
    BasicError(const BasicError<void>& other) // NOLINT(google-explicit-constructor)
        : BasicError(BasicError<void>(other)) {}
    ///@}

    /** @brief Copies the messages; the original error is shared. */
    BasicError(const BasicError& other) : node_(other.node_ ? std::make_unique<Node>(*other.node_) : nullptr) {}
    BasicError(BasicError&&) noexcept = default;
    BasicError& operator=(const BasicError& other) {
        if (this != &other) {
            node_ = other.node_ ? std::make_unique<Node>(*other.node_) : nullptr;
        }
        return *this;
    }
    BasicError& operator=(BasicError&&) noexcept = default;
    ~BasicError() = default;

    /**
     * @brief An error converted from another one, which is kept as the original: what
     * `RESULT_TRY` uses (through `error_from`) to turn an exception, a `std::error_code` or a
     * formattable error into a `BasicError`.
     *
     * @param original the error; its message is its `what()`, `message()` or `std::format` text.
     * @return the error, with no location and no kind.
     */
    template <class From>
        requires detail::describable_error<std::remove_cvref_t<From>>
    [[nodiscard]] static BasicError from(From&& original) {
        using V = std::remove_cvref_t<From>;
        BasicError e(detail::describe_error(original), std::source_location());
        e.node_->source = std::make_shared<const V>(std::forward<From>(original));
        e.node_->source_type = &detail::type_id<V>::tag;
        return e;
    }

    /**
     * @brief Merges several errors into one whose message has each of them on its own line: for
     * `collect_all` and `zip_all`, which report every error.
     *
     * @code
     * return result::collect_all<std::vector<Package>>(entries | std::views::transform(parse))
     *     .map_err(result::Error::join);
     * @endcode
     *
     * @param errors the errors, each printed on one line.
     * @return the merged error, with the first kind any of them has.
     */
    [[nodiscard]] static BasicError join(std::vector<BasicError> errors) {
        std::string text;
        kind_type kind{};
        for (const BasicError& e : errors) {
            if (!text.empty()) {
                text += '\n';
            }
            text += e.to_string();
            if constexpr (!std::is_void_v<Kind>) {
                if (kind == kind_type{}) {
                    kind = e.kind();
                }
            }
        }
        BasicError out(std::move(text), std::source_location());
        out.node_->kind = kind;
        return out;
    }

    /** @brief The outermost message; empty for a moved-from error. */
    [[nodiscard]] std::string_view message() const noexcept RESULT_LIFETIMEBOUND {
        return node_ ? std::string_view(node_->messages.front()) : std::string_view();
    }

    /** @brief Every message, outermost first: the contexts, then the original message. */
    [[nodiscard]] std::span<const std::string> chain() const noexcept RESULT_LIFETIMEBOUND {
        return node_ ? std::span<const std::string>(node_->messages) : std::span<const std::string>();
    }

    /** @brief The innermost message: what went wrong first. */
    [[nodiscard]] std::string_view root_cause() const noexcept RESULT_LIFETIMEBOUND {
        return node_ ? std::string_view(node_->messages.back()) : std::string_view();
    }

    /**
     * @brief Where the error was created; `line() == 0` when it is unknown (a converted error).
     */
    [[nodiscard]] std::source_location location() const noexcept {
        return node_ ? node_->location : std::source_location();
    }

    /**
     * @brief The error with one more message outermost; the earlier ones become its causes.
     *
     * @param message the context, for example "failed to read `cx.toml`".
     * @return the error.
     */
    ///@{
    [[nodiscard]] BasicError context(std::string message) && {
        if (!node_) {
            node_ = std::make_unique<Node>();
        }
        node_->messages.insert(node_->messages.begin(), std::move(message));
        return std::move(*this);
    }
    [[nodiscard]] BasicError context(std::string message) const& { return BasicError(*this).context(std::move(message)); }
    ///@}

    /**
     * @brief The error with a note: a second, related problem that isn't its cause, such as a
     * cleanup that failed after it (Java's "suppressed" exceptions).
     *
     * Notes come after the chain: `{}` prints `write failed: disk full (while releasing: close
     * failed)`, and `{:#}` lists them under "Notes:". `result::bracket` adds one when both the work
     * and the release fail.
     *
     * @param note the note.
     * @return the error.
     */
    ///@{
    [[nodiscard]] BasicError with_note(std::string note) && {
        if (!node_) {
            node_ = std::make_unique<Node>();
        }
        node_->notes.push_back(std::move(note));
        return std::move(*this);
    }
    [[nodiscard]] BasicError with_note(std::string note) const& { return BasicError(*this).with_note(std::move(note)); }
    ///@}

    /** @brief The notes, in the order they were added (see `with_note`). */
    [[nodiscard]] std::span<const std::string> notes() const noexcept RESULT_LIFETIMEBOUND {
        return node_ ? std::span<const std::string>(node_->notes) : std::span<const std::string>();
    }

    /** @brief The kind; `Kind{}` when none was set. */
    template <class K = Kind>
        requires(!std::is_void_v<K>)
    [[nodiscard]] K kind() const noexcept {
        return node_ ? node_->kind : K{};
    }

    /**
     * @brief The error with a kind, unless it has one already: the innermost kind wins, so a
     * network failure while building stays a network failure.
     *
     * @param kind the kind for an error that has none yet.
     * @return the error.
     */
    ///@{
    template <class K = Kind>
        requires(!std::is_void_v<K>)
    [[nodiscard]] BasicError with_kind(K kind) && {
        if (node_ && node_->kind == K{}) {
            node_->kind = kind;
        }
        return std::move(*this);
    }
    template <class K = Kind>
        requires(!std::is_void_v<K>)
    [[nodiscard]] BasicError with_kind(K kind) const& {
        return BasicError(*this).with_kind(kind);
    }
    ///@}

    /** @brief Whether the error was converted from an error of type `T` (see `downcast`). */
    template <class T>
    [[nodiscard]] bool is() const noexcept {
        return downcast<T>() != nullptr;
    }

    /**
     * @brief The original error this one was converted from, if it was of type `T`.
     *
     * @return the original, or `nullptr`. Works without RTTI.
     */
    template <class T>
    [[nodiscard]] const T* downcast() const noexcept RESULT_LIFETIMEBOUND {
        if (!node_ || node_->source_type != &detail::type_id<std::remove_cv_t<T>>::tag) {
            return nullptr;
        }
        return static_cast<const T*>(node_->source.get());
    }

    /**
     * @brief The text of `std::format("{}", e)`: every message on one line, outermost first,
     * separated by `": "`, then each note in parentheses.
     */
    [[nodiscard]] std::string to_string() const {
        std::string out;
        for (const std::string& m : chain()) {
            if (!out.empty()) {
                out += ": ";
            }
            out += m;
        }
        for (const std::string& n : notes()) {
            out += " (";
            out += n;
            out += ')';
        }
        return out;
    }

    /**
     * @brief The text of `std::format("{:#}", e)`: the outermost message, its causes numbered on
     * their own lines, where the error was created, and the notes.
     *
     * @code
     * failed to parse `cx.toml`
     *
     * Caused by:
     *     0: line 3
     *     1: port 0 is out of range
     *     at src/config.cpp:42
     * @endcode
     */
    [[nodiscard]] std::string to_pretty_string() const {
        const auto messages = chain();
        std::string out;
        if (!messages.empty()) {
            out += messages.front();
        }
        if (messages.size() > 1) {
            out += "\n\nCaused by:";
            for (std::size_t i = 1; i < messages.size(); ++i) {
                std::format_to(std::back_inserter(out), "\n    {}: {}", i - 1, messages[i]);
            }
        }
        const std::source_location loc = location();
        if (loc.line() != 0) {
            std::format_to(std::back_inserter(out), "\n    at {}:{}", loc.file_name(), loc.line());
        }
        const auto all_notes = notes();
        if (!all_notes.empty()) {
            out += "\n\nNotes:";
            for (const std::string& n : all_notes) {
                out += "\n    ";
                out += n;
            }
        }
        return out;
    }

    /** @brief Writes `e.to_string()` to a stream. */
    template <class Traits>
    friend std::basic_ostream<char, Traits>& operator<<(std::basic_ostream<char, Traits>& os, const BasicError& e) {
        const std::string text = e.to_string();
        return os << std::string_view(text);
    }

private:
    struct Node {
        std::vector<std::string> messages; // outermost first
        std::source_location location;
        std::shared_ptr<const void> source;
        const void* source_type = nullptr;
        kind_type kind{};
        std::vector<std::string> notes;
    };

    std::unique_ptr<Node> node_;
};

/**
 * @brief Converts the errors `BasicError::from` accepts into a `BasicError`, so `RESULT_TRY`,
 * `Err(e)` and `Result` conversions accept them in functions returning `Result<T, Error>`.
 */
template <class Kind, class From>
    requires detail::describable_error<From>
struct error_from<BasicError<Kind>, From> {
    /** @brief The error, with `from`'s message and `from` kept as the original. */
    static BasicError<Kind> convert(const From& from) { return BasicError<Kind>::from(from); }
    /** @copydoc convert */
    static BasicError<Kind> convert(From&& from) { return BasicError<Kind>::from(std::move(from)); }
};

namespace detail {

/** @brief `Result::context` on a `Result<T, BasicError<Kind>>`: keeps the error type. */
template <class Kind>
struct context_traits<BasicError<Kind>> {
    using error = BasicError<Kind>;
    template <class X>
    static error convert(X&& e) {
        return error(std::forward<X>(e));
    }
};

/** @brief `Result::context` on any other error that converts to `Error`. */
template <class E>
    requires(!is_basic_error_v<E> && error_constructible<Error, E>)
struct context_traits<E> {
    using error = Error;
    template <class X>
    static error convert(X&& e) {
        if constexpr (payload_constructible<Error, X&&>) {
            return Error(std::forward<X>(e), std::source_location());
        } else {
            return error_from<Error, std::remove_cvref_t<X>>::convert(std::forward<X>(e));
        }
    }
};

} // namespace detail

namespace detail {

/** @brief Whether `exit_code_of(kind)`, found by argument-dependent lookup, gives an exit status. */
template <class Kind>
concept has_exit_code_of = requires(Kind kind) {
    { exit_code_of(kind) } -> std::convertible_to<int>;
};

} // namespace detail

/**
 * @brief How a `Result<T, BasicError<Kind>>` returned from `main` reports its error: `Error: `
 * followed by the chain, one message per line (`{:#}`), on `stderr`.
 *
 * The exit status is 1, or `exit_code_of(kind)` when the kind's namespace declares such a
 * function:
 *
 * @code
 * namespace app {
 * enum class ErrorKind { Other, Usage, Network };
 * constexpr int exit_code_of(ErrorKind k) { return k == ErrorKind::Usage ? 2 : 1; }
 * }
 * @endcode
 *
 * Specialize `termination<BasicError<YourKind>>` to change the output too.
 */
template <class Kind>
struct termination<BasicError<Kind>> {
    /** @brief Prints the error and returns the exit status. */
    static int report(const BasicError<Kind>& e) {
        const std::string text = "Error: " + e.to_pretty_string() + "\n";
        std::fputs(text.c_str(), stderr);
        if constexpr (!std::is_void_v<Kind>) {
            if constexpr (detail::has_exit_code_of<Kind>) {
                return static_cast<int>(exit_code_of(e.kind()));
            }
        }
        return 1;
    }
};

/**
 * @brief Makes an `Err` holding a formatted `Error`: `return fail("unknown flag `{}`", flag);`.
 *
 * The format string is checked at compile time, and the error records the caller's location.
 *
 * @param fmt the `std::format` string.
 * @param args its arguments.
 * @return `Err(Error)`, which converts to any `Result<T, Error>` (or `Result<T, BasicError<K>>`).
 */
template <class... Args>
[[nodiscard]] ErrTag<Error> fail(detail::LocatedFormat<std::type_identity_t<Args>...> fmt, Args&&... args) {
    return ErrTag<Error>{Error(std::format(fmt.fmt, std::forward<Args>(args)...), fmt.location)};
}

/**
 * @brief Makes an `Err` holding a formatted error of a kind:
 * `return fail(ErrorKind::Network, "could not reach `{}`", url);`.
 *
 * @param kind the kind.
 * @param fmt the `std::format` string.
 * @param args its arguments.
 * @return `Err(BasicError<Kind>)`.
 */
template <class Kind, class... Args>
    requires std::is_enum_v<Kind>
[[nodiscard]] ErrTag<BasicError<Kind>> fail(Kind kind, detail::LocatedFormat<std::type_identity_t<Args>...> fmt,
                                            Args&&... args) {
    return ErrTag<BasicError<Kind>>{
        BasicError<Kind>(kind, std::format(fmt.fmt, std::forward<Args>(args)...), fmt.location)};
}

/**
 * @brief A function that adds context to an error, for `map_err` or `std::expected`'s
 * `transform_error`: `.transform_error(result::context("failed to parse `x`"))`.
 *
 * @param message the context.
 * @return a callable taking a `BasicError` (or anything that converts to `Error`) and returning
 * it with `message` outermost.
 */
[[nodiscard]] inline auto context(std::string message) {
    return [message = std::move(message)]<class E>(E&& error) {
        return detail::context_traits<std::remove_cvref_t<E>>::convert(std::forward<E>(error)).context(message);
    };
}

/**
 * @brief A function that gives an error a kind unless it has one, for `map_err` or
 * `transform_error`: `.transform_error(result::with_kind(ErrorKind::Build))`.
 *
 * @param kind the kind.
 * @return a callable taking a `BasicError<Kind>` and returning it with the kind set.
 */
template <class Kind>
    requires std::is_enum_v<Kind>
[[nodiscard]] auto with_kind(Kind kind) {
    return [kind](BasicError<Kind> error) { return std::move(error).with_kind(kind); };
}

} // namespace result

/// @cond RESULT_STD_SPECIALIZATIONS
// Formats a `BasicError`: `{}` prints the chain on one line, `{:#}` one message per line with the
// location (see `BasicError::to_pretty_string`).
template <class Kind>
struct std::formatter<result::BasicError<Kind>, char> {
    /** @brief Reads the spec: empty or `#`. */
    constexpr auto parse(std::format_parse_context& ctx) {
        auto it = ctx.begin();
        if (it != ctx.end() && *it == '#') {
            pretty_ = true;
            ++it;
        }
#if RESULT_HAS_EXCEPTIONS
        if (it != ctx.end() && *it != '}') {
            throw std::format_error("a result::Error's format spec is empty or `#`");
        }
#endif
        return it;
    }

    /** @brief Writes the error. */
    template <class Context>
    auto format(const result::BasicError<Kind>& e, Context& ctx) const {
        const std::string text = pretty_ ? e.to_pretty_string() : e.to_string();
        return std::copy(text.begin(), text.end(), ctx.out());
    }

private:
    bool pretty_ = false;
};
/// @endcond
