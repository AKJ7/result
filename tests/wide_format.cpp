// Formatting Result and Option into wide strings and streams.

#include <gtest/gtest.h>

#include <format>
#include <sstream>
#include <string>

#include <result/option.hpp>

#include "support/types.hpp"

using namespace test;
using result::Option;
using result::Some;

TEST(WideFormat, Result) {
    EXPECT_EQ(std::format(L"{}", Result<int, std::wstring>(Ok(3))), L"Ok(3)");
    EXPECT_EQ(std::format(L"{}", Result<int, std::wstring>(Err(std::wstring(L"a\"b")))), L"Err(\"a\\\"b\")");
    EXPECT_EQ(std::format(L"{}", Result<void, wchar_t>(Ok())), L"Ok(())");
    EXPECT_EQ(std::format(L"{}", Result<void, wchar_t>(Err(L'x'))), L"Err('x')");
    EXPECT_EQ(std::format(L"{:>4}", Result<int, int>(Ok(7))), L"Ok(   7)");
    EXPECT_EQ(std::format(L"{}", Result<Result<int, int>, int>(Ok(Result<int, int>(Err(1))))), L"Ok(Err(1))");
}

TEST(WideFormat, Option) {
    EXPECT_EQ(std::format(L"{}", Some(2.5)), L"Some(2.5)");
    EXPECT_EQ(std::format(L"{}", Option<int>()), L"None");
    EXPECT_EQ(std::format(L"{}", Some(std::wstring(L"x"))), L"Some(\"x\")");
}

TEST(WideFormat, Streams) {
    std::wostringstream os;
    os << Result<int, int>(Ok(1)) << L' ' << Some(2);
    EXPECT_EQ(os.str(), L"Ok(1) Some(2)");
}
