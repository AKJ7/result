// Comparison and hashing.

#include <gtest/gtest.h>

#include <algorithm>
#include <compare>
#include <string>
#include <unordered_set>
#include <vector>

#include "support/types.hpp"

using namespace test;

using R = Result<int, int>;

static_assert(std::is_same_v<decltype(R(Ok(1)) <=> R(Ok(2))), std::strong_ordering>);
static_assert(std::is_same_v<decltype(Result<double, int>(Ok(1.0)) <=> Result<double, int>(Ok(2.0))),
                             std::partial_ordering>);

struct OnlyEqual {
    int v;
    friend bool operator==(const OnlyEqual&, const OnlyEqual&) = default;
};
template <class A>
concept ordered = requires(const A& a) { a < a; };
static_assert(!ordered<Result<OnlyEqual, int>>);
static_assert(ordered<R>);

// No comparison with a bare value: it would be ambiguous for Result<int, int>.
template <class A, class B>
concept equality_with = requires(const A& a, const B& b) { a == b; };
static_assert(!equality_with<R, int>);

TEST(Compare, Equality) {
    EXPECT_EQ(R(Ok(1)), R(Ok(1)));
    EXPECT_NE(R(Ok(1)), R(Ok(2)));
    EXPECT_NE(R(Ok(1)), R(Err(1)));
    EXPECT_EQ(R(Err(1)), R(Err(1)));
    EXPECT_TRUE(R(Ok(1)) == Ok(1));
    EXPECT_TRUE(Ok(1) == R(Ok(1)));
    EXPECT_FALSE(R(Ok(1)) == Err(1));
    EXPECT_TRUE(R(Err(1)) == Err(1));
}

TEST(Compare, AcrossPayloadTypes) {
    Result<std::string, int> owned = Ok(std::string("a"));
    EXPECT_EQ(owned.as_ref(), owned);
    EXPECT_TRUE(owned == Ok("a"));
    Result<long, int> wide = Ok(1L);
    EXPECT_EQ(wide, R(Ok(1)));
    Result<void, int> u1 = Ok();
    Result<void, int> u2 = Ok();
    EXPECT_EQ(u1, u2);
    EXPECT_TRUE(u1 == Ok());
}

TEST(Compare, OkIsLessThanErr) {
    EXPECT_LT(R(Ok(1)), R(Err(0)));
    EXPECT_LT(R(Ok(1)), R(Ok(2)));
    EXPECT_LT(R(Err(1)), R(Err(2)));
    EXPECT_GT(R(Err(0)), R(Ok(100)));

    std::vector<R> rs = {Err(2), Ok(3), Err(1), Ok(1)};
    std::sort(rs.begin(), rs.end());
    EXPECT_EQ(rs, (std::vector<R>{Ok(1), Ok(3), Err(1), Err(2)}));
}

TEST(Hash, VariantMatters) {
    std::hash<R> h;
    EXPECT_NE(h(R(Ok(1))), h(R(Err(1))));
    EXPECT_EQ(h(R(Ok(1))), h(R(Ok(1))));
    std::unordered_set<Result<int, std::string>> set;
    set.insert(Ok(1));
    set.insert(Ok(1));
    set.insert(Err(std::string("x")));
    EXPECT_EQ(set.size(), 2U);
    std::hash<Result<void, int>> hv;
    EXPECT_EQ(hv(Result<void, int>(Ok())), hv(Result<void, int>(Ok())));
}
