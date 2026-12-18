// Debug formatting: std::format, operator<< and the text panics use.

#include <gtest/gtest.h>

#include <format>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <system_error>

#include "support/types.hpp"

using namespace test;

namespace color {
enum class Color { Red, Green };
}

struct NotPrintable {};

static_assert(result::detail::debug_printable<Result<int, std::string>>);

TEST(Format, OkAndErr) {
    EXPECT_EQ(std::format("{}", Result<int, int>(Ok(3))), "Ok(3)");
    EXPECT_EQ(std::format("{}", Result<int, std::string>(Err(std::string("boom")))), "Err(\"boom\")");
    EXPECT_EQ(std::format("{}", Result<void, int>(Ok())), "Ok(())");
    EXPECT_EQ(std::format("{:?}", Result<int, int>(Ok(3))), "Ok(3)");
}

TEST(Format, StringsAndCharactersAreQuotedAndEscaped) {
    EXPECT_EQ(std::format("{}", Result<std::string, int>(Ok(std::string("a\"b\\c\n")))), "Ok(\"a\\\"b\\\\c\\n\")");
    EXPECT_EQ(std::format("{}", Result<char, int>(Ok('\''))), "Ok('\\'')");
    EXPECT_EQ(std::format("{}", Result<const char*, int>(Ok("c"))), "Ok(\"c\")");
    EXPECT_EQ(std::format("{}", Result<std::string, int>(Ok(std::string("\x01")))), "Ok(\"\\u{1}\")");
}

TEST(Format, NestedAndOtherTypes) {
    using Inner = Result<int, std::string>;
    EXPECT_EQ(std::format("{}", Result<Inner, std::string>(Ok(Inner(Err(std::string("x")))))), "Ok(Err(\"x\"))");
    EXPECT_EQ(std::format("{}", Result<std::optional<int>, int>(Ok(std::optional<int>(2)))), "Ok(Some(2))");
    EXPECT_EQ(std::format("{}", Result<std::optional<int>, int>(Ok(std::optional<int>()))), "Ok(None)");
    EXPECT_EQ(std::format("{}", Result<bool, int>(Ok(true))), "Ok(true)");
    EXPECT_EQ(std::format("{}", Result<int, color::Color>(Err(color::Color::Green))), "Err(color::Color(1))");
    EXPECT_EQ(std::format("{}", Result<int, std::runtime_error>(Err(std::runtime_error("io")))),
              "Err(std::runtime_error(\"io\"))");
    const std::string code = std::format("{}", Result<int, std::error_code>(
                                                   Err(std::make_error_code(std::errc::invalid_argument))));
    EXPECT_TRUE(code.starts_with("Err(error_code { category: \"generic\", value: 22, message: "));
}

TEST(Format, References) {
    std::string s = "ref";
    Result<const std::string&, int> r = Ok(std::cref(s));
    EXPECT_EQ(std::format("{}", r), "Ok(\"ref\")");
}

TEST(Format, SpecAppliesToThePayload) {
    EXPECT_EQ(std::format("{:>4}", Result<int, int>(Ok(3))), "Ok(   3)");
    EXPECT_EQ(std::format("{:.2f}", Result<double, double>(Err(1.5))), "Err(1.50)");
}

TEST(Format, UnprintablePayloadsHaveNoFormatter) {
    static_assert(!std::is_default_constructible_v<std::formatter<Result<NotPrintable, int>, char>>);
    EXPECT_EQ(result::detail::debug_string(NotPrintable{}), "<unprintable NotPrintable>");
}

TEST(Format, Stream) {
    std::ostringstream out;
    out << Result<int, std::string>(Err(std::string("e"))) << ' ' << Result<int, int>(Ok(1));
    EXPECT_EQ(out.str(), "Err(\"e\") Ok(1)");
}
