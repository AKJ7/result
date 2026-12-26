// Interop: std::expected, std::optional, exceptions, errno and std::errc.

// std::fopen sets errno for from_errno; MSVC deprecates it in favour of fopen_s.
#if defined(_MSC_VER) && !defined(_CRT_SECURE_NO_WARNINGS)
#define _CRT_SECURE_NO_WARNINGS
#endif

#include <gtest/gtest.h>

#include <cerrno>
#include <charconv>
#include <cstdio>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <system_error>
#include <type_traits>

#if defined(__cpp_lib_expected)
#include <expected>
#endif

#include "support/types.hpp"

using namespace test;

// --- std::expected (C++23 only) -----------------------------------------------------------------

#if defined(__cpp_lib_expected)
TEST(Expected, RoundTrip) {
    std::expected<int, std::string> e = 3;
    Result<int, std::string> r = result::from_expected(e);
    EXPECT_EQ(r, Ok(3));
    EXPECT_EQ(r.to_expected(), e);
    EXPECT_EQ((static_cast<std::expected<int, std::string>>(r)), e);

    std::expected<int, std::string> u = std::unexpected(std::string("bad"));
    EXPECT_EQ(result::from_expected(u), Err(std::string("bad")));
    EXPECT_EQ(result::from_expected(u).to_expected(), u);
}

TEST(Expected, VoidAndMoveOnly) {
    std::expected<void, int> v;
    EXPECT_EQ(result::from_expected(v), Ok());
    EXPECT_TRUE((Result<void, int>(Ok()).to_expected().has_value()));

    std::expected<std::unique_ptr<int>, int> p = std::make_unique<int>(4);
    auto r = result::from_expected(std::move(p));
    EXPECT_EQ(*r.unwrap(), 4);
    auto back = std::move(r).to_expected();
    EXPECT_EQ(**back, 4);
}

/** @brief Generic code written for std::expected compiles unchanged with Result. */
template <class X>
int expected_style(const X& x) {
    if (!x.has_value()) {
        return -x.error();
    }
    return *x + x.value() + x.value_or(0) + x.transform([](int v) { return v; }).value();
}

TEST(Expected, SameGenericCode) {
    using X = std::expected<int, int>;
    using Y = Result<int, int>;
    EXPECT_EQ(expected_style(X(2)), expected_style(Y(Ok(2))));
    EXPECT_EQ(expected_style(X(std::unexpected(5))), expected_style(Y(Err(5))));
}

template <class X>
concept from_expected_accepts = requires(X x) { result::from_expected(x); };

Result<int, std::string> parse_digit(char c) {
    if (c < '0' || c > '9') {
        return std::unexpected(std::string("not a digit"));
    }
    return Ok(c - '0');
}

TEST(Unexpected, ConstructsAnErr) {
    EXPECT_EQ(parse_digit('7'), Ok(7));
    EXPECT_EQ(parse_digit('x'), Err(std::string("not a digit")));

    const std::unexpected<std::string> u("copied");
    Result<int, std::string> copied = u;
    EXPECT_EQ(copied, Err(std::string("copied")));
    EXPECT_EQ(u.error(), "copied");

    Result<int, std::string> converted = std::unexpected("from a literal"); // const char* to std::string
    EXPECT_EQ(converted, Err(std::string("from a literal")));
    Result<int, AppError> through_error_from = std::unexpected(7); // error_from<AppError, int>
    EXPECT_EQ(through_error_from, Err(AppError{"code 7"}));

    Result<int, std::unique_ptr<int>> move_only = std::unexpected(std::make_unique<int>(4));
    EXPECT_EQ(*move_only.unwrap_err(), 4);

    Result<void, int> void_err = std::unexpected(3);
    EXPECT_EQ(void_err, Err(3));
}

TEST(Unexpected, AssignsAndCompares) {
    Result<std::string, int> r = Ok(std::string("ok"));
    r = std::unexpected(2);
    EXPECT_EQ(r, std::unexpected(2));
    EXPECT_FALSE(r == std::unexpected(3));
    r = Ok(std::string("ok again"));
    EXPECT_FALSE(r == std::unexpected(2));
}

TEST(Unexpected, ExpectedSpellings) {
    Result<int, std::string> r(std::unexpect, std::size_t{3}, 'x');
    EXPECT_EQ(r, Err(std::string("xxx")));
    static_assert(std::is_same_v<Result<int, std::string>::unexpected_type, std::unexpected<std::string>>);

    // A reference error never binds to a std::unexpected that may be a temporary.
    static_assert(!std::is_constructible_v<Result<int, const std::string&>, const std::unexpected<std::string>&>);
    static_assert(!std::is_constructible_v<Result<int, const std::string&>, std::unexpected<std::string>&&>);
    // from_expected takes a std::expected only, even though Result has an unexpected_type too.
    static_assert(!from_expected_accepts<Result<int, int>>);
}
#else
TEST(Expected, NeedsCxx23) { GTEST_SKIP() << "std::expected needs C++23: run with --profile cxx23"; }
#endif

// --- std::optional ------------------------------------------------------------------------------

TEST(Optional, OkOr) {
    std::optional<int> some = 3;
    std::optional<int> none;
    EXPECT_EQ(result::ok_or(some, std::string("missing")), Ok(3));
    EXPECT_EQ(result::ok_or(none, std::string("missing")), Err(std::string("missing")));
    static_assert(std::is_same_v<decltype(result::ok_or(some, 1)), Result<int, int>>);
}

