// Diagnosed: a Result with warnings; Warnings and absorb; co_await; collect_diagnosed and
// collect_all; deny_warnings, report and formatting.

#include <gtest/gtest.h>

#include <format>
#include <memory>
#include <ranges>
#include <sstream>
#include <string>
#include <vector>

#include <result/diagnosed.hpp>
#include <result/error.hpp>

using result::Diagnosed;
using result::Err;
using result::Error;
using result::Ok;
using result::Result;
using result::Warnings;

namespace {

using D = Diagnosed<int, std::string>;

D with_warnings(int value, std::vector<std::string> warnings) { return D(Result<int, std::string>(Ok(value)), std::move(warnings)); }

D failed_with_warnings(std::string error, std::vector<std::string> warnings) {
    return D(Result<int, std::string>(Err(std::move(error))), std::move(warnings));
}

std::vector<std::string> list(const auto& d) { return {d.warnings().begin(), d.warnings().end()}; }

} // namespace

// --- construction and warnings --------------------------------------------------------------------

TEST(Diagnosed, FromOkAndErrWithoutWarnings) {
    D ok = Ok(3);
    D err = Err(std::string("boom"));
    EXPECT_TRUE(ok.has_value());
    EXPECT_EQ(ok.value(), 3);
    EXPECT_FALSE(ok.has_warnings());
    EXPECT_FALSE(err.has_value());
    EXPECT_EQ(err.error(), "boom");
    EXPECT_EQ(err.warning_count(), 0U);

    D from_result = Result<int, std::string>(Ok(4));
    EXPECT_EQ(*from_result, 4);
}

TEST(Diagnosed, WarnKeepsOrderInBothStates) {
    D ok = Ok(1);
    ok.warn(std::string("first")).warn("second");
    EXPECT_EQ(list(ok), (std::vector<std::string>{"first", "second"}));

    D err = Err(std::string("e"));
    err.warn("only");
    EXPECT_EQ(list(err), (std::vector<std::string>{"only"}));
    EXPECT_EQ(err.error(), "e");

    std::vector<std::string> more{"a", "b"};
    ok.warn_all(more);
    EXPECT_EQ(ok.warning_count(), 4U);
}

TEST(Diagnosed, FormattedWarnings) {
    Diagnosed<int, Error> d = Ok(1);
    d.warn("unknown key `{}`", "colour");
    ASSERT_EQ(d.warnings().size(), 1U);
    EXPECT_EQ(d.warnings()[0].message(), "unknown key `colour`");
    EXPECT_STREQ(d.warnings()[0].location().file_name(), __FILE__);

    D s = Ok(1);
    s.warn("{} and {}", 1, 2);
    EXPECT_EQ(list(s), (std::vector<std::string>{"1 and 2"}));
}

TEST(Diagnosed, TakeAndTruncate) {
    D d = with_warnings(1, {"a", "b", "c", "d"});
    d.truncate_warnings(2);
    EXPECT_EQ(list(d), (std::vector<std::string>{"a", "b"}));
    EXPECT_EQ(d.warning_count(), 4U);
    EXPECT_EQ(d.dropped_warnings(), 2U);
    EXPECT_EQ(std::format("{}", d), "Ok(1) [4 warnings]");
    EXPECT_EQ(std::format("{:#}", d), "Ok(1)\nwarning: a\nwarning: b\n(2 warnings more)");

    std::vector<std::string> taken = d.take_warnings();
    EXPECT_EQ(taken.size(), 2U);
    EXPECT_FALSE(d.has_warnings());
}

// --- taking it apart ------------------------------------------------------------------------------

