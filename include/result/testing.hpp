/**
 * @file testing.hpp
 * @brief GoogleTest helpers for code that returns a `Result`: assertions that print the error
 * (`RESULT_EXPECT_OK`, `RESULT_ASSERT_OK_AND_ASSIGN`, ...) and matchers (`result::matchers::IsOk`,
 * `IsErr`, `HasMessage`, ...).
 *
 * @code
 * #include <gmock/gmock.h>          // only for EXPECT_THAT and matchers such as HasSubstr
 * #include <result/testing.hpp>
 *
 * TEST(Config, Loads) {
 *     RESULT_ASSERT_OK_AND_ASSIGN(const Config config, load("app.toml"));
 *     EXPECT_EQ(config.port, 8080);
 *     RESULT_EXPECT_OK(save(config));
 *
 *     using namespace result::matchers;
 *     EXPECT_THAT(parse("x"), IsErr(HasSubstr("not a number")));
 * }
 * @endcode
 *
 * Only test programs should include it: it needs GoogleTest 1.12 or newer, which the library doesn't
 * depend on otherwise. No other header includes it, and `import result;` doesn't export it.
 */
#pragma once

#if defined(__has_include)
#if !__has_include(<gtest/gtest.h>)
#error "<result/testing.hpp> needs GoogleTest: put <gtest/gtest.h> on the include path"
#endif
#endif

// The library's local names (`R`, `E`, ...) can't know the globals of the file that includes it, so
// MSVC's C4459 ("declaration hides global declaration") about them is noise.
#if defined(_MSC_VER) && !defined(__clang__)
#pragma warning(push)
#pragma warning(disable : 4459)
#endif

#include <gtest/gtest-matchers.h>
#include <gtest/gtest.h>

#include <concepts>
#include <cstddef>
#include <ostream>
#include <sstream>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

#include "result.hpp"

