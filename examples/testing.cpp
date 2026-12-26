// Testing code that returns a Result, with <result/testing.hpp>: assertions that print the error, and
// matchers for GoogleMock's EXPECT_THAT. This program is a small test suite.
//
//   cx run --example testing

#include <map>
#include <optional>
#include <string>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <result/error.hpp>
#include <result/testing.hpp>

using result::Ok;
using result::Result;

// --- the code under test ------------------------------------------------------------------------

namespace {

enum class ErrorKind { Other, NotFound, Invalid };
using Error = result::BasicError<ErrorKind>;

using Settings = std::map<std::string, std::string>;

Result<int, Error> parse_port(const std::string& text) {
    if (text.empty() || text.size() > 5 || text.find_first_not_of("0123456789") != std::string::npos) {
        return result::fail(ErrorKind::Invalid, "`{}` is not a port", text);
    }
    return Ok(std::stoi(text));
}

Result<std::string, Error> find(const Settings& settings, const std::string& key) {
    const auto it = settings.find(key);
    RESULT_ENSURE(it != settings.end(), ErrorKind::NotFound, "no setting `{}`", key);
    return Ok(it->second);
}

Result<int, Error> load_port(const Settings& settings) {
    RESULT_TRY_ASSIGN(const std::string text, find(settings, "port"));
    return parse_port(text).context("failed to load the settings");
}

std::optional<std::string> user_name(const Settings& settings) {
    const auto it = settings.find("user");
    return it == settings.end() ? std::nullopt : std::optional(it->second);
}

// --- assertions: they need only GoogleTest ------------------------------------------------------

TEST(Assertions, CheckAndUnwrap) {
    // Checks that the call succeeded, then declares the value. If it fails, the test stops and prints
    //
    //   load_port({{"port", "80x"}}) failed:
    //     failed to load the settings
    //
    //     Caused by:
    //         0: `80x` is not a port
    //         at examples/testing.cpp:30
    RESULT_ASSERT_OK_AND_ASSIGN(const int port, load_port({{"port", "8080"}}));
    EXPECT_EQ(port, 8080);

    RESULT_EXPECT_OK(parse_port("80"));
    RESULT_EXPECT_ERR(parse_port("80x")) << "a port has only digits";
}

// --- matchers: for EXPECT_THAT, from GoogleMock -------------------------------------------------

using namespace result::matchers;
using testing::AllOf;
using testing::Gt;
using testing::HasSubstr;
using testing::Not;

TEST(Matchers, LookAtTheValue) {
    EXPECT_THAT(parse_port("8080"), IsOk(8080));
    EXPECT_THAT(parse_port("8080"), IsOk(Gt(1024)));
    EXPECT_THAT(user_name({{"user", "ada"}}), IsSome("ada"));
    EXPECT_THAT(user_name({}), IsNone());
}

TEST(Matchers, LookAtTheError) {
    EXPECT_THAT(load_port({}), IsErr(HasKind(ErrorKind::NotFound)));
    // HasMessage looks at the outermost message, HasContext at every one.
    EXPECT_THAT(load_port({{"port", "80x"}}),
                IsErr(AllOf(HasKind(ErrorKind::Invalid), HasMessage("failed to load the settings"),
                            HasContext(HasSubstr("`80x`")))));
    EXPECT_THAT(load_port({{"port", "80x"}}), Not(IsOk()));
}

} // namespace

int main(int argc, char** argv) {
    testing::InitGoogleMock(&argc, argv);
    return RUN_ALL_TESTS();
}
