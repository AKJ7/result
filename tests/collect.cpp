// Collecting ranges of Results: collect, collect_to, sum, product, partition.

#include <gtest/gtest.h>

#include <deque>
#include <map>
#include <ranges>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "support/types.hpp"

using namespace test;

namespace {

using R = Result<int, std::string>;

R parse(std::string_view s) {
    if (s.empty() || s.find_first_not_of("0123456789") != std::string_view::npos) {
        return Err("not a number: " + std::string(s));
    }
    int v = 0;
    for (char c : s) {
        v = v * 10 + (c - '0');
    }
    return Ok(v);
}

/** @brief An input range that yields Results and fails the test if read past `stop`. */
class Generator : public std::ranges::view_interface<Generator> {
public:
    struct Iterator {
        using value_type = R;
        using difference_type = std::ptrdiff_t;
        const std::vector<R>* items;
        std::size_t index;
        std::size_t stop;
        R operator*() const {
            EXPECT_LE(index, stop) << "read past the first error";
            return (*items)[index];
        }
        Iterator& operator++() {
            ++index;
            return *this;
        }
        void operator++(int) { ++index; }
        bool operator==(std::default_sentinel_t) const { return index == items->size(); }
    };
    Generator(const std::vector<R>& items, std::size_t stop) : items_(&items), stop_(stop) {}
    Iterator begin() const { return {items_, 0, stop_}; }
    std::default_sentinel_t end() const { return {}; }

private:
    const std::vector<R>* items_;
    std::size_t stop_;
};

} // namespace

static_assert(std::ranges::input_range<Generator>);

TEST(Collect, AllOk) {
    std::vector<std::string> fields = {"1", "2", "3"};
    auto nums = result::collect<std::vector<int>>(fields | std::views::transform(parse));
    static_assert(std::is_same_v<decltype(nums), Result<std::vector<int>, std::string>>);
    EXPECT_EQ(nums, Ok(std::vector<int>{1, 2, 3}));
}

TEST(Collect, FirstErrorWins) {
    std::vector<std::string> fields = {"1", "x", "y"};
    EXPECT_EQ(result::collect<std::vector<int>>(fields | std::views::transform(parse)),
              Err(std::string("not a number: x")));
}

TEST(Collect, Empty) {
    std::vector<R> none;
    EXPECT_EQ(result::collect<std::vector<int>>(none), Ok(std::vector<int>{}));
}

TEST(Collect, StopsReadingAtTheFirstError) {
    std::vector<R> items = {Ok(1), Err(std::string("e")), Ok(3)};
    EXPECT_EQ(result::collect<std::vector<int>>(Generator(items, 1)), Err(std::string("e")));
}

TEST(Collect, OtherContainers) {
    std::vector<R> items = {Ok(3), Ok(1), Ok(3)};
    EXPECT_EQ(result::collect<std::set<int>>(items), Ok(std::set<int>{1, 3}));
    EXPECT_EQ(result::collect<std::deque<int>>(items), Ok(std::deque<int>{3, 1, 3}));

    std::vector<Result<char, int>> chars = {Ok('h'), Ok('i')};
    EXPECT_EQ(result::collect<std::string>(chars), Ok(std::string("hi")));

    std::vector<Result<std::pair<const std::string, int>, int>> pairs = {Ok(std::pair<const std::string, int>("a", 1))};
    auto m = result::collect<std::map<std::string, int>>(pairs);
    EXPECT_EQ(m.unwrap().at("a"), 1);
}

TEST(Collect, MovesFromRvalueRanges) {
    std::vector<Result<MoveOnly, int>> items;
    items.emplace_back(Ok(MoveOnly(1)));
    items.emplace_back(Ok(MoveOnly(2)));
    auto all = result::collect<std::vector<MoveOnly>>(
        items | std::views::transform([](Result<MoveOnly, int>& r) { return std::move(r); }));
    EXPECT_EQ(all.unwrap().size(), 2U);
}

TEST(Collect, VoidResults) {
    std::vector<Result<void, int>> steps = {Ok(), Ok()};
    EXPECT_EQ(result::collect<void>(steps), Ok());
    steps.emplace_back(Err(4));
    EXPECT_EQ(result::collect<void>(steps), Err(4));
}

TEST(Collect, Adaptor) {
    std::vector<std::string> fields = {"4", "5"};
    auto nums = fields | std::views::transform(parse) | result::collect_to<std::vector>();
    static_assert(std::is_same_v<decltype(nums), Result<std::vector<int>, std::string>>);
    EXPECT_EQ(nums, Ok(std::vector<int>{4, 5}));
}

TEST(Sum, AddsOrStops) {
    std::vector<R> ok = {Ok(1), Ok(2), Ok(3)};
    EXPECT_EQ(result::sum(ok), Ok(6));
    std::vector<R> bad = {Err(std::string("error!")), Ok(1)};
    EXPECT_EQ(result::sum(bad), Err(std::string("error!")));
    std::vector<R> none;
    EXPECT_EQ(result::sum(none), Ok(0));
    EXPECT_EQ(result::sum<long>(ok), Ok(6L));
}

TEST(Product, MultipliesOrStops) {
    std::vector<R> ok = {Ok(1), Ok(2), Ok(21)};
    EXPECT_EQ(result::product(ok), Ok(42));
    std::vector<R> none;
    EXPECT_EQ(result::product(none), Ok(1));
    std::vector<Result<double, int>> d = {Ok(0.5), Err(3)};
    EXPECT_EQ(result::product(d), Err(3));
}

TEST(Partition, KeepsBoth) {
    std::vector<std::string> fields = {"1", "x", "3", "y"};
    auto [values, errors] = result::partition(fields | std::views::transform(parse));
    EXPECT_EQ(values, (std::vector<int>{1, 3}));
    EXPECT_EQ(errors, (std::vector<std::string>{"not a number: x", "not a number: y"}));
}