TEST(Diagnosed, IntoResultSplitAndReport) {
    EXPECT_EQ(with_warnings(1, {"w"}).into_result(), Ok(1));

    auto [r, ws] = with_warnings(2, {"x", "y"}).split();
    EXPECT_EQ(r, Ok(2));
    EXPECT_EQ(ws, (std::vector<std::string>{"x", "y"}));

    std::vector<std::string> seen;
    Result<int, std::string> reported = failed_with_warnings("e", {"p", "q"}).report([&](std::string w) { seen.push_back(std::move(w)); });
    EXPECT_EQ(reported, Err(std::string("e")));
    EXPECT_EQ(seen, (std::vector<std::string>{"p", "q"}));

    const D kept = with_warnings(3, {"k"});
    seen.clear();
    EXPECT_EQ(kept.report([&](const std::string& w) { seen.push_back(w); }), Ok(3));
    EXPECT_EQ(seen.size(), 1U);
    EXPECT_EQ(kept.warning_count(), 1U);
}

TEST(Diagnosed, DenyWarnings) {
    using DE = Diagnosed<int, Error>;
    DE none = Ok(1);
    EXPECT_EQ(std::move(none).deny_warnings(), Ok(1));

    DE one = Ok(1);
    one.warn("only one");
    Result<int, Error> r1 = std::move(one).deny_warnings();
    ASSERT_TRUE(r1.is_err());
    EXPECT_EQ(r1.error().message(), "only one");

    DE several = Ok(1);
    several.warn("first");
    several.warn("second");
    Result<int, Error> r2 = std::move(several).deny_warnings();
    ASSERT_TRUE(r2.is_err());
    EXPECT_EQ(r2.error().to_string(), "first\nsecond");

    DE failed = Err(result::fail("broken").value);
    failed.warn("ignored");
    EXPECT_EQ(std::move(failed).deny_warnings().error().to_string(), "broken");

    Result<int, std::string> joined = with_warnings(1, {"a", "b"}).deny_warnings([](std::vector<std::string> ws) {
        return ws[0] + "+" + ws[1];
    });
    EXPECT_EQ(joined, Err(std::string("a+b")));

    EXPECT_EQ(with_warnings(1, {"single"}).deny_warnings(), Err(std::string("single")));
}

// --- combinators ----------------------------------------------------------------------------------

TEST(Diagnosed, TransformKeepsWarnings) {
    auto d = with_warnings(2, {"w"}).transform([](int x) { return x * 10; });
    static_assert(std::is_same_v<decltype(d), Diagnosed<int, std::string>>);
    EXPECT_EQ(d.value(), 20);
    EXPECT_EQ(list(d), (std::vector<std::string>{"w"}));

    auto e = failed_with_warnings("e", {"w"}).transform_error([](const std::string& s) { return s.size(); });
    static_assert(std::is_same_v<decltype(e), Diagnosed<int, std::size_t, std::string>>);
    EXPECT_EQ(e.error(), 1U);
    EXPECT_EQ(e.warning_count(), 1U);

    const D c = with_warnings(1, {"c"});
    EXPECT_EQ(c.map([](int x) { return x + 1; }).value(), 2);
    EXPECT_EQ(c.warning_count(), 1U);
}

TEST(Diagnosed, AndThenWithResultAndDiagnosed) {
    auto plain = with_warnings(1, {"a"}).and_then([](int x) { return Result<int, std::string>(Ok(x + 1)); });
    EXPECT_EQ(plain.value(), 2);
    EXPECT_EQ(list(plain), (std::vector<std::string>{"a"}));

    auto chained = with_warnings(1, {"a"}).and_then([](int x) { return with_warnings(x + 1, {"b", "c"}); });
    EXPECT_EQ(chained.value(), 2);
    EXPECT_EQ(list(chained), (std::vector<std::string>{"a", "b", "c"}));

    auto failing = with_warnings(1, {"a"}).and_then([](int) { return failed_with_warnings("bad", {"b"}); });
    EXPECT_EQ(failing.error(), "bad");
    EXPECT_EQ(list(failing), (std::vector<std::string>{"a", "b"}));

    bool called = false;
    auto skipped = failed_with_warnings("first", {"a"}).and_then([&](int x) {
        called = true;
        return with_warnings(x, {"never"});
    });
    EXPECT_FALSE(called);
    EXPECT_EQ(skipped.error(), "first");
    EXPECT_EQ(list(skipped), (std::vector<std::string>{"a"}));

    const D source = with_warnings(5, {"s"});
    auto from_lvalue = source.and_then([](const int& x) { return with_warnings(x, {"t"}); });
    EXPECT_EQ(list(from_lvalue), (std::vector<std::string>{"s", "t"}));
    EXPECT_EQ(list(source), (std::vector<std::string>{"s"}));

    Diagnosed<void, std::string> unit = Ok();
    auto after_void = std::move(unit).and_then([] { return with_warnings(7, {"v"}); });
    EXPECT_EQ(after_void.value(), 7);
}