namespace result {
namespace detail {

// --- looking into any result-like type ----------------------------------------------------------

/** @brief Satisfied by `Diagnosed`, recognized by its members so that its header isn't needed. */
template <class X>
concept has_result_and_warnings = requires(const std::remove_cvref_t<X>& d) {
    typename std::remove_cvref_t<X>::warning_type;
    { d.result() } -> result_type;
    d.warnings();
    d.dropped_warnings();
};

/** @brief Satisfied by `result::Option` and `std::optional`, whose failure carries no error. */
template <class X>
concept optional_like = is_option_v<std::remove_cvref_t<X>> || is_optional_v<std::remove_cvref_t<X>>;

/** @brief Satisfied by `Result` and `std::expected`, whose value and error can be looked at. */
template <class X>
concept expected_like = result_type<X> || (!has_result_and_warnings<X> && requires(const std::remove_cvref_t<X>& r) {
    typename std::remove_cvref_t<X>::value_type;
    typename std::remove_cvref_t<X>::error_type;
    { r.has_value() } -> std::convertible_to<bool>;
    r.error();
});

/** @brief Satisfied by what the assertions accept: a `Diagnosed`, and everything `?` does. */
template <class X>
concept testable = has_result_and_warnings<X> || tryable<X>;

/** @brief Satisfied by errors with a multi-line text, such as `result::Error`. */
template <class E>
concept has_pretty_text = requires(const E& e) {
    { e.to_pretty_string() } -> std::convertible_to<std::string>;
};

/** @brief Whether `r` failed: an `Err`, an empty optional. */
template <testable R>
[[nodiscard]] bool test_failed(const R& r) {
    if constexpr (has_result_and_warnings<R>) {
        return r.result().is_err();
    } else {
        return try_is_break(r);
    }
}

/** @brief The value of `r`, which must have succeeded, moved out of an rvalue. */
template <class R>
decltype(auto) test_value(R&& r) {
    if constexpr (has_result_and_warnings<R>) {
        return std::forward<R>(r).into_result().unwrap_unchecked();
    } else {
        return try_continue(std::forward<R>(r));
    }
}

/** @brief The value of `r`, which must have succeeded, without copying or moving it. */
template <class R>
const auto& peek_value(const R& r) {
    if constexpr (result_type<R>) {
        return r.unwrap_unchecked();
    } else {
        return *r;
    }
}

/** @brief The error of `r`, which must have failed, without copying or moving it. */
template <class R>
const auto& peek_error(const R& r) {
    if constexpr (result_type<R>) {
        return r.unwrap_err_unchecked();
    } else {
        return r.error();
    }
}

/** @brief `Err(...)` with the error's `Debug` text, or its multi-line text when it has one. */
template <class E>
[[nodiscard]] std::string error_text(const E& error) {
    if constexpr (has_pretty_text<E>) {
        return error.to_pretty_string();
    } else {
        return "Err(" + debug_string(error) + ")";
    }
}

/** @brief Describes the failure of `r`, which must have failed. */
template <class R>
[[nodiscard]] std::string failure_text([[maybe_unused]] const R& r) {
    if constexpr (has_result_and_warnings<R>) {
        std::string out = failure_text(r.result());
        for (const auto& w : r.warnings()) {
            out += "\nwarning: ";
            if constexpr (std::convertible_to<decltype(w), std::string_view>) {
                out += std::string_view(w);
            } else {
                out += debug_string(w);
            }
        }
        if (r.dropped_warnings() != 0) {
            out += "\n(" + std::to_string(r.dropped_warnings()) + " more warnings)";
        }
        return out;
    } else if constexpr (optional_like<R>) {
        return "None";
    } else if constexpr (expected_like<R>) {
        return error_text(peek_error(r));
    } else if constexpr (std::copy_constructible<R>) {
        // A user's type: only its residual tells what the error is.
        const auto residual = try_residual(R(r));
        if constexpr (requires { residual.value; }) {
            return error_text(residual.value);
        } else {
            return "an error";
        }
    } else {
        return "an error";
    }
}

/** @brief Describes the value of `r`, which must have succeeded. */
template <class R>
[[nodiscard]] std::string success_text([[maybe_unused]] const R& r) {
    if constexpr (has_result_and_warnings<R>) {
        return debug_string(r.result());
    } else if constexpr (result_type<R> || optional_like<R>) {
        return debug_string(r);
    } else if constexpr (expected_like<R>) {
        if constexpr (std::is_void_v<typename R::value_type>) {
            return "Ok(())";
        } else {
            return "Ok(" + debug_string(*r) + ")";
        }
    } else {
        return "a value";
    }
}

/** @brief `text` with every line that isn't empty indented by two spaces, for a failure message. */
[[nodiscard]] inline std::string indented(std::string_view text) {
    std::string out;
    bool line_start = true;
    for (const char c : text) {
        if (line_start && c != '\n') {
            out += "  ";
        }
        out += c;
        line_start = c == '\n';
    }
    return out;
}

// --- the assertions -----------------------------------------------------------------------------

/** @brief The predicate-formatter of `RESULT_EXPECT_OK` and `RESULT_ASSERT_OK`. */
struct ExpectOk {
    /** @brief The tested expression, as written. */
    const char* expression;

    /** @brief Succeeds when `r` did; otherwise the message has its error. */
    template <class R>
    [[nodiscard]] ::testing::AssertionResult operator()(const char*, const R& r) const {
        static_assert(testable<R>, "RESULT_EXPECT_OK needs a Result, std::expected, std::optional, result::Option, "
                                   "Diagnosed or a type with a result::try_traits specialization");
        if (!test_failed(r)) {
            return ::testing::AssertionSuccess();
        }
        return ::testing::AssertionFailure() << expression << " failed:\n" << indented(failure_text(r));
    }
};

/** @brief The predicate-formatter of `RESULT_EXPECT_ERR` and `RESULT_ASSERT_ERR`. */
struct ExpectErr {
    /** @brief The tested expression, as written. */
    const char* expression;

