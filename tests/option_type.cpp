// result::Option: Rust's Option, its std::optional interop, collecting, ? and co_await.

#include <gtest/gtest.h>

#include <algorithm>
#include <format>
#include <functional>
#include <optional>
#include <ranges>
#include <sstream>
#include <string>
#include <type_traits>
#include <unordered_set>
#include <utility>
#include <vector>

#include <result/coro.hpp>
#include <result/option.hpp>

#include "support/types.hpp"

using namespace test;
using result::None;
using result::Option;
using result::Some;

namespace {

Option<int> parse_int(std::string_view s) {
    if (s.empty() || s.find_first_not_of("0123456789") != std::string_view::npos) {
        return None;
    }
    return std::stoi(std::string(s));
}

constexpr Option<int> half(int x) { return x % 2 == 0 ? Some(x / 2) : Option<int>(None); }

} // namespace

// --- construction and querying --------------------------------------------------------------------

TEST(OptionType, Construction) {
    Option<int> none;
    EXPECT_TRUE(none.is_none());
    Option<int> also_none = None;
    EXPECT_FALSE(also_none.has_value());
    Option<int> some = Some(3);
    EXPECT_TRUE(some.is_some());
    EXPECT_TRUE(static_cast<bool>(some));
    Option<int> from_value = 4;
    EXPECT_EQ(from_value, Some(4));
    Option<std::string> in_place(std::in_place, 3U, 'x');
    EXPECT_EQ(in_place, Some(std::string("xxx")));
    Option<long> converted = Some(5);
    EXPECT_EQ(converted, Some(5L));
}

TEST(OptionType, TriviallyCopyable) {
    static_assert(std::is_trivially_copyable_v<Option<int>>);
    static_assert(std::is_trivially_copyable_v<Option<int&>>);
    static_assert(!std::is_trivially_copyable_v<Option<std::string>>);
    static_assert(sizeof(Option<int&>) == sizeof(void*)); // the null pointer is None
}

TEST(OptionType, Constexpr) {
    constexpr Option<int> a = Some(2);
    static_assert(a.map([](int x) { return x * 3; }).unwrap() == 6);
    static_assert(Option<int>().unwrap_or(7) == 7);
    static_assert(Some(4).and_then(half).and_then(half) == Some(1));
    static_assert(Some(1) < Some(2));
    static_assert(Option<int>() < Some(0));
}

TEST(OptionType, IsSomeAndIsNoneOr) {
    EXPECT_TRUE(Some(2).is_some_and([](int x) { return x > 1; }));
    EXPECT_FALSE(Option<int>().is_some_and([](int) { return true; }));
    EXPECT_TRUE(Option<int>().is_none_or([](int) { return false; }));
    EXPECT_FALSE(Some(0).is_none_or([](int x) { return x > 1; }));
}

TEST(OptionType, MoveOnly) {
    Option<MoveOnly> a = Some(MoveOnly(3));
    Option<MoveOnly> b = std::move(a);
    EXPECT_EQ(b.as_ref().unwrap().value(), 3);
    MoveOnly v = std::move(b).unwrap();
    EXPECT_EQ(v.value(), 3);
}

TEST(OptionType, CopiesAndMoves) {
    Counts counts;
    {
        Option<Counted> a = Some(Counted(counts, 1));
        Option<Counted> b = a;
        Option<Counted> c = std::move(a);
        b = c;
        c = None;
        EXPECT_EQ(counts.live, 2);
    }
    EXPECT_EQ(counts.live, 0);
}

// --- references -----------------------------------------------------------------------------------

TEST(OptionType, References) {
    int x = 1;
    int y = 2;
    Option<int&> r = Some(std::ref(x));
    *r = 10;
    EXPECT_EQ(x, 10);
    r = y; // rebinds, as in Rust
    *r = 20;
    EXPECT_EQ(x, 10);
    EXPECT_EQ(y, 20);
    Option<const int&> c = r;
    EXPECT_EQ(c.copied(), Some(20));
    EXPECT_EQ(c.cloned(), Some(20));
    static_assert(!std::is_constructible_v<Option<int&>, int>);
    static_assert(!std::is_constructible_v<Option<const int&>, Option<int>>);
}

TEST(OptionType, AsRefAsMutAsDeref) {
    Option<std::string> s = Some(std::string("hello"));
    Option<const std::string&> r = s.as_ref();
    EXPECT_EQ(r.unwrap(), "hello");
    s.as_mut().unwrap() += "!";
    EXPECT_EQ(s.unwrap(), "hello!");
    Option<std::string_view> v = s.as_deref();
    EXPECT_EQ(v, Some(std::string_view("hello!")));
    Option<std::vector<int>> vec = Some(std::vector<int>{1, 2});
    vec.as_deref_mut().unwrap()[0] = 5;
    EXPECT_EQ(vec.unwrap()[0], 5);
}

