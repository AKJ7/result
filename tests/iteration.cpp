// Iteration: iter, iter_mut, into_iter, range-for and std::ranges.

#include <gtest/gtest.h>

#include <memory>
#include <ranges>
#include <string>
#include <vector>

#include "support/types.hpp"

using namespace test;

using R = Result<int, std::string>;

static_assert(std::ranges::view<result::Iter<int>>);
static_assert(std::ranges::contiguous_range<result::Iter<int>>);
static_assert(std::ranges::borrowed_range<result::Iter<int>>);
static_assert(std::ranges::sized_range<result::IterMut<int>>);
static_assert(std::ranges::view<result::IntoIter<std::unique_ptr<int>>>);
static_assert(!std::ranges::borrowed_range<result::IntoIter<int>>);
static_assert(std::ranges::range<R>);

TEST(Iteration, RangeForRunsOnceForOk) {
    R ok = Ok(3);
    R err = Err(std::string("e"));
    int runs = 0;
    for (int& v : ok) {
        v += 1;
        ++runs;
    }
    for ([[maybe_unused]] int v : err) {
        ++runs;
    }
    EXPECT_EQ(runs, 1);
    EXPECT_EQ(ok.unwrap(), 4);
    EXPECT_EQ(std::ranges::distance(ok), 1);
    EXPECT_EQ(std::ranges::distance(err), 0);
}

TEST(Iteration, IterAndIterMut) {
    R ok = Ok(1);
    EXPECT_EQ(ok.iter().size(), 1U);
    EXPECT_EQ(ok.iter().front(), 1);
    for (int& v : ok.iter_mut()) {
        v = 9;
    }
    EXPECT_EQ(ok.unwrap(), 9);
    R err = Err(std::string("e"));
    EXPECT_TRUE(err.iter().empty());
}

TEST(Iteration, IntoIterOwnsTheValue) {
    Result<std::unique_ptr<int>, int> r = Ok(std::make_unique<int>(5));
    auto owned = std::move(r).into_iter();
    ASSERT_EQ(owned.size(), 1U);
    EXPECT_EQ(**owned.begin(), 5);

    Result<std::unique_ptr<int>, int> err = Err(1);
    EXPECT_TRUE(std::move(err).into_iter().empty());
}

TEST(Iteration, JoinKeepsTheOkValues) {
    std::vector<R> rs = {Ok(1), Err(std::string("x")), Ok(3)};
    std::vector<int> oks;
    for (int v : rs | std::views::join) {
        oks.push_back(v);
    }
    EXPECT_EQ(oks, (std::vector<int>{1, 3}));
}

TEST(Iteration, References) {
    int x = 2;
    Result<int&, int> r = Ok(std::ref(x));
    for (int& v : r) {
        v = 6;
    }
    EXPECT_EQ(x, 6);
    EXPECT_EQ(r.into_iter().front(), 6);
}