    /** @brief Succeeds when `r` failed; otherwise the message has its value. */
    template <class R>
    [[nodiscard]] ::testing::AssertionResult operator()(const char*, const R& r) const {
        static_assert(testable<R>, "RESULT_EXPECT_ERR needs a Result, std::expected, std::optional, result::Option, "
                                   "Diagnosed or a type with a result::try_traits specialization");
        if (test_failed(r)) {
            return ::testing::AssertionSuccess();
        }
        return ::testing::AssertionFailure() << expression << " succeeded, but an error was expected:\n"
                                             << indented(success_text(r));
    }
};

// --- the matchers -------------------------------------------------------------------------------

/** @brief True for `testing::Matcher<X>`. */
template <class M>
inline constexpr bool is_typed_matcher_v = false;
template <class X>
inline constexpr bool is_typed_matcher_v<::testing::Matcher<X>> = true;

/**
 * @brief The matcher for a `U` that the user's `m` means: `m` itself when it is a matcher, equality
 * with it when it is a value.
 */
template <class U, class M>
[[nodiscard]] auto matcher_for(const M& m) {
    if constexpr (is_typed_matcher_v<M>) {
        return m;
    } else if constexpr (requires { typename M::is_gtest_matcher; }) {
        return ::testing::Matcher<const U&>(m);
    } else if constexpr (std::is_convertible_v<const M&, const char*> &&
                         requires(const U& u, const std::string& text) { u == text; }) {
        // A literal: compared and printed as text, not as a pointer.
        return ::testing::Matcher<const U&>(::testing::Eq(std::string(static_cast<const char*>(m))));
    } else if constexpr (requires(const U& u) { u == m; }) {
        return ::testing::Matcher<const U&>(::testing::Eq(m));
    } else {
        static_assert(std::is_convertible_v<const M&, ::testing::Matcher<const U&>>,
                      "the argument is neither a matcher for the payload nor comparable with it");
        return ::testing::Matcher<const U&>(m);
    }
}

/** @brief Matches `payload` and explains the outcome as "whose <what> matches, <details>". */
template <class M, class U>
bool match_payload(const M& m, const U& payload, const char* what, ::testing::MatchResultListener& listener) {
    if (!listener.IsInterested()) {
        return matcher_for<U>(m).Matches(payload);
    }
    std::ostringstream details;
    struct Details : ::testing::MatchResultListener {
        using ::testing::MatchResultListener::MatchResultListener;
    } sub(&details);
    const bool matches = matcher_for<U>(m).MatchAndExplain(payload, &sub);
    listener << "whose " << what << ' ' << debug_string(payload) << (matches ? " matches" : " doesn't match");
    if (const std::string text = details.str(); !text.empty()) {
        listener << ", " << text;
    }
    return matches;
}

/** @brief Stands for "no matcher given" in `IsOk()`, `IsErr()` and `IsSome()`. */
struct AnyPayload {};

/** @brief What `IsOk`, `IsErr` and `IsSome` look at. */
enum class Side { ok, err, some };

/** @brief The one of three texts that belongs to `side`. */
[[nodiscard]] constexpr const char* side_text(Side side, const char* ok, const char* err, const char* some) {
    switch (side) {
    case Side::ok: return ok;
    case Side::err: return err;
    case Side::some: break;
    }
    return some;
}

template <class X, Side side>
auto payload_type() {
    if constexpr (has_result_and_warnings<X>) {
        return payload_type<std::remove_cvref_t<decltype(std::declval<const X&>().result())>, side>();
    } else {
        static_assert(expected_like<X> || optional_like<X>,
                      "matching the payload needs a Result, std::expected, Diagnosed, Option or std::optional; for "
                      "another type use IsOk() or IsErr() without an argument");
        if constexpr (side == Side::err) {
            return std::type_identity<std::remove_cvref_t<typename X::error_type>>();
        } else {
            static_assert(!std::is_void_v<typename X::value_type>,
                          "IsOk: a void result has no value to match; use IsOk() without an argument");
            return std::type_identity<std::remove_cvref_t<typename X::value_type>>();
        }
    }
}

/** @brief The type of the payload of `X` that `side` looks at, without references. */
template <class X, Side side>
using payload_t = typename decltype(payload_type<X, side>())::type;

/** @brief `IsOk`, `IsErr` or `IsSome` for the type `R`, with a matcher `M` for the payload. */
template <class R, class M, Side side>
class SideMatcher : public ::testing::MatcherInterface<R> {
    using X = std::remove_cvref_t<R>;

public:
    explicit SideMatcher(M m) : m_(std::move(m)) {
        if constexpr (side == Side::some) {
            static_assert(optional_like<X>, "IsSome needs a result::Option or a std::optional; use IsOk for a Result");
        } else {
            static_assert(testable<X> && !optional_like<X>,
                          "IsOk and IsErr need a Result, std::expected, Diagnosed or a type with a result::try_traits "
                          "specialization; use IsSome and IsNone for an optional");
        }
    }