// --- extracting -----------------------------------------------------------------------------------

TEST(OptionType, Unwrap) {
    EXPECT_EQ(Some(3).unwrap(), 3);
    EXPECT_EQ(Some(3).expect("there"), 3);
    EXPECT_EQ(Some(3).value(), 3);
    EXPECT_EQ(*Some(3), 3);
    Option<std::string> s = Some(std::string("abc"));
    EXPECT_EQ(s->size(), 3U);
    static_assert(std::is_same_v<decltype(s.unwrap()), std::string&>);
    static_assert(std::is_same_v<decltype(std::move(s).unwrap()), std::string>);
}

TEST(OptionType, Panics) {
    Option<int> none;
    try {
        (void)none.unwrap();
        ADD_FAILURE();
    } catch (const result::BadResultAccess& e) {
        EXPECT_EQ(e.message(), "called `Option::unwrap()` on a `None` value");
    }
    try {
        (void)none.expect("the port was set");
        ADD_FAILURE();
    } catch (const result::BadResultAccess& e) {
        EXPECT_EQ(e.message(), "the port was set");
    }
}

TEST(OptionType, Fallbacks) {
    EXPECT_EQ(Option<int>().unwrap_or(5), 5);
    EXPECT_EQ(Some(1).unwrap_or(5), 1);
    EXPECT_EQ(Option<int>().value_or(6), 6);
    EXPECT_EQ(Option<int>().unwrap_or_else([] { return 7; }), 7);
    EXPECT_EQ(Option<std::string>().unwrap_or_default(), "");
    int calls = 0;
    EXPECT_EQ(Some(1).unwrap_or_else([&] { return ++calls; }), 1);
    EXPECT_EQ(calls, 0);
}

// --- transforming ---------------------------------------------------------------------------------

TEST(OptionType, Map) {
    EXPECT_EQ(Some(2).map([](int x) { return x + 1; }), Some(3));
    EXPECT_EQ(Option<int>().map([](int x) { return x + 1; }), None);
    EXPECT_EQ(Some(std::string("ab")).map(&std::string::size), Some(std::size_t{2}));
    auto unit = Some(1).map([](int) {});
    static_assert(std::is_same_v<decltype(unit), Option<result::Unit>>);
    EXPECT_TRUE(unit.is_some());
    EXPECT_EQ(Some(2).transform([](int x) { return x * 2; }), Some(4));
}

TEST(OptionType, MapOr) {
    EXPECT_EQ(Some(2).map_or(0, [](int x) { return x * 10; }), 20);
    EXPECT_EQ(Option<int>().map_or(0, [](int x) { return x * 10; }), 0);
    EXPECT_EQ(Option<int>().map_or_else([] { return -1; }, [](int x) { return x; }), -1);
    EXPECT_EQ(Some(3).map_or_default([](int x) { return std::to_string(x); }), "3");
    EXPECT_EQ(Option<int>().map_or_default([](int x) { return std::to_string(x); }), "");
}

TEST(OptionType, Inspect) {
    int seen = 0;
    EXPECT_EQ(Some(4).inspect([&](int x) { seen = x; }), Some(4));
    EXPECT_EQ(seen, 4);
}

TEST(OptionType, OkOr) {
    EXPECT_EQ(Some(1).ok_or(std::string("none")), Ok(1));
    EXPECT_EQ(Option<int>().ok_or(std::string("none")), Err(std::string("none")));
    EXPECT_EQ(Option<int>().ok_or_else([] { return 5; }), Err(5));
}

TEST(OptionType, Combinators) {
    EXPECT_EQ(Some(1).and_(Some(std::string("b"))), Some(std::string("b")));
    EXPECT_EQ(Option<int>().and_(Some(2)), None);
    EXPECT_EQ(Some(8).and_then(half).and_then(half), Some(2));
    EXPECT_EQ(Some(6).and_then(half).and_then(half), None);
    EXPECT_EQ(Some(4).filter([](int x) { return x > 3; }), Some(4));
    EXPECT_EQ(Some(2).filter([](int x) { return x > 3; }), None);
    EXPECT_EQ(Option<int>().or_(Some(9)), Some(9));
    EXPECT_EQ(Some(1).or_(Some(9)), Some(1));
    EXPECT_EQ(Option<int>().or_else([] { return Some(3); }), Some(3));
    EXPECT_EQ(Some(1).xor_(Option<int>()), Some(1));
    EXPECT_EQ(Option<int>().xor_(Some(2)), Some(2));
    EXPECT_EQ(Some(1).xor_(Some(2)), None);
    EXPECT_EQ(Option<int>().xor_(Option<int>()), None);
}

