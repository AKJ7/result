// The default panic handler without exceptions: it prints the message and aborts.
//
// This program is built with RESULT_NO_EXCEPTIONS, which every translation unit of a program must
// agree on; it is its own test program for that reason.

#define RESULT_NO_EXCEPTIONS
#include <gtest/gtest.h>

#include <string>

#include <result/result.hpp>

using result::Err;
using result::Ok;
using result::Result;

static_assert(RESULT_HAS_EXCEPTIONS == 0);

// The patterns stay within what GoogleTest's simple regex on Windows and POSIX regex elsewhere both
// accept: no character classes, no \d.
TEST(PanicAbortDeathTest, UnwrapOnErrAborts) {
    Result<int, std::string> r = Err(std::string("boom"));
    EXPECT_DEATH((void)r.unwrap(), "panicked at .*panic_abort\\.cpp:.+:.+:\n"
                                   "called `Result::unwrap\\(\\)` on an `Err` value: \"boom\"");
}

TEST(PanicAbortDeathTest, ExpectOnErrAborts) {
    Result<int, int> r = Err(3);
    EXPECT_DEATH((void)r.expect("needed"), "needed: 3");
}

TEST(PanicAbortDeathTest, ReturningHandlerStillAborts) {
    result::set_panic_handler([](const result::PanicInfo&) {});
    Result<int, int> r = Err(3);
    EXPECT_DEATH((void)r.unwrap(), "");
    result::set_panic_handler(nullptr);
}
