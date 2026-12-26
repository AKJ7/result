// <result/testing.hpp>'s matchers with GoogleMock's EXPECT_THAT.

#include <result/testing.hpp>

#include <string>
#include <string_view>
#include <system_error>

#include <gtest/gtest.h>

// Some builds provide GoogleTest without GoogleMock.
#if !__has_include(<gmock/gmock.h>)

TEST(Matchers, NeedGoogleMock) { GTEST_SKIP() << "GoogleMock isn't on the include path"; }

#else

#include <gmock/gmock.h>

#include <memory>
#include <optional>
#include <vector>

#include <result/diagnosed.hpp>
#include <result/error.hpp>
#include <result/option.hpp>

#include "support/types.hpp"

using namespace test;
using namespace result::matchers;
using result::Option;
using result::Some;
using testing::_;
using testing::AllOf;
using testing::ElementsAre;
using testing::Field;
using testing::Gt;
using testing::HasSubstr;
using testing::Not;
using testing::Pointee;

namespace {

using R = Result<int, std::string>;

enum class Kind { Other, NotFound };
using KindError = result::BasicError<Kind>;

struct User {
    int age;
};

/** @brief Why `x` doesn't match `m`, or "matches". */
template <class X, class M>
std::string explain(const X& x, const M& m) {
    testing::StringMatchResultListener listener;
    if (testing::ExplainMatchResult(m, x, &listener)) {
        return "matches";
    }
    return listener.str();
}

template <class X>
std::string describe(const testing::Matcher<X>& m) {
    return testing::DescribeMatcher<X>(m);
}

} // namespace

TEST(Matchers, IsOkAndIsErr) {
    const R ok = Ok(42);
    const R err = Err(std::string("not a number: x"));
    EXPECT_THAT(ok, IsOk());
    EXPECT_THAT(ok, IsOk(42));
    EXPECT_THAT(ok, IsOk(Gt(40)));
    EXPECT_THAT(ok, IsOk(_));
    EXPECT_THAT(ok, Not(IsOk(41)));
    EXPECT_THAT(ok, Not(IsErr()));
    EXPECT_THAT(err, IsErr());
    EXPECT_THAT(err, IsErr("not a number: x"));
    EXPECT_THAT(err, IsErr(HasSubstr("not a number")));
    EXPECT_THAT(err, Not(IsErr(HasSubstr("other"))));
    EXPECT_THAT(err, Not(IsOk()));
    EXPECT_THAT(err, Not(IsOk(42)));
}

TEST(Matchers, PayloadTypes) {
    EXPECT_THAT((Result<void, int>(Ok())), IsOk());
    EXPECT_THAT((Result<void, int>(Err(2))), IsErr(2));
    int x = 5;
    EXPECT_THAT((Result<int&, int>(Ok(std::ref(x)))), IsOk(5));
    EXPECT_THAT((Result<std::unique_ptr<int>, int>(Ok(std::make_unique<int>(3)))), IsOk(Pointee(3)));
    EXPECT_THAT((Result<std::vector<int>, int>(Ok(std::vector<int>{1, 2}))), IsOk(ElementsAre(1, Gt(1))));
    EXPECT_THAT((Result<std::size_t, int>(Ok(std::size_t{3}))), IsOk(3U));
    EXPECT_THAT((Result<R, int>(Ok(R(Ok(1))))), IsOk(IsOk(1)));
    const std::string text = "text";
    EXPECT_THAT((Result<const char*, int>(Ok(text.c_str()))), IsOk("text"));   // the text, not the pointer
    EXPECT_THAT((Result<std::string_view, int>(Ok(std::string_view(text)))), IsOk("text"));
    // A matcher that is already bound to a type.
    const testing::Matcher<int> typed = Gt(1);
    EXPECT_THAT(R(Ok(2)), IsOk(typed));
}

TEST(Matchers, InContainers) {
    const std::vector<R> results{Ok(1), Err(std::string("bad"))};
    EXPECT_THAT(results, ElementsAre(IsOk(1), IsErr("bad")));
}