TEST(OptionType, Zip) {
    EXPECT_EQ(Some(1).zip(Some(std::string("a"))), (Some(std::pair<int, std::string>(1, "a"))));
    EXPECT_EQ(Some(1).zip(Option<int>()), None);
    EXPECT_EQ(Some(2).zip_with(Some(3), [](int a, int b) { return a * b; }), Some(6));
    auto [a, b] = Some(std::pair<int, char>(1, 'x')).unzip();
    EXPECT_EQ(a, Some(1));
    EXPECT_EQ(b, Some('x'));
    auto [c, d] = Option<std::pair<int, char>>().unzip();
    EXPECT_EQ(c, None);
    EXPECT_EQ(d, None);
}

TEST(OptionType, TransposeAndFlatten) {
    Option<Result<int, std::string>> a = Some(Result<int, std::string>(Ok(1)));
    EXPECT_EQ(a.transpose(), Ok(Some(1)));
    Option<Result<int, std::string>> b = Some(Result<int, std::string>(Err(std::string("e"))));
    EXPECT_EQ(b.transpose(), Err(std::string("e")));
    EXPECT_EQ((Option<Result<int, std::string>>().transpose()), Ok(Option<int>()));
    EXPECT_EQ(Some(Some(3)).flatten(), Some(3));
    EXPECT_EQ(Some(Option<int>()).flatten(), None);
}

// --- changing in place ----------------------------------------------------------------------------

TEST(OptionType, InPlace) {
    Option<int> o;
    EXPECT_EQ(o.get_or_insert(3), 3);
    EXPECT_EQ(o.get_or_insert(4), 3);
    o.insert(5);
    EXPECT_EQ(o, Some(5));
    EXPECT_EQ(o.take(), Some(5));
    EXPECT_EQ(o, None);
    EXPECT_EQ(o.get_or_insert_default(), 0);
    EXPECT_EQ(o.get_or_insert_with([] { return 9; }), 0);
    EXPECT_EQ(o.replace(8), Some(0));
    EXPECT_EQ(o, Some(8));
    EXPECT_EQ(o.take_if([](int& x) { return x < 5; }), None);
    EXPECT_EQ(o, Some(8));
    EXPECT_EQ(o.take_if([](int& x) { return x > 5; }), Some(8));
    EXPECT_EQ(o, None);
    o.emplace(2);
    o.reset();
    EXPECT_TRUE(o.is_none());
    Option<int> p = Some(1);
    swap(o, p);
    EXPECT_EQ(o, Some(1));
    EXPECT_EQ(p, None);
}

// --- iteration ------------------------------------------------------------------------------------

TEST(OptionType, Iteration) {
    Option<int> o = Some(2);
    int total = 0;
    for (int& v : o) {
        total += v;
    }
    EXPECT_EQ(total, 2);
    EXPECT_EQ(std::ranges::distance(Option<int>().into_iter()), 0);
    EXPECT_EQ(o.iter().size(), 1U);
    for (int& v : o.iter_mut()) {
        v = 7;
    }
    EXPECT_EQ(o, Some(7));
}

// --- comparison, hashing, formatting --------------------------------------------------------------

TEST(OptionType, Compare) {
    EXPECT_EQ(Some(1), Some(1));
    EXPECT_NE(Some(1), Some(2));
    EXPECT_NE(Some(1), None);
    EXPECT_EQ(Option<int>(), None);
    EXPECT_EQ(Some(1), 1);
    EXPECT_LT(Option<int>(), Some(-5));
    EXPECT_LT(Some(1), Some(2));
    EXPECT_GT(Some(1), None);
    std::vector<Option<int>> v{Some(3), None, Some(1)};
    std::ranges::sort(v);
    EXPECT_EQ(v, (std::vector<Option<int>>{None, Some(1), Some(3)}));
}

TEST(OptionType, Hash) {
    std::unordered_set<Option<int>> set{Some(1), None, Some(1)};
    EXPECT_EQ(set.size(), 2U);
    EXPECT_NE(std::hash<Option<int>>{}(Some(1)), std::hash<Option<int>>{}(None));
}