TEST(Diagnosed, OrElseKeepsTheFailedAttemptsWarnings) {
    auto recovered = failed_with_warnings("e", {"tried"}).or_else([](const std::string&) { return with_warnings(9, {"fallback"}); });
    EXPECT_EQ(recovered.value(), 9);
    EXPECT_EQ(list(recovered), (std::vector<std::string>{"tried", "fallback"}));

    D cleared = failed_with_warnings("e", {"tried"});
    static_cast<void>(cleared.take_warnings());
    auto clean = std::move(cleared).or_else([](std::string) { return Result<int, std::string>(Ok(1)); });
    EXPECT_FALSE(clean.has_warnings());

    auto untouched = with_warnings(1, {"w"}).or_else([](std::string e) { return Result<int, int>(Err(static_cast<int>(e.size()))); });
    static_assert(std::is_same_v<decltype(untouched), Diagnosed<int, int, std::string>>);
    EXPECT_EQ(untouched.value(), 1);
    EXPECT_EQ(untouched.warning_count(), 1U);
}

TEST(Diagnosed, MapAndInspectWarnings) {
    auto sized = with_warnings(1, {"ab", "cde"}).map_warnings([](const std::string& w) { return w.size(); });
    static_assert(std::is_same_v<decltype(sized), Diagnosed<int, std::string, std::size_t>>);
    EXPECT_EQ(sized.warnings()[1], 3U);

    int seen = 0;
    auto d = with_warnings(1, {"x", "y"}).inspect_warnings([&](const std::string&) { ++seen; }).inspect([&](int v) { seen += v * 10; });
    EXPECT_EQ(seen, 12);
    EXPECT_EQ(d.warning_count(), 2U);
}

// --- Warnings and absorb with the macros ----------------------------------------------------------

namespace {

D parse_part(int x) {
    if (x < 0) {
        return failed_with_warnings("negative", {"part " + std::to_string(x) + " looked odd"});
    }
    return with_warnings(x, {"part " + std::to_string(x)});
}

Result<int, std::string> plain(int x) {
    if (x == 0) {
        return Err(std::string("zero"));
    }
    return Ok(x);
}

D sum_parts(int a, int b) {
    Warnings<std::string> warnings;
    warnings.warn("starting");
    RESULT_TRY_ASSIGN(int x, warnings.absorb(parse_part(a)));
    RESULT_TRY_ASSIGN(int y, warnings.absorb(parse_part(b)));
    RESULT_TRY_ASSIGN(int z, warnings.absorb(plain(x + y)));
    if (z > 100) {
        warnings.warn("large: {}", z);
    }
    return std::move(warnings).with_value(z);
}

} // namespace

TEST(Diagnosed, AbsorbOnSuccessKeepsEveryWarning) {
    D d = sum_parts(1, 2);
    EXPECT_EQ(d.value(), 3);
    EXPECT_EQ(list(d), (std::vector<std::string>{"starting", "part 1", "part 2"}));

    D big = sum_parts(60, 50);
    EXPECT_EQ(list(big).back(), "large: 110");
}

