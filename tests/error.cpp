// result::Error: messages, context, fail, RESULT_ENSURE, conversions, kinds and formatting.

#include <gtest/gtest.h>

#include <format>
#include <ranges>
#include <sstream>
#include <stdexcept>
#include <string>
#include <system_error>
#include <vector>

#include <result/error.hpp>

#include "support/types.hpp"

using namespace test;
using result::Error;

namespace {

enum class Kind { None, Usage, Network, Build };

using KindError = result::BasicError<Kind>;

int fail_line = 0;

Result<int, Error> parse_port(int port) {
    fail_line = __LINE__ + 1;
    RESULT_ENSURE(port > 0 && port < 65536, "port {} is out of range", port);
    return Ok(port);
}

Result<int, Error> always_bail(const std::string& what) { RESULT_BAIL("gave up on `{}`", what); }

Result<int, std::string> parse_digits(const std::string& s) {
    if (s.empty() || s.find_first_not_of("0123456789") != std::string::npos) {
        return Err("not a number: " + s);
    }
    return Ok(std::stoi(s));
}

Result<int, std::runtime_error> may_throw(bool fail) {
    if (fail) {
        return Err(std::runtime_error("disk on fire"));
    }
    return Ok(1);
}

Result<int, Error> load(const std::string& text) {
    RESULT_TRY_ASSIGN(int port, parse_digits(text).context("failed to read the port"));
    RESULT_TRY_ASSIGN(int checked, parse_port(port).with_context([&] { return std::format("in `{}`", text); }));
    return Ok(checked);
}

Result<int, Error> converts(bool fail) {
    RESULT_TRY_ASSIGN(int v, may_throw(fail)); // an exception type converts to Error
    return Ok(v);
}

Result<void, KindError> fetch(bool fail) {
    if (fail) {
        return result::fail(Kind::Network, "could not reach `{}`", "example.com");
    }
    return Ok();
}

Result<void, KindError> build(bool fetch_fails) {
    RESULT_TRY_VOID(fetch(fetch_fails).with_kind(Kind::Build).context("failed to build"));
    RESULT_ENSURE(!fetch_fails, Kind::Usage, "unreachable");
    return Ok();
}

} // namespace

TEST(Error, OneMessage) {
    const int line = __LINE__ + 1;
    Error e("boom");
    EXPECT_EQ(e.message(), "boom");
    EXPECT_EQ(e.root_cause(), "boom");
    EXPECT_EQ(e.chain().size(), 1U);
    EXPECT_EQ(e.location().line(), static_cast<unsigned>(line));
    EXPECT_EQ(e.to_string(), "boom");
}

TEST(Error, IsOnePointer) { static_assert(sizeof(Error) == sizeof(void*)); }

TEST(Error, Context) {
    Error e = Error("port 0 is out of range").context("line 3").context("failed to parse `cx.toml`");
    EXPECT_EQ(e.message(), "failed to parse `cx.toml`");
    EXPECT_EQ(e.root_cause(), "port 0 is out of range");
    ASSERT_EQ(e.chain().size(), 3U);
    EXPECT_EQ(e.chain()[1], "line 3");
    EXPECT_EQ(std::format("{}", e), "failed to parse `cx.toml`: line 3: port 0 is out of range");
}

TEST(Error, PrettyFormat) {
    const int line = __LINE__ + 1;
    Error e = Error("port 0 is out of range").context("line 3").context("failed to parse `cx.toml`");
    const std::string expected = std::format("failed to parse `cx.toml`\n\nCaused by:\n    0: line 3\n    1: port 0 is "
                                             "out of range\n    at {}:{}",
                                             __FILE__, line);
    EXPECT_EQ(std::format("{:#}", e), expected);
}

TEST(Error, Stream) {
    std::ostringstream os;
    os << Error("a").context("b");
    EXPECT_EQ(os.str(), "b: a");
}

TEST(Error, CopyIsDeep) {
    Error a("inner");
    Error b = a;
    b = std::move(b).context("outer");
    EXPECT_EQ(a.to_string(), "inner");
    EXPECT_EQ(b.to_string(), "outer: inner");
}

