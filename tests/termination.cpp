// Termination: result::termination, ExitCode, and BasicError's report with exit_code_of.

#include <gtest/gtest.h>

#include <cstdio>
#include <span>
#include <string>

#include <result/error.hpp>

#include "support/types.hpp"

using namespace test;

namespace {

/** @brief An error with its own exit status and output. */
struct StatusError {
    int status;
    std::string text;
};

namespace app {

enum class ErrorKind { Other, Usage, Network };

constexpr int exit_code_of(ErrorKind k) {
    switch (k) {
    case ErrorKind::Usage: return 2;
    case ErrorKind::Network: return 5;
    case ErrorKind::Other: break;
    }
    return 1;
}

using Error = result::BasicError<ErrorKind>;

} // namespace app

enum class PlainKind { None, Some };

} // namespace

template <>
struct result::termination<StatusError> {
    static int report(const StatusError& e) {
        std::fprintf(stderr, "error: %s\n", e.text.c_str());
        return e.status;
    }
};

TEST(Termination, DefaultIsUnchanged) {
    testing::internal::CaptureStderr();
    EXPECT_EQ(result::exit_code(Result<int, int>(Err(3))), 1);
    EXPECT_EQ(testing::internal::GetCapturedStderr(), "Error: 3\n");
}

TEST(Termination, Specialization) {
    EXPECT_EQ(result::exit_code(Result<void, StatusError>(Ok())), 0);
    testing::internal::CaptureStderr();
    EXPECT_EQ(result::exit_code(Result<void, StatusError>(Err(StatusError{7, "disk full"}))), 7);
    EXPECT_EQ(testing::internal::GetCapturedStderr(), "error: disk full\n");
}

TEST(Termination, ExitCode) {
    EXPECT_EQ(result::exit_code(Result<result::ExitCode, int>(Ok(result::ExitCode(3)))), 3);
    EXPECT_EQ(result::exit_code(Result<result::ExitCode, int>(Ok(result::ExitCode::SUCCESS))), 0);
    EXPECT_EQ(result::exit_code(result::ExitCode::FAILURE), 1);
    static_assert(result::ExitCode::FAILURE == result::ExitCode(1));
}

TEST(Termination, ErrorPrintsTheChain) {
    const int line = __LINE__ + 1;
    Result<void, result::Error> r = Err(result::Error("inner").context("outer"));
    testing::internal::CaptureStderr();
    EXPECT_EQ(result::exit_code(r), 1);
    EXPECT_EQ(testing::internal::GetCapturedStderr(),
              std::format("Error: outer\n\nCaused by:\n    0: inner\n    at {}:{}\n", __FILE__, line));
}

TEST(Termination, ExitCodeOfKind) {
    testing::internal::CaptureStderr();
    EXPECT_EQ(result::exit_code(Result<int, app::Error>(Err(app::Error(app::ErrorKind::Usage, "bad flag")))), 2);
    EXPECT_EQ(result::exit_code(Result<int, app::Error>(Err(app::Error(app::ErrorKind::Network, "offline")))), 5);
    EXPECT_EQ(result::exit_code(Result<int, app::Error>(Err(app::Error("other")))), 1);
    // A kind without exit_code_of exits with 1.
    using P = result::BasicError<PlainKind>;
    EXPECT_EQ(result::exit_code(Result<int, P>(Err(P(PlainKind::Some, "x")))), 1);
    (void)testing::internal::GetCapturedStderr();
}

namespace {

result::ExitCode run_with_code(std::span<char*>) { return result::ExitCode(4); }

} // namespace

TEST(Termination, RunMainWithExitCode) {
    char name[] = "prog";
    char* argv[] = {name, nullptr};
    EXPECT_EQ(result::detail::run_main(run_with_code, 1, argv), 4);
}