    bool MatchAndExplain(R r, ::testing::MatchResultListener* listener) const override {
        constexpr bool wants_failure = side == Side::err;
        if (test_failed(r) != wants_failure) {
            if constexpr (side == Side::ok) {
                *listener << "which failed:\n" << indented(failure_text(r));
            } else if constexpr (side == Side::err) {
                *listener << "which succeeded: " << success_text(r);
            } else {
                *listener << "which is None";
            }
            return false;
        }
        if constexpr (std::is_same_v<M, AnyPayload>) {
            return true;
        } else if constexpr (has_result_and_warnings<X>) {
            return match(r.result(), *listener);
        } else {
            return match(r, *listener);
        }
    }

    void DescribeTo(std::ostream* os) const override {
        *os << side_text(side, "is Ok", "is Err", "is Some");
        if constexpr (!std::is_same_v<M, AnyPayload>) {
            *os << side_text(side, ", with a value that ", ", with an error that ", ", with a value that ");
            matcher_for<payload_t<X, side>>(m_).DescribeTo(os);
        }
    }

    void DescribeNegationTo(std::ostream* os) const override {
        *os << side_text(side, "isn't Ok", "isn't Err", "isn't Some");
        if constexpr (!std::is_same_v<M, AnyPayload>) {
            *os << side_text(side, ", or has a value that ", ", or has an error that ", ", or has a value that ");
            matcher_for<payload_t<X, side>>(m_).DescribeNegationTo(os);
        }
    }

private:
    template <class Y>
    bool match(const Y& r, ::testing::MatchResultListener& listener) const {
        if constexpr (side == Side::err) {
            return match_payload(m_, peek_error(r), "error", listener);
        } else {
            return match_payload(m_, peek_value(r), "value", listener);
        }
    }

    M m_;
};

/** @brief What `IsOk(m)` and the like return: converts to a matcher for any result type. */
template <class M, Side side>
class SideMatcherFactory {
public:
    explicit SideMatcherFactory(M m) : m_(std::move(m)) {}

    /** @brief The matcher for `R`. */
    template <class R>
    operator ::testing::Matcher<R>() const { // NOLINT(google-explicit-constructor)
        return ::testing::Matcher<R>(new SideMatcher<R, M, side>(m_));
    }

private:
    M m_;
};

/** @brief The part of an error that `HasMessage`, `HasKind` and `HasContext` look at. */
enum class ErrorPart { message, kind, context };

/** @brief The one of three texts that belongs to `part`. */
[[nodiscard]] constexpr const char* part_text(ErrorPart part, const char* message, const char* kind, const char* context) {
    switch (part) {
    case ErrorPart::message: return message;
    case ErrorPart::kind: return kind;
    case ErrorPart::context: break;
    }
    return context;
}

template <class E, ErrorPart part>
auto error_part_type() {
    if constexpr (part == ErrorPart::kind) {
        return std::type_identity<std::remove_cvref_t<decltype(std::declval<const std::remove_cvref_t<E>&>().kind())>>();
    } else {
        return std::type_identity<std::string>();
    }
}

/** @brief The type of `part` in the error type `E`. */
template <class E, ErrorPart part>
using error_part_t = typename decltype(error_part_type<E, part>())::type;

/** @brief `HasMessage`, `HasKind` or `HasContext` for the error type `E`. */
template <class E, class M, ErrorPart part>
class ErrorPartMatcher : public ::testing::MatcherInterface<E> {
public:
    explicit ErrorPartMatcher(M m) : m_(std::move(m)) {}

    bool MatchAndExplain(E e, ::testing::MatchResultListener* listener) const override {
        if constexpr (part == ErrorPart::message) {
            return match_payload(m_, std::string(e.message()), "message", *listener);
        } else if constexpr (part == ErrorPart::kind) {
            return match_payload(m_, e.kind(), "kind", *listener);
        } else {
            for (const std::string& message : e.chain()) {
                if (matcher_for<std::string>(m_).Matches(message)) {
                    *listener << "whose message " << debug_string(message) << " matches";
                    return true;
                }
            }
            *listener << "none of whose messages matches";
            return false;
        }
    }

    void DescribeTo(std::ostream* os) const override {
        *os << part_text(part, "has a message that ", "has a kind that ", "has a message in its chain that ");
        matcher_for<error_part_t<E, part>>(m_).DescribeTo(os);
    }

