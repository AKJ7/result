// <result/testing.hpp>'s assertions, which need only GoogleTest.

// First, so that the header is checked to include what it needs.
#include <result/testing.hpp>

#include <gtest/gtest-spi.h>

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>

#include <result/diagnosed.hpp>
#include <result/error.hpp>
#include <result/option.hpp>

#include "support/types.hpp"

using namespace test;
using result::Option;
using result::Some;

namespace {

using R = Result<int, std::string>;

R parse(const std::string& s) {
    if (s.empty() || s.find_first_not_of("0123456789") != std::string::npos) {
        return Err("not a number: " + s);
    }
    return Ok(std::stoi(s));
}

Result<void, result::Error> load() {
    return Result<void, result::Error>(Err(result::Error("permission denied"))).context("could not read `app.toml`");
}

/** @brief A type `?` learns through `try_traits`. */
struct Status {
    int code;
};

struct Opaque {};

int add(int a, int b) { return a + b; }

/** @brief The text of the only failure `f` causes, and whether it was fatal. */
template <class F>
std::pair<std::string, bool> failure_of(F f) {
    testing::TestPartResultArray failures;
    {
        const testing::ScopedFakeTestPartResultReporter reporter(
            testing::ScopedFakeTestPartResultReporter::INTERCEPT_ONLY_CURRENT_THREAD, &failures);
        f();
    }
    if (failures.size() != 1) {
        return {std::to_string(failures.size()) + " failures", false};
    }
    const testing::TestPartResult& failure = failures.GetTestPartResult(0);
    std::string text = failure.message();
    if (text.ends_with('\n')) {   // GoogleTest's own
        text.pop_back();
    }
    return {text, failure.fatally_failed()};
}

} // namespace

template <>
struct result::try_traits<Status> {
    static bool is_break(const Status& s) { return s.code != 0; }
    static int continue_value(Status&& s) { return s.code; }
    static auto residual(Status&& s) { return result::Err(s.code); }
};

TEST(TestingMacros, Pass) {
    RESULT_EXPECT_OK(parse("1"));
    RESULT_ASSERT_OK(parse("1"));
    RESULT_EXPECT_ERR(parse("x"));
    RESULT_ASSERT_ERR(parse("x"));
    RESULT_EXPECT_OK(Result<void, int>(Ok()));
    RESULT_EXPECT_OK(Result<int, std::string>(Ok(add(1, 2))));   // commas
    const R named = Ok(2);
    RESULT_EXPECT_OK(named);
}

TEST(TestingMacros, FailuresPrintTheErrorOrTheValue) {
    const auto [ok, ok_fatal] = failure_of([] { RESULT_EXPECT_OK(parse("x")); });
    EXPECT_EQ(ok, "parse(\"x\") failed:\n  Err(\"not a number: x\")");
    EXPECT_FALSE(ok_fatal);
    const auto [err, err_fatal] = failure_of([] { RESULT_EXPECT_ERR(parse("7")); });
    EXPECT_EQ(err, "parse(\"7\") succeeded, but an error was expected:\n  Ok(7)");
    EXPECT_FALSE(err_fatal);
}

TEST(TestingMacros, AssertReturns) {
    bool reached = false;
    const bool ok_fatal = failure_of([&] {
        RESULT_ASSERT_OK(parse("x"));
        reached = true;
    }).second;
    EXPECT_TRUE(ok_fatal);
    const bool err_fatal = failure_of([&] {
        RESULT_ASSERT_ERR(parse("1"));
        reached = true;
    }).second;
    EXPECT_TRUE(err_fatal);
    EXPECT_FALSE(reached);
}

TEST(TestingMacros, MoreTextCanFollow) {
    const auto [text, fatal] = failure_of([] { RESULT_EXPECT_OK(parse("x")) << "attempt " << 3; });
    EXPECT_NE(text.find("attempt 3"), std::string::npos) << text;
    EXPECT_FALSE(fatal);
}

TEST(TestingMacros, ErrorIsPrintedWithItsCauses) {
    const std::string text = failure_of([] { RESULT_EXPECT_OK(load()); }).first;
    EXPECT_EQ(text.find("load() failed:\n  could not read `app.toml`\n\n  Caused by:\n"), 0U) << text;
    EXPECT_NE(text.find("\n      0: permission denied\n"), std::string::npos) << text;
    EXPECT_NE(text.find("testing.cpp:"), std::string::npos) << text;
}

TEST(TestingMacros, UnprintableError) {
    const std::string text = failure_of([] { RESULT_EXPECT_OK(Result<int, Opaque>(Err(Opaque{}))); }).first;
    EXPECT_NE(text.find("<unprintable "), std::string::npos) << text;
}

TEST(TestingMacros, EvaluateOnce) {
    int runs = 0;
    auto step = [&] {
        ++runs;
        return R(Ok(1));
    };
    RESULT_EXPECT_OK(step());
    RESULT_ASSERT_OK(step());
    RESULT_ASSERT_OK_AND_ASSIGN(const int value, step());
    EXPECT_EQ(value, 1);
    EXPECT_EQ(runs, 3);
}

