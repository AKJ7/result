// Converting to std::optional: ok, err, transpose.

#include <gtest/gtest.h>

#include <optional>
#include <string>
#include <type_traits>

#include "support/types.hpp"

using namespace test;

static_assert(std::is_same_v<decltype(std::declval<Result<int, std::string>&>().ok()), std::optional<int>>);
static_assert(std::is_same_v<decltype(std::declval<Result<int, std::string>&>().err()), std::optional<std::string>>);
static_assert(std::is_same_v<decltype(std::declval<Result<void, int>&>().ok()), std::optional<result::Unit>>);

TEST(Option, OkAndErr) {
    Result<int, std::string> ok = Ok(2);
    Result<int, std::string> err = Err(std::string("e"));
    EXPECT_EQ(ok.ok(), std::optional<int>(2));
    EXPECT_EQ(ok.err(), std::nullopt);
    EXPECT_EQ(err.ok(), std::nullopt);
    EXPECT_EQ(err.err(), std::optional<std::string>("e"));
}

TEST(Option, OkMovesFromRvalues) {
    Counts counts;
    Result<Counted, int> r = Ok(Counted(counts, 1));
    const int copies = counts.copies;
    std::optional<Counted> o = std::move(r).ok();
    EXPECT_EQ(o->value(), 1);
    EXPECT_EQ(counts.copies, copies);
}

TEST(Option, References) {
    int x = 3;
    Result<int&, int> r = Ok(std::ref(x));
    auto o = r.ok();
    ASSERT_TRUE(o.has_value());
    int& back = *o;
    EXPECT_EQ(&back, &x);

    Result<std::string, int> s = Ok(std::string("borrowed"));
    auto view = s.as_ref().ok();
    const std::string& same = *view;
    EXPECT_EQ(&same, &s.unwrap());
}

TEST(Option, Void) {
    Result<void, int> ok = Ok();
    Result<void, int> err = Err(1);
    EXPECT_TRUE(ok.ok().has_value());
    EXPECT_FALSE(err.ok().has_value());
}

TEST(Option, Transpose) {
    using R = Result<std::optional<int>, std::string>;
    R some = Ok(std::optional<int>(5));
    R none = Ok(std::optional<int>());
    R err = Err(std::string("e"));

    auto t_some = some.transpose();
    static_assert(std::is_same_v<decltype(t_some), std::optional<Result<int, std::string>>>);
    ASSERT_TRUE(t_some.has_value());
    EXPECT_EQ(*t_some, Ok(5));
    EXPECT_FALSE(none.transpose().has_value());
    ASSERT_TRUE(err.transpose().has_value());
    EXPECT_EQ(*err.transpose(), Err(std::string("e")));
}

TEST(Option, TransposeRoundTrip) {
    using R = Result<std::optional<int>, std::string>;
    for (const R& r : {R(Ok(std::optional<int>(5))), R(Ok(std::optional<int>())), R(Err(std::string("e")))}) {
        EXPECT_EQ(result::transpose(r.transpose()), r);
    }
    std::optional<Result<int, std::string>> o = Result<int, std::string>(Ok(1));
    EXPECT_EQ(result::transpose(std::move(o)), R(Ok(std::optional<int>(1))));
}