TEST(Error, MovedFrom) {
    Error a("x");
    Error b = std::move(a);
    EXPECT_EQ(b.message(), "x");
    EXPECT_EQ(a.message(), ""); // NOLINT(bugprone-use-after-move): a moved-from Error is empty
    EXPECT_TRUE(a.chain().empty());
}

TEST(Error, Fail) {
    Result<int, Error> r = result::fail("unknown flag `{}`", "--x");
    ASSERT_TRUE(r.is_err());
    EXPECT_EQ(r.unwrap_err().message(), "unknown flag `--x`");
    EXPECT_EQ(r.unwrap_err().location().line(), static_cast<unsigned>(__LINE__ - 3));
}

TEST(Error, EnsureAndBail) {
    EXPECT_EQ(parse_port(80).unwrap(), 80);
    auto bad = parse_port(0);
    ASSERT_TRUE(bad.is_err());
    EXPECT_EQ(bad.unwrap_err().message(), "port 0 is out of range");
    EXPECT_EQ(bad.unwrap_err().location().line(), static_cast<unsigned>(fail_line));
    EXPECT_EQ(always_bail("it").unwrap_err().message(), "gave up on `it`");
}

TEST(Error, ResultContext) {
    EXPECT_EQ(load("80").unwrap(), 80);
    EXPECT_EQ(load("x").unwrap_err().to_string(), "failed to read the port: not a number: x");
    EXPECT_EQ(load("0").unwrap_err().to_string(), "in `0`: port 0 is out of range");
}

TEST(Error, WithContextIsLazy) {
    int calls = 0;
    auto r = Result<int, std::string>(Ok(1)).with_context([&] {
        ++calls;
        return std::string("never");
    });
    static_assert(std::is_same_v<decltype(r), Result<int, Error>>);
    EXPECT_EQ(r.unwrap(), 1);
    EXPECT_EQ(calls, 0);
}

TEST(Error, ContextOnLvalueKeepsIt) {
    Result<int, std::string> r = Err(std::string("e"));
    auto c = r.context("ctx");
    EXPECT_EQ(c.unwrap_err().to_string(), "ctx: e");
    EXPECT_EQ(r.unwrap_err(), "e");
}

TEST(Error, ContextOnVoid) {
    Result<void, std::string> r = Err(std::string("e"));
    EXPECT_EQ(std::move(r).context("c").unwrap_err().to_string(), "c: e");
    EXPECT_TRUE((Result<void, std::string>(Ok()).context("c").is_ok()));
}

TEST(Error, ConvertsExceptions) {
    EXPECT_EQ(converts(false).unwrap(), 1);
    auto r = converts(true);
    ASSERT_TRUE(r.is_err());
    const Error& e = r.unwrap_err();
    EXPECT_EQ(e.message(), "disk on fire");
    EXPECT_EQ(e.location().line(), 0U);
    ASSERT_TRUE(e.is<std::runtime_error>());
    EXPECT_STREQ(e.downcast<std::runtime_error>()->what(), "disk on fire");
    EXPECT_EQ(e.downcast<std::logic_error>(), nullptr);
    EXPECT_FALSE(e.is<std::string>());
}

TEST(Error, ConvertsErrorCodes) {
    Result<int, Error> a = Err(std::make_error_code(std::errc::no_such_file_or_directory));
    EXPECT_EQ(a.unwrap_err().message(), std::make_error_code(std::errc::no_such_file_or_directory).message());
    EXPECT_TRUE(a.unwrap_err().is<std::error_code>());
    Result<int, Error> b = Err(std::errc::permission_denied);
    EXPECT_EQ(b.unwrap_err().message(), std::make_error_condition(std::errc::permission_denied).message());
    EXPECT_EQ(*b.unwrap_err().downcast<std::errc>(), std::errc::permission_denied);
}

TEST(Error, ConvertsFormattableAndStrings) {
    Result<int, Error> a = Err(42);
    EXPECT_EQ(a.unwrap_err().message(), "42");
    EXPECT_EQ(*a.unwrap_err().downcast<int>(), 42);
    Result<int, Error> b = Err(std::string("text"));
    EXPECT_EQ(b.unwrap_err().message(), "text");
}