TEST(TestingAssign, DeclaresTheValue) {
    RESULT_ASSERT_OK_AND_ASSIGN(const int a, parse("4"));
    RESULT_ASSERT_OK_AND_ASSIGN(auto b, Result<int, std::string>(Ok(add(a, 1))));   // twice in a scope, commas
    EXPECT_EQ(a, 4);
    EXPECT_EQ(b, 5);
}

TEST(TestingAssign, MoveOnlyAndReferences) {
    Result<std::unique_ptr<int>, int> owner = Ok(std::make_unique<int>(3));
    RESULT_ASSERT_OK_AND_ASSIGN(const std::unique_ptr<int> p, std::move(owner));
    EXPECT_EQ(*p, 3);
    int x = 1;
    RESULT_ASSERT_OK_AND_ASSIGN(int& ref, Result<int&, int>(Ok(std::ref(x))));
    EXPECT_EQ(&ref, &x);
}

TEST(TestingAssign, StopsOnAnError) {
    bool reached = false;
    const auto [text, fatal] = failure_of([&] {
        RESULT_ASSERT_OK_AND_ASSIGN(const int value, parse("x"));
        reached = value != 0;
    });
    EXPECT_EQ(text, "parse(\"x\") failed:\n  Err(\"not a number: x\")");
    EXPECT_TRUE(fatal);
    EXPECT_FALSE(reached);
}

TEST(TestingTypes, Optionals) {
    RESULT_EXPECT_OK(Some(1));
    RESULT_EXPECT_ERR(Option<int>());
    RESULT_EXPECT_ERR(std::optional<int>());
    RESULT_ASSERT_OK_AND_ASSIGN(const int value, std::optional<int>(2));
    EXPECT_EQ(value, 2);
    const std::string none = failure_of([] { RESULT_EXPECT_OK(Option<int>()); }).first;
    EXPECT_EQ(none, "Option<int>() failed:\n  None");
    const std::string some = failure_of([] { RESULT_EXPECT_ERR(Some(1)); }).first;
    EXPECT_EQ(some, "Some(1) succeeded, but an error was expected:\n  Some(1)");
}

TEST(TestingTypes, UserType) {
    RESULT_EXPECT_OK(Status{0});
    RESULT_EXPECT_ERR(Status{4});
    const std::string text = failure_of([] { RESULT_EXPECT_OK(Status{4}); }).first;
    EXPECT_EQ(text, "Status{4} failed:\n  Err(4)");
}

TEST(TestingTypes, DiagnosedListsItsWarnings) {
    using D = result::Diagnosed<int, std::string>;
    D ok = Ok(3);
    ok.warn("careful");
    RESULT_EXPECT_OK(ok);
    D bad = Err(std::string("boom"));
    bad.warn("careful");
    RESULT_EXPECT_ERR(bad);
    const std::string text = failure_of([&] { RESULT_EXPECT_OK(bad); }).first;
    EXPECT_EQ(text, "bad failed:\n  Err(\"boom\")\n  warning: careful");
    RESULT_ASSERT_OK_AND_ASSIGN(const int value, ok);
    EXPECT_EQ(value, 3);
}

// The value comes out of a temporary Diagnosed: a declared reference must keep it alive. The strings
// are too long for the small-string buffer, so that the asan profile sees a dangling one.
TEST(TestingAssign, ReferencesToTheValueOfATemporaryDiagnosed) {
    const std::string expected(100, 'x');
    const auto make = [&] {
        result::Diagnosed<std::string, std::string> d = Ok(expected);
        d.warn("careful");
        return d;
    };
    RESULT_ASSERT_OK_AND_ASSIGN(const std::string& by_const_ref, make());
    RESULT_ASSERT_OK_AND_ASSIGN(auto&& by_auto_ref, make());
    RESULT_ASSERT_OK_AND_ASSIGN(const std::string by_value, make());
    EXPECT_EQ(by_const_ref, expected);
    EXPECT_EQ(by_auto_ref, expected);
    EXPECT_EQ(by_value, expected);
}

#if defined(__cpp_lib_expected)
TEST(TestingTypes, Expected) {
    using X = std::expected<int, std::string>;
    RESULT_EXPECT_OK(X(1));
    RESULT_EXPECT_OK((std::expected<void, int>()));
    RESULT_EXPECT_ERR(X(std::unexpected(std::string("e"))));
    RESULT_ASSERT_OK_AND_ASSIGN(const int value, X(5));
    EXPECT_EQ(value, 5);
    const std::string error = failure_of([] { RESULT_EXPECT_OK(X(std::unexpected(std::string("e")))); }).first;
    EXPECT_NE(error.find("Err(\"e\")"), std::string::npos) << error;
    const std::string success = failure_of([] { RESULT_EXPECT_ERR(X(5)); }).first;
    EXPECT_NE(success.find("Ok(5)"), std::string::npos) << success;
}
#endif
