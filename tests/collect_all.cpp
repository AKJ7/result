// Collecting every error: collect_all, collect_all_to and zip_all.

#include <gtest/gtest.h>

#include <list>
#include <ranges>
#include <string>
#include <tuple>
#include <vector>

#include "support/types.hpp"

using namespace test;

namespace {

Result<int, std::string> parse(const std::string& s) {
    if (s.empty() || s.find_first_not_of("0123456789") != std::string::npos) {
        return Err("not a number: " + s);
    }
    return Ok(std::stoi(s));
}

using Errors = std::vector<std::string>;

} // namespace

TEST(CollectAll, AllOk) {
    const std::vector<std::string> in{"1", "2", "3"};
    auto r = result::collect_all<std::vector<int>>(in | std::views::transform(parse));
    static_assert(std::is_same_v<decltype(r), Result<std::vector<int>, Errors>>);
    EXPECT_EQ(r, Ok(std::vector<int>{1, 2, 3}));
}

TEST(CollectAll, EveryErrorInOrder) {
    const std::vector<std::string> in{"1", "x", "2", "y", "z"};
    auto r = result::collect_all<std::vector<int>>(in | std::views::transform(parse));
    EXPECT_EQ(r, Err(Errors{"not a number: x", "not a number: y", "not a number: z"}));
}

TEST(CollectAll, Empty) {
    const std::vector<std::string> in;
    EXPECT_EQ(result::collect_all<std::vector<int>>(in | std::views::transform(parse)), Ok(std::vector<int>{}));
}

TEST(CollectAll, ReadsEverything) {
    int calls = 0;
    const std::vector<std::string> in{"x", "1", "y"};
    auto counted = in | std::views::transform([&](const std::string& s) {
                       ++calls;
                       return parse(s);
                   });
    (void)result::collect_all<std::vector<int>>(counted);
    EXPECT_EQ(calls, 3);
}

TEST(CollectAll, MaxErrors) {
    int calls = 0;
    const std::vector<std::string> in{"a", "1", "b", "c", "d"};
    auto counted = in | std::views::transform([&](const std::string& s) {
                       ++calls;
                       return parse(s);
                   });
    EXPECT_EQ(result::collect_all<std::vector<int>>(counted, 2), Err(Errors{"not a number: a", "not a number: b"}));
    EXPECT_EQ(calls, 3); // stopped at the second error
}

TEST(CollectAll, VoidValues) {
    std::vector<Result<void, int>> in;
    in.emplace_back(Ok());
    in.emplace_back(Err(1));
    in.emplace_back(Err(2));
    EXPECT_EQ(result::collect_all<void>(in), Err(std::vector<int>{1, 2}));
    in.clear();
    in.emplace_back(Ok());
    EXPECT_TRUE(result::collect_all<void>(in).is_ok());
}

TEST(CollectAll, OtherErrorContainer) {
    const std::vector<std::string> in{"x", "y"};
    auto r = result::collect_all<std::vector<int>, std::list<std::string>>(in | std::views::transform(parse));
    EXPECT_EQ(r, Err(std::list<std::string>{"not a number: x", "not a number: y"}));
}

TEST(CollectAll, MovesOutOfRvalues) {
    std::vector<Result<MoveOnly, MoveOnly>> in;
    in.emplace_back(Ok(MoveOnly(1)));
    in.emplace_back(Err(MoveOnly(2)));
    auto r = result::collect_all<std::vector<MoveOnly>>(in | std::views::transform([](auto& x) { return std::move(x); }));
    ASSERT_TRUE(r.is_err());
    EXPECT_EQ(r.unwrap_err().at(0).value(), 2);
}

TEST(CollectAll, Adaptor) {
    const std::vector<std::string> in{"4", "5"};
    auto ok = in | std::views::transform(parse) | result::collect_all_to<std::vector>();
    EXPECT_EQ(ok, Ok(std::vector<int>{4, 5}));
    const std::vector<std::string> bad{"a", "b", "c"};
    auto err = bad | std::views::transform(parse) | result::collect_all_to<std::vector>(1);
    EXPECT_EQ(err, Err(Errors{"not a number: a"}));
}

TEST(ZipAll, AllOk) {
    auto r = result::zip_all(parse("1"), Result<void, std::string>(Ok()), parse("2"));
    static_assert(std::is_same_v<decltype(r), Result<std::tuple<int, int>, Errors>>);
    EXPECT_EQ(r, Ok(std::tuple<int, int>(1, 2)));
}

TEST(ZipAll, EveryError) {
    EXPECT_EQ(result::zip_all(parse("a"), parse("1"), parse("b")), Err(Errors{"not a number: a", "not a number: b"}));
    EXPECT_EQ(result::zip_all(parse("1"), parse("b")), Err(Errors{"not a number: b"}));
}