    void DescribeNegationTo(std::ostream* os) const override {
        *os << part_text(part, "has a message that ", "has a kind that ", "has only messages in its chain that ");
        matcher_for<error_part_t<E, part>>(m_).DescribeNegationTo(os);
    }

private:
    M m_;
};

/** @brief What `HasMessage(m)` and the like return: converts to a matcher for any error type. */
template <class M, ErrorPart part>
class ErrorPartMatcherFactory {
public:
    explicit ErrorPartMatcherFactory(M m) : m_(std::move(m)) {}

    /** @brief The matcher for the error type `E`. */
    template <class E>
    operator ::testing::Matcher<E>() const { // NOLINT(google-explicit-constructor)
        return ::testing::Matcher<E>(new ErrorPartMatcher<E, M, part>(m_));
    }

private:
    M m_;
};

/** @brief `IsNone()`. */
struct NoneMatcher {
    /** @brief Tells GoogleTest that this is a matcher. */
    using is_gtest_matcher = void;

    /** @brief Whether `o` is empty. */
    template <class O>
    bool MatchAndExplain(const O& o, ::testing::MatchResultListener*) const {
        static_assert(optional_like<O>, "IsNone needs a result::Option or a std::optional; use IsErr for a Result");
        return !o.has_value();
    }
    /** @brief Describes a match. */
    void DescribeTo(std::ostream* os) const { *os << "is None"; }
    /** @brief Describes a mismatch. */
    void DescribeNegationTo(std::ostream* os) const { *os << "isn't None"; }
};

} // namespace detail

/**
 * @brief GoogleTest matchers for results and their errors, to use with GoogleMock's `EXPECT_THAT`.
 *
 * Where one takes an argument `m`, that is a matcher for the payload or a value to compare it with.
 *
 * @code
 * using namespace result::matchers;
 * EXPECT_THAT(parse("42"), IsOk(42));
 * EXPECT_THAT(load(path), IsErr(AllOf(HasKind(ErrorKind::NotFound), HasMessage(HasSubstr("missing")))));
 * EXPECT_THAT(find(users, "ada"), IsSome(Field(&User::age, Gt(30))));
 * @endcode
 */
namespace matchers {

/**
 * @brief Matches an `Ok`: of a `Result`, a `std::expected`, a `Diagnosed` or a type with a
 * `try_traits` specialization.
 */
[[nodiscard]] inline auto IsOk() {
    return detail::SideMatcherFactory<detail::AnyPayload, detail::Side::ok>(detail::AnyPayload());
}

/**
 * @brief Matches an `Ok` whose value matches `m`.
 *
 * @param m a matcher, or a value the `Ok` value must equal.
 */
template <class M>
[[nodiscard]] auto IsOk(M m) {
    return detail::SideMatcherFactory<M, detail::Side::ok>(std::move(m));
}

/** @brief Matches an `Err`, of the same types as `IsOk`. */
[[nodiscard]] inline auto IsErr() {
    return detail::SideMatcherFactory<detail::AnyPayload, detail::Side::err>(detail::AnyPayload());
}

/**
 * @brief Matches an `Err` whose error matches `m`.
 *
 * @param m a matcher (see also `HasMessage`, `HasKind` and `HasContext`), or a value the error must
 * equal.
 */
template <class M>
[[nodiscard]] auto IsErr(M m) {
    return detail::SideMatcherFactory<M, detail::Side::err>(std::move(m));
}

/** @brief Matches a `result::Option` or a `std::optional` with a value. */
[[nodiscard]] inline auto IsSome() {
    return detail::SideMatcherFactory<detail::AnyPayload, detail::Side::some>(detail::AnyPayload());
}

/**
 * @brief Matches a `result::Option` or a `std::optional` whose value matches `m`.
 *
 * @param m a matcher, or a value the payload must equal.
 */
template <class M>
[[nodiscard]] auto IsSome(M m) {
    return detail::SideMatcherFactory<M, detail::Side::some>(std::move(m));
}

/** @brief Matches an empty `result::Option` or `std::optional`. */
[[nodiscard]] inline auto IsNone() { return detail::NoneMatcher(); }

/**
 * @brief Matches an error whose `message()` matches `m`: a `result::Error`'s outermost message, or
 * a `std::error_code`'s.
 *
 * @param m a matcher for a `std::string`, or the whole message.
 */
template <class M>
[[nodiscard]] auto HasMessage(M m) {
    return detail::ErrorPartMatcherFactory<M, detail::ErrorPart::message>(std::move(m));
}

/**
 * @brief Matches an error whose `kind()` matches `m`: a `BasicError<Kind>`.
 *
 * @param m a matcher for the kind, or the kind.
 */
template <class M>
[[nodiscard]] auto HasKind(M m) {
    return detail::ErrorPartMatcherFactory<M, detail::ErrorPart::kind>(std::move(m));
}

/**
 * @brief Matches a `result::Error` with a message that matches `m` anywhere in its `chain()`: a
 * context, or the original message.
 *
 * @param m a matcher for a `std::string`, or a whole message.
 */
template <class M>
[[nodiscard]] auto HasContext(M m) {
    return detail::ErrorPartMatcherFactory<M, detail::ErrorPart::context>(std::move(m));
}

} // namespace matchers
} // namespace result

