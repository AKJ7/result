// <result/testing.hpp> without <format> and with the library's exceptions off. Every translation
// unit of a program must agree on both, so this is its own test program.

#define RESULT_NO_FORMAT
#define RESULT_NO_EXCEPTIONS
#include <result/testing.hpp>

#include <gtest/gtest-spi.h>

#include <string>

using result::Err;
using result::Ok;
using result::Result;

TEST(TestingMinimal, Assertions) {
    using R = Result<int, std::string>;
    RESULT_EXPECT_OK(R(Ok(1)));
    RESULT_EXPECT_ERR(R(Err(std::string("e"))));
    RESULT_ASSERT_OK_AND_ASSIGN(const int value, R(Ok(2)));
    EXPECT_EQ(value, 2);
    EXPECT_NONFATAL_FAILURE(RESULT_EXPECT_OK(R(Err(std::string("boom")))), "Err(\"boom\")");
}

TEST(TestingMinimal, Matchers) {
    const testing::Matcher<const Result<int, int>&> is_two = result::matchers::IsOk(2);
    EXPECT_TRUE(is_two.Matches(Ok(2)));
    EXPECT_FALSE(is_two.Matches(Ok(3)));
    EXPECT_FALSE(is_two.Matches(Err(2)));
}