TEST(Error, CopyKeepsOriginal) {
    Result<int, Error> a = Err(7);
    Error copy = a.unwrap_err();
    EXPECT_EQ(*copy.downcast<int>(), 7);
}

TEST(Error, PanicMessage) {
    Result<int, Error> r = Err(Error("inner").context("outer"));
    try {
        (void)r.unwrap();
        ADD_FAILURE();
    } catch (const result::BadResultAccess& e) {
        EXPECT_EQ(e.message(), "called `Result::unwrap()` on an `Err` value: outer: inner");
    }
}

TEST(Error, Kinds) {
    KindError plain("x");
    EXPECT_EQ(plain.kind(), Kind::None);
    KindError usage(Kind::Usage, "bad flag");
    EXPECT_EQ(usage.kind(), Kind::Usage);
    EXPECT_EQ(std::move(usage).with_kind(Kind::Build).kind(), Kind::Usage); // the innermost kind wins
    EXPECT_EQ(std::move(plain).with_kind(Kind::Build).kind(), Kind::Build);
    KindError from_plain = Error("no kind");
    EXPECT_EQ(from_plain.kind(), Kind::None);
    EXPECT_EQ(from_plain.message(), "no kind");
}

TEST(Error, KindsThroughResults) {
    EXPECT_TRUE(build(false).is_ok());
    auto r = build(true);
    ASSERT_TRUE(r.is_err());
    EXPECT_EQ(r.unwrap_err().kind(), Kind::Network);
    EXPECT_EQ(r.unwrap_err().to_string(), "failed to build: could not reach `example.com`");
    Result<int, KindError> plain = Err(KindError("x"));
    EXPECT_EQ(plain.with_kind(Kind::Build).unwrap_err().kind(), Kind::Build);
    EXPECT_EQ(plain.unwrap_err().kind(), Kind::None); // with_kind on an lvalue copies
}

TEST(Error, FailIntoKindError) {
    Result<int, KindError> r = result::fail("plain {}", 1); // an Error converts to a KindError
    EXPECT_EQ(r.unwrap_err().kind(), Kind::None);
}

TEST(Error, Callables) {
    Result<int, Error> r = Err(Error("inner"));
    auto c = std::move(r).map_err(result::context("outer"));
    EXPECT_EQ(c.unwrap_err().to_string(), "outer: inner");
    Result<int, KindError> k = Err(KindError("x"));
    EXPECT_EQ(std::move(k).map_err(result::with_kind(Kind::Usage)).unwrap_err().kind(), Kind::Usage);
}

TEST(Error, Join) {
    std::vector<Error> errors{Error("a"), Error("b").context("c")};
    Error joined = Error::join(std::move(errors));
    EXPECT_EQ(joined.message(), "a\nc: b");
    std::vector<KindError> kinds{KindError("x"), KindError(Kind::Usage, "y"), KindError(Kind::Build, "z")};
    EXPECT_EQ(KindError::join(std::move(kinds)).kind(), Kind::Usage);
}

TEST(Error, JoinWithCollectAll) {
    auto parse = [](const std::string& s) -> Result<int, Error> {
        RESULT_TRY_ASSIGN(int v, parse_digits(s));
        return Ok(v);
    };
    const std::vector<std::string> in{"1", "x", "y"};
    auto r = result::collect_all<std::vector<int>>(in | std::views::transform(parse)).map_err(Error::join);
    static_assert(std::is_same_v<decltype(r), Result<std::vector<int>, Error>>);
    EXPECT_EQ(r.unwrap_err().message(), "not a number: x\nnot a number: y");
}

#if defined(__cpp_lib_expected)
TEST(Error, ExpectedTransformError) {
    std::expected<int, Error> e = std::unexpected(Error("inner"));
    auto c = e.transform_error(result::context("outer"));
    EXPECT_EQ(c.error().to_string(), "outer: inner");
}
#endif