TEST(OptionType, Format) {
    EXPECT_EQ(std::format("{}", Some(3)), "Some(3)");
    EXPECT_EQ(std::format("{}", Option<int>()), "None");
    EXPECT_EQ(std::format("{}", Some(std::string("a\"b"))), "Some(\"a\\\"b\")");
    EXPECT_EQ(std::format("{:>3}", Some(7)), "Some(  7)");
    std::ostringstream os;
    os << Some(1.5) << ' ' << Option<int>();
    EXPECT_EQ(os.str(), "Some(1.5) None");
    EXPECT_EQ(std::format("{}", Result<Option<int>, int>(Ok(Some(2)))), "Ok(Some(2))");
}

// --- std::optional --------------------------------------------------------------------------------

TEST(OptionType, StdOptional) {
    std::optional<int> std_opt = Some(3);
    EXPECT_EQ(std_opt, 3);
    Option<int> back = std_opt;
    EXPECT_EQ(back, Some(3));
    Option<long> widened = std::optional<int>(4);
    EXPECT_EQ(widened, Some(4L));
    std::optional<int> empty = Option<int>();
    EXPECT_FALSE(empty.has_value());
    EXPECT_EQ(Some(3), std::optional<int>(3));
    EXPECT_EQ(std::optional<int>(3), Some(3));
    EXPECT_NE(Option<int>(), std::optional<int>(3));
    std::optional<int> reset = None; // None is std::nullopt
    EXPECT_FALSE(reset.has_value());
    // Result::ok() returns a std::optional, which converts.
    Option<int> from_ok = Result<int, int>(Ok(4)).ok();
    EXPECT_EQ(from_ok, Some(4));
    int x = 1;
    std::optional<std::reference_wrapper<int>> ref = Option<int&>(x);
    ref->get() = 2;
    EXPECT_EQ(x, 2);
}

TEST(OptionType, NestedAndBool) {
    Option<Option<int>> nested = Option<int>(); // Some(None), as std::optional does
    EXPECT_TRUE(nested.is_some());
    Option<bool> b = Some(false);
    EXPECT_EQ(b, Some(false));
    // Like std::optional<bool>: another Option converts value by value, not through operator bool.
    Option<bool> c(Some(0));
    EXPECT_EQ(c, Some(false));
    Option<bool> d(Option<int>{});
    EXPECT_EQ(d, None);
}

// --- collecting -----------------------------------------------------------------------------------

TEST(OptionType, Collect) {
    const std::vector<std::string> good{"1", "2", "3"};
    auto all = result::collect<std::vector<int>>(good | std::views::transform(parse_int));
    static_assert(std::is_same_v<decltype(all), Option<std::vector<int>>>);
    EXPECT_EQ(all, Some(std::vector<int>{1, 2, 3}));
    const std::vector<std::string> bad{"1", "x"};
    EXPECT_EQ(result::collect<std::vector<int>>(bad | std::views::transform(parse_int)), None);
    EXPECT_EQ(result::sum(good | std::views::transform(parse_int)), Some(6));
    EXPECT_EQ(result::product(good | std::views::transform(parse_int)), Some(6));
    EXPECT_EQ(result::sum(bad | std::views::transform(parse_int)), None);
}

// --- ? and co_await -------------------------------------------------------------------------------

namespace {

Option<int> quarter(int x) {
    RESULT_TRY_ASSIGN(int h, half(x));
    RESULT_TRY_ASSIGN(int q, half(h));
    return q;
}

Option<int> quarter_std(int x) {
    std::optional<int> h = half(x);
    RESULT_TRY_ASSIGN(int q, h); // a std::optional operand in an Option function
    return half(q);
}

Option<int> co_quarter(int x) {
    int h = co_await half(x);
    int q = co_await std::optional<int>(half(h));
    co_return q;
}

Result<int, std::string> co_mixed(Option<int> o) {
    int v = co_await std::move(o).ok_or(std::string("missing"));
    co_return v * 2;
}

} // namespace

TEST(OptionType, Try) {
    static_assert(result::detail::tryable<Option<int>>);
    EXPECT_EQ(quarter(12), Some(3));
    EXPECT_EQ(quarter(6), None);
    EXPECT_EQ(quarter_std(8), Some(2));
    EXPECT_EQ(quarter_std(3), None);
}

TEST(OptionType, CoAwait) {
    EXPECT_EQ(co_quarter(12), Some(3));
    EXPECT_EQ(co_quarter(6), None);
    EXPECT_EQ(co_quarter(5), None);
    EXPECT_EQ(co_mixed(Some(2)), Ok(4));
    EXPECT_EQ(co_mixed(None), Err(std::string("missing")));
}