TEST(Diagnosed, AbsorbOnFailureReturnsEveryWarning) {
    D d = sum_parts(1, -2);
    EXPECT_EQ(d.error(), "negative");
    EXPECT_EQ(list(d), (std::vector<std::string>{"starting", "part 1", "part -2 looked odd"}));

    D zero = sum_parts(0, 0);
    EXPECT_EQ(zero.error(), "zero");
    EXPECT_EQ(list(zero), (std::vector<std::string>{"starting", "part 0", "part 0"}));
}

TEST(Diagnosed, WarningsWithErrorAndResult) {
    Warnings<std::string> w;
    w.warn("before");
    D failed = std::move(w).with_error(std::string("e"));
    EXPECT_EQ(failed.error(), "e");
    EXPECT_EQ(list(failed), (std::vector<std::string>{"before"}));

    Warnings<std::string> w2;
    w2.warn("mine");
    auto combined = std::move(w2).with_result(with_warnings(1, {"theirs"}));
    EXPECT_EQ(list(combined), (std::vector<std::string>{"mine", "theirs"}));

    Warnings<std::string> w3;
    Diagnosed<void, std::string> unit = std::move(w3).with_value();
    EXPECT_TRUE(unit.has_value());

    Warnings<std::string> w4;
    auto absorbed = w4.absorb(failed_with_warnings("x", {"y"}));
    EXPECT_FALSE(absorbed.has_value());
    D back = std::move(absorbed).into_diagnosed();
    EXPECT_EQ(list(back), (std::vector<std::string>{"y"}));
    EXPECT_FALSE(w4.has_warnings());
}

// --- co_await -------------------------------------------------------------------------------------

namespace {

D co_sum(int a, int b) {
    co_await result::warning("starting");
    int x = co_await parse_part(a);
    int y = co_await parse_part(b);
    int z = co_await plain(x + y);
    co_return z;
}

Diagnosed<std::vector<int>, std::string> co_all(std::vector<int> parts) {
    std::vector<int> out;
    for (int p : parts) {
        out.push_back(co_await parse_part(p));
    }
    co_return out;
}

D co_returns_diagnosed() {
    co_await result::warning("outer");
    co_return with_warnings(4, {"inner"});
}

} // namespace

TEST(Diagnosed, CoAwaitCollectsWarnings) {
    D d = co_sum(1, 2);
    EXPECT_EQ(d.value(), 3);
    EXPECT_EQ(list(d), (std::vector<std::string>{"starting", "part 1", "part 2"}));

    auto all = co_all({1, 2, 3});
    EXPECT_EQ(all.value(), (std::vector<int>{1, 2, 3}));
    EXPECT_EQ(all.warning_count(), 3U);

    EXPECT_EQ(list(co_returns_diagnosed()), (std::vector<std::string>{"outer", "inner"}));
}

TEST(Diagnosed, CoAwaitEarlyReturnKeepsEarlierWarnings) {
    D d = co_sum(1, -5);
    EXPECT_EQ(d.error(), "negative");
    EXPECT_EQ(list(d), (std::vector<std::string>{"starting", "part 1", "part -5 looked odd"}));

    D zero = co_sum(0, 0);
    EXPECT_EQ(zero.error(), "zero");
    EXPECT_EQ(zero.warning_count(), 3U);
}

// --- ranges ---------------------------------------------------------------------------------------

TEST(Diagnosed, CollectDiagnosedStopsAtTheFirstError) {
    std::vector<D> good{with_warnings(1, {"a"}), with_warnings(2, {}), with_warnings(3, {"c"})};
    auto all = result::collect_diagnosed<std::vector<int>>(good);
    EXPECT_EQ(all.value(), (std::vector<int>{1, 2, 3}));
    EXPECT_EQ(list(all), (std::vector<std::string>{"a", "c"}));

    std::vector<D> bad{with_warnings(1, {"a"}), failed_with_warnings("e", {"b"}), with_warnings(3, {"never"})};
    auto stopped = result::collect_diagnosed<std::vector<int>>(std::move(bad));
    EXPECT_EQ(stopped.error(), "e");
    EXPECT_EQ(list(stopped), (std::vector<std::string>{"a", "b"}));

    auto checked = result::collect_diagnosed<void>(std::vector<D>{with_warnings(1, {"x"})});
    EXPECT_TRUE(checked.has_value());
    EXPECT_EQ(checked.warning_count(), 1U);
}