/**
 * @def RESULT_EXPECT_OK(expr)
 * @brief Checks that `expr` succeeded; when it didn't, the test fails with the error's text and goes
 * on. A `result::Error` is printed with its causes and where it was created.
 *
 * `expr` may be a `Result`, a `std::expected`, a `std::optional`, a `result::Option`, a `Diagnosed`
 * or any type with a `result::try_traits` specialization. More text can follow: `RESULT_EXPECT_OK(f())
 * << "attempt " << i;`.
 */
#define RESULT_EXPECT_OK(...) EXPECT_PRED_FORMAT1(::result::detail::ExpectOk{#__VA_ARGS__}, (__VA_ARGS__))

/**
 * @def RESULT_ASSERT_OK(expr)
 * @brief `RESULT_EXPECT_OK`, but a failure returns from the enclosing function, which must return
 * `void`.
 */
#define RESULT_ASSERT_OK(...) ASSERT_PRED_FORMAT1(::result::detail::ExpectOk{#__VA_ARGS__}, (__VA_ARGS__))

/**
 * @def RESULT_EXPECT_ERR(expr)
 * @brief Checks that `expr` failed; when it succeeded, the test fails with the value's text and goes
 * on. Takes the same types as `RESULT_EXPECT_OK`.
 */
#define RESULT_EXPECT_ERR(...) EXPECT_PRED_FORMAT1(::result::detail::ExpectErr{#__VA_ARGS__}, (__VA_ARGS__))

/**
 * @def RESULT_ASSERT_ERR(expr)
 * @brief `RESULT_EXPECT_ERR`, but a failure returns from the enclosing function, which must return
 * `void`.
 */
#define RESULT_ASSERT_ERR(...) ASSERT_PRED_FORMAT1(::result::detail::ExpectErr{#__VA_ARGS__}, (__VA_ARGS__))

/** @cond RESULT_INTERNAL */
#define RESULT_DETAIL_ASSERT_OK_AND_ASSIGN(tmp, text, decl, ...)                                                          \
    auto&& tmp = (__VA_ARGS__);                                                                                           \
    ASSERT_PRED_FORMAT1(::result::detail::ExpectOk{text}, tmp);                                                           \
    decl = ::result::detail::test_value(::std::move(tmp))
/** @endcond */

/**
 * @def RESULT_ASSERT_OK_AND_ASSIGN(decl, expr)
 * @brief `RESULT_ASSERT_OK(expr)`, then declares `decl` from the value: `RESULT_TRY_ASSIGN` for tests.
 *
 * @code
 * RESULT_ASSERT_OK_AND_ASSIGN(const auto config, load("app.toml"));
 * RESULT_ASSERT_OK_AND_ASSIGN(const User& user, find(users, id));
 * @endcode
 *
 * The value is moved out of `expr`, also when `expr` names a variable. It expands to several
 * statements, so it can't be the body of an `if` without braces, and the enclosing function must
 * return `void`.
 */
#define RESULT_ASSERT_OK_AND_ASSIGN(decl, ...)                                                                            \
    RESULT_DETAIL_ASSERT_OK_AND_ASSIGN(RESULT_DETAIL_CAT(result_test_, __COUNTER__), #__VA_ARGS__, decl, __VA_ARGS__)

#if defined(_MSC_VER) && !defined(__clang__)
#pragma warning(pop)
#endif