TEST(Optional, OkOrElseIsLazy) {
    std::optional<int> some = 3;
    bool called = false;
    auto r = result::ok_or_else(some, [&] {
        called = true;
        return 0;
    });
    EXPECT_EQ(r, Ok(3));
    EXPECT_FALSE(called);
    EXPECT_EQ(result::ok_or_else(std::optional<int>(), [] { return std::string("e"); }), Err(std::string("e")));
}

// --- exceptions ---------------------------------------------------------------------------------

namespace {

int parse_or_throw(const std::string& s) {
    if (s.empty()) {
        throw std::invalid_argument("empty");
    }
    return static_cast<int>(s.size());
}

} // namespace

TEST(Exceptions, TryCall) {
    auto ok = result::try_call<std::invalid_argument>(parse_or_throw, std::string("abc"));
    static_assert(std::is_same_v<decltype(ok), Result<int, std::invalid_argument>>);
    EXPECT_EQ(ok.unwrap(), 3);
    auto err = result::try_call<std::invalid_argument>(parse_or_throw, std::string());
    EXPECT_STREQ(err.unwrap_err().what(), "empty");
    auto base = result::try_call<std::logic_error>([] { parse_or_throw(""); });
    static_assert(std::is_same_v<decltype(base), Result<void, std::logic_error>>);
    EXPECT_TRUE(base.is_err());
}

TEST(Exceptions, TryCallLetsOtherExceptionsThrough) {
    EXPECT_THROW((void)result::try_call<std::out_of_range>(parse_or_throw, std::string()), std::invalid_argument);
}

TEST(Exceptions, CatchAll) {
    auto r = result::catch_all([]() -> int { throw 42; });
    ASSERT_TRUE(r.is_err());
    try {
        std::rethrow_exception(r.unwrap_err());
    } catch (int i) {
        EXPECT_EQ(i, 42);
    }
    EXPECT_EQ(result::catch_all([] { return 1; }), Ok(1));
}

TEST(Exceptions, CatchingInAChain) {
    Result<std::string, std::invalid_argument> input = Ok(std::string("four"));
    auto n = input.and_then(result::catching<std::invalid_argument>(parse_or_throw));
    EXPECT_EQ(n.unwrap(), 4);
}

TEST(Exceptions, UnwrapOrThrow) {
    using Ex = Result<int, std::runtime_error>;
    using Ptr = Result<int, std::exception_ptr>;
    using Code = Result<int, std::error_code>;
    EXPECT_EQ((Result<int, std::string>(Ok(1)).unwrap_or_throw()), 1);
    EXPECT_THROW((void)Ex(Err(std::runtime_error("x"))).unwrap_or_throw(), std::runtime_error);
    auto ptr = std::make_exception_ptr(std::out_of_range("range"));
    EXPECT_THROW((void)Ptr(Err(ptr)).unwrap_or_throw(), std::out_of_range);
    EXPECT_THROW((void)Code(Err(std::make_error_code(std::errc::io_error))).unwrap_or_throw(), std::system_error);
    try {
        (void)Result<int, std::string>(Err(std::string("plain"))).unwrap_or_throw();
        ADD_FAILURE();
    } catch (const result::ErrorException<std::string>& e) {
        EXPECT_EQ(e.error(), "plain");
        EXPECT_STREQ(e.what(), "\"plain\"");
    }
}

// --- error codes --------------------------------------------------------------------------------

TEST(ErrorCodes, FromErrno) {
    auto bad = result::from_errno(std::fopen("/nonexistent/dir/file", "r"));
    ASSERT_TRUE(bad.is_err());
    EXPECT_EQ(bad.unwrap_err(), std::errc::no_such_file_or_directory);

    errno = EBADF;
    EXPECT_EQ(result::from_errno(-1), Err(std::error_code(EBADF, std::generic_category())));
    EXPECT_EQ(result::from_errno(5), Ok(5));
    errno = EINVAL;
    EXPECT_EQ(result::from_errno_void(-1), Err(std::error_code(EINVAL, std::generic_category())));
    EXPECT_EQ(result::from_errno_void(0), Ok());
}

TEST(ErrorCodes, FromChars) {
    int value = 0;
    std::string ok = "42";
    auto r = result::from_errc(std::from_chars(ok.data(), ok.data() + ok.size(), value));
    EXPECT_EQ(r, Ok(ok.data() + ok.size()));
    EXPECT_EQ(value, 42);

    std::string bad = "x";
    EXPECT_EQ(result::from_errc(std::from_chars(bad.data(), bad.data() + bad.size(), value)),
              Err(std::errc::invalid_argument));
    std::string big = "99999999999999999999";
    EXPECT_EQ(result::from_errc(std::from_chars(big.data(), big.data() + big.size(), value)),
              Err(std::errc::result_out_of_range));
    EXPECT_EQ(result::from_errc(std::errc{}), Ok());
}

namespace {

Result<int, std::error_code> parse_int(const std::string& s) {
    int value = 0;
    RESULT_TRY_VOID(result::from_errc(std::from_chars(s.data(), s.data() + s.size(), value)).map([](const char*) {}));
    return Ok(value);
}

} // namespace

TEST(ErrorCodes, ErrcConvertsToErrorCode) {
    EXPECT_EQ(parse_int("7"), Ok(7));
    EXPECT_EQ(parse_int("z").unwrap_err(), std::errc::invalid_argument);

    Result<int, std::system_error> sys = Result<int, std::error_code>(Err(std::make_error_code(std::errc::io_error)));
    EXPECT_EQ(sys.unwrap_err().code(), std::errc::io_error);
}