TEST(Matchers, Optionals) {
    EXPECT_THAT(Some(3), IsSome());
    EXPECT_THAT(Some(3), IsSome(3));
    EXPECT_THAT(Some(User{36}), IsSome(Field(&User::age, Gt(30))));
    EXPECT_THAT(Option<int>(), IsNone());
    EXPECT_THAT(Option<int>(), Not(IsSome(3)));
    EXPECT_THAT(Some(3), Not(IsNone()));
    EXPECT_THAT(std::optional<int>(3), IsSome(3));
    EXPECT_THAT(std::optional<int>(), IsNone());
    int x = 1;
    EXPECT_THAT(Option<int&>(x), IsSome(1));
}

TEST(Matchers, Errors) {
    const Result<int, KindError> r =
        Err(KindError(Kind::NotFound, "no such file").context("failed to load `app.toml`"));
    EXPECT_THAT(r, IsErr(HasKind(Kind::NotFound)));
    EXPECT_THAT(r, IsErr(Not(HasKind(Kind::Other))));
    EXPECT_THAT(r, IsErr(HasMessage("failed to load `app.toml`")));
    EXPECT_THAT(r, IsErr(HasMessage(HasSubstr("app.toml"))));
    EXPECT_THAT(r, IsErr(Not(HasMessage(HasSubstr("no such file")))));   // only the outermost
    EXPECT_THAT(r, IsErr(HasContext("no such file")));
    EXPECT_THAT(r, IsErr(HasContext(HasSubstr("load"))));
    EXPECT_THAT(r, IsErr(Not(HasContext("other"))));
    EXPECT_THAT(r, IsErr(AllOf(HasKind(Kind::NotFound), HasMessage(HasSubstr("load")))));
    const Result<int, std::error_code> code = Err(std::make_error_code(std::errc::permission_denied));
    EXPECT_THAT(code, IsErr(HasMessage(Not(""))));
}

TEST(Matchers, Diagnosed) {
    result::Diagnosed<int, std::string> d = Ok(3);
    d.warn("careful");
    EXPECT_THAT(d, IsOk(3));
    EXPECT_THAT(d, Not(IsErr()));
}

#if defined(__cpp_lib_expected)
TEST(Matchers, Expected) {
    using X = std::expected<int, std::string>;
    EXPECT_THAT(X(1), IsOk(1));
    EXPECT_THAT(X(std::unexpected(std::string("e"))), IsErr("e"));
    EXPECT_THAT((std::expected<void, int>()), IsOk());
}
#endif

TEST(Matchers, Explanations) {
    const R ok = Ok(42);
    const R err = Err(std::string("bad"));
    EXPECT_EQ(explain(err, IsOk(42)), "which failed:\n  Err(\"bad\")");
    EXPECT_EQ(explain(ok, IsErr()), "which succeeded: Ok(42)");
    EXPECT_EQ(explain(ok, IsOk(41)), "whose value 42 doesn't match");
    EXPECT_EQ(explain(Result<R, int>(Ok(ok)), IsOk(IsOk(41))),
              "whose value Ok(42) doesn't match, whose value 42 doesn't match");
    EXPECT_EQ(explain(Option<int>(), IsSome()), "which is None");
    const Result<int, result::Error> with_cause = Err(result::Error("inner").context("outer"));
    EXPECT_NE(explain(with_cause, IsOk()).find("0: inner"), std::string::npos);
    EXPECT_EQ(explain(with_cause, IsErr(HasContext("x"))),
              "whose error outer: inner doesn't match, none of whose messages matches");
}

TEST(Matchers, Descriptions) {
    EXPECT_EQ(describe<const R&>(IsOk()), "is Ok");
    EXPECT_EQ(describe<const R&>(IsOk(4)), "is Ok, with a value that is equal to 4");
    EXPECT_EQ(describe<const R&>(Not(IsErr("e"))), "isn't Err, or has an error that isn't equal to \"e\"");
    EXPECT_EQ(describe<const Option<int>&>(IsNone()), "is None");
    EXPECT_EQ(describe<const result::Error&>(HasMessage("m")), "has a message that is equal to \"m\"");
}

#endif
