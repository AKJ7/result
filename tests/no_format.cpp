// Without <format> (RESULT_NO_FORMAT): Debug text, panics and streams still work. Every translation
// unit of a program must agree on RESULT_NO_FORMAT, so this is its own test program.

#define RESULT_NO_FORMAT
#include <gtest/gtest.h>

#include <sstream>
#include <string>

#include <result/result.hpp>

using result::Err;
using result::Ok;
using result::Result;

static_assert(RESULT_HAS_FORMAT == 0);

TEST(NoFormat, DebugText) {
    EXPECT_EQ(result::detail::debug_string(Result<double, int>(Ok(1.5))), "Ok(1.5)");
    EXPECT_EQ(result::detail::debug_string(Result<int, std::string>(Err(std::string("e")))), "Err(\"e\")");
    EXPECT_EQ(result::detail::debug_string(Result<long, char>(Err('c'))), "Err('c')");
}

TEST(NoFormat, PanicMessage) {
    Result<int, unsigned> r = Err(7U);
    try {
        (void)r.unwrap();
        ADD_FAILURE();
    } catch (const result::BadResultAccess& e) {
        EXPECT_EQ(e.message(), "called `Result::unwrap()` on an `Err` value: 7");
    }
}

TEST(NoFormat, Stream) {
    std::ostringstream out;
    out << Result<int, int>(Ok(-3));
    EXPECT_EQ(out.str(), "Ok(-3)");
}