TEST(Diagnosed, CollectAllKeepsEveryErrorAndWarning) {
    std::vector<D> mixed{with_warnings(1, {"a"}), failed_with_warnings("e1", {"b"}), with_warnings(3, {"c"}),
                         failed_with_warnings("e2", {})};
    auto all = result::collect_all<std::vector<int>>(mixed);
    EXPECT_EQ(all.error(), (std::vector<std::string>{"e1", "e2"}));
    EXPECT_EQ(list(all), (std::vector<std::string>{"a", "b", "c"}));

    auto fine = result::collect_all<std::vector<int>>(mixed | std::views::take(1));
    EXPECT_EQ(fine.value(), (std::vector<int>{1}));

    auto limited = result::collect_all<std::vector<int>>(mixed, 1);
    EXPECT_EQ(limited.error().size(), 1U);
    EXPECT_EQ(list(limited), (std::vector<std::string>{"a", "b"}));
}

// --- formatting -----------------------------------------------------------------------------------

TEST(Diagnosed, Formatting) {
    EXPECT_EQ(std::format("{}", D(Ok(3))), "Ok(3)");
    EXPECT_EQ(std::format("{}", with_warnings(3, {"w"})), "Ok(3) [1 warning]");
    EXPECT_EQ(std::format("{}", failed_with_warnings("boom", {"a", "b"})), "Err(\"boom\") [2 warnings]");
    EXPECT_EQ(std::format("{:#}", failed_with_warnings("boom", {"a", "b"})), "Err(\"boom\")\nwarning: a\nwarning: b");

    Diagnosed<int, Error> e = Ok(1);
    e.warn("unknown key `x`");
    EXPECT_EQ(std::format("{:#}", e), "Ok(1)\nwarning: unknown key `x`");

    std::ostringstream os;
    os << with_warnings(1, {"w"});
    EXPECT_EQ(os.str(), "Ok(1) [1 warning]");

    Diagnosed<int, std::wstring, std::wstring> wide = Ok(1);
    EXPECT_EQ(std::format(L"{}", wide), L"Ok(1)");
    wide.warn(std::wstring(L"wide"));
    EXPECT_EQ(std::format(L"{}", wide), L"Ok(1) [1 warning]");
    EXPECT_EQ(std::format(L"{:#}", wide), L"Ok(1)\nwarning: wide");
}

// --- move-only warnings and costs -----------------------------------------------------------------

TEST(Diagnosed, MoveOnlyWarningsMoveThroughChains) {
    using M = Diagnosed<int, std::string, std::unique_ptr<int>>;
    M d = Ok(1);
    d.warn(std::make_unique<int>(7));
    auto out = std::move(d)
                   .transform([](int x) { return x + 1; })
                   .and_then([](int x) {
                       M next = Ok(x);
                       next.warn(std::make_unique<int>(8));
                       return next;
                   })
                   .transform_error([](std::string s) { return s; });
    ASSERT_EQ(out.warnings().size(), 2U);
    EXPECT_EQ(*out.warnings()[0], 7);
    EXPECT_EQ(*out.warnings()[1], 8);

    Warnings<std::unique_ptr<int>> w;
    w.warn(std::make_unique<int>(1));
    auto absorbed = w.absorb(std::move(out));
    EXPECT_TRUE(absorbed.has_value());
    EXPECT_EQ(w.warning_count(), 3U);
}

TEST(Diagnosed, NoWarningsAllocateNothing) {
    D d = Ok(1);
    EXPECT_EQ(d.warnings().data(), nullptr);
    auto chained = std::move(d).transform([](int x) { return x; }).and_then([](int x) { return Result<int, std::string>(Ok(x)); });
    EXPECT_EQ(chained.warnings().data(), nullptr);
}
