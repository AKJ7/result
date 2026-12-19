// result::try_traits: RESULT_TRY and co_await on std::optional, std::expected and user types.

#include <gtest/gtest.h>

#include <optional>
#include <string>
#include <type_traits>
#include <utility>

#include <result/coro.hpp>

#include "support/types.hpp"

using namespace test;

namespace {

// --- std::optional --------------------------------------------------------------------------------

std::optional<int> half(int x) {
    if (x % 2 != 0) {
        return std::nullopt;
    }
    return x / 2;
}

std::optional<int> quarter(int x) {
    RESULT_TRY_ASSIGN(int h, half(x));
    RESULT_TRY_ASSIGN(int q, half(h));
    return q;
}

std::optional<std::string> check_even(int x) {
    RESULT_TRY_VOID(half(x));
    return std::string("even");
}

// --- a user type ----------------------------------------------------------------------------------

/** @brief A status-or-value type, like those of many C++ code bases. */
template <class T>
class StatusOr {
public:
    explicit StatusOr(T value) : value_(std::move(value)) {}
    static StatusOr failure(int status) {
        StatusOr s;
        s.status_ = status;
        return s;
    }

    [[nodiscard]] bool ok() const { return status_ == 0; }
    [[nodiscard]] int status() const { return status_; }
    [[nodiscard]] T&& value() && { return std::move(*value_); }

private:
    StatusOr() = default;
    std::optional<T> value_;
    int status_ = 0;
};

} // namespace

template <class T>
struct result::try_traits<StatusOr<T>> {
    static bool is_break(const StatusOr<T>& s) { return !s.ok(); }
    static T continue_value(StatusOr<T>&& s) { return std::move(s).value(); }
    static auto residual(StatusOr<T>&& s) { return result::Err(s.status()); }
};

namespace {

StatusOr<std::string> lookup(int key) {
    if (key < 0) {
        return StatusOr<std::string>::failure(404);
    }
    return StatusOr<std::string>("value " + std::to_string(key));
}

Result<std::size_t, long> lookup_length(int key) {
    RESULT_TRY_ASSIGN(std::string v, lookup(key)); // the int status converts to long
    return Ok(v.size());
}

// --- coroutines -----------------------------------------------------------------------------------

Result<std::size_t, long> co_lookup_length(int key) {
    std::string v = co_await lookup(key);
    co_return v.size();
}

} // namespace

TEST(TryTraits, Optional) {
    EXPECT_EQ(quarter(12), 3);
    EXPECT_EQ(quarter(6), std::nullopt);
    EXPECT_EQ(quarter(5), std::nullopt);
    EXPECT_EQ(check_even(4), "even");
    EXPECT_EQ(check_even(3), std::nullopt);
}

TEST(TryTraits, UserType) {
    EXPECT_EQ(lookup_length(7), Ok(std::size_t{7}));
    EXPECT_EQ(lookup_length(-1), Err(404L));
}

TEST(TryTraits, CoAwaitUserType) {
    EXPECT_EQ(co_lookup_length(7), Ok(std::size_t{7}));
    EXPECT_EQ(co_lookup_length(-1), Err(404L));
}

TEST(TryTraits, Concept) {
    static_assert(result::detail::tryable<Result<int, int>>);
    static_assert(result::detail::tryable<const Result<int, int>&>);
    static_assert(result::detail::tryable<std::optional<int>>);
    static_assert(result::detail::tryable<StatusOr<std::string>>);
    static_assert(!result::detail::tryable<int>);
    static_assert(!result::detail::tryable<std::string>);
    // An optional's residual can't become a Result's error, as in Rust.
    static_assert(!std::is_constructible_v<Result<int, int>, std::nullopt_t>);
}

#if defined(__cpp_lib_expected)

namespace {

std::expected<int, std::string> parse_digit(char c) {
    if (c < '0' || c > '9') {
        return std::unexpected(std::string("not a digit: ") + c);
    }
    return c - '0';
}

std::expected<int, std::string> two_digits(const std::string& s) {
    RESULT_TRY_ASSIGN(int a, parse_digit(s.at(0)));
    RESULT_TRY_ASSIGN(int b, parse_digit(s.at(1)));
    return a * 10 + b;
}

Result<int, std::string> two_digits_result(const std::string& s) {
    RESULT_TRY_ASSIGN(int n, two_digits(s)); // a std::expected operand in a Result function
    return Ok(n);
}

std::expected<int, std::string> from_result(Result<int, std::string> r) {
    RESULT_TRY_ASSIGN(int n, std::move(r)); // a Result operand in a std::expected function
    return n + 1;
}

std::expected<void, std::string> check(bool ok) {
    if (!ok) {
        return std::unexpected(std::string("failed"));
    }
    return {};
}

std::expected<int, std::string> after_check(bool ok) {
    RESULT_TRY_VOID(check(ok));
    return 1;
}

Result<int, std::string> co_digits(const std::string& s) {
    int a = co_await parse_digit(s.at(0));
    int b = co_await two_digits(s.substr(1));
    co_return a + b;
}

} // namespace

TEST(TryTraits, Expected) {
    EXPECT_EQ(two_digits("42"), 42);
    EXPECT_EQ(two_digits("4x"), std::unexpected(std::string("not a digit: x")));
    EXPECT_EQ(two_digits_result("17"), Ok(17));
    EXPECT_EQ(two_digits_result("x7"), Err(std::string("not a digit: x")));
    EXPECT_EQ(from_result(Ok(1)), 2);
    EXPECT_EQ(from_result(Err(std::string("e"))), std::unexpected(std::string("e")));
    EXPECT_EQ(after_check(true), 1);
    EXPECT_EQ(after_check(false), std::unexpected(std::string("failed")));
}

TEST(TryTraits, ErrConvertsToExpected) {
    std::expected<int, std::string> e = Err(std::string("boom"));
    EXPECT_EQ(e, std::unexpected(std::string("boom")));
    std::expected<void, long> v = Err(3);
    EXPECT_EQ(v.error(), 3L);
}

TEST(TryTraits, CoAwaitExpected) {
    EXPECT_EQ(co_digits("123"), Ok(24));
    EXPECT_EQ(co_digits("1x3"), Err(std::string("not a digit: x")));
    EXPECT_EQ(co_digits("x23"), Err(std::string("not a digit: x")));
}

#endif
