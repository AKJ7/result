// The C++ extras: match, zip, zip_with, std::expected spellings, contains, exit_code.

#include <gtest/gtest.h>

#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>

#include "support/types.hpp"

using namespace test;

using R = Result<int, std::string>;

TEST(Match, CallsOneSide) {
    auto describe = [](const R& r) {
        return r.match([](int v) { return "got " + std::to_string(v); },
                       [](const std::string& e) { return "failed: " + e; });
    };
    EXPECT_EQ(describe(Ok(3)), "got 3");
    EXPECT_EQ(describe(Err(std::string("x"))), "failed: x");
}

TEST(Match, CommonTypeVoidAndVoidValues) {
    auto n = R(Ok(2)).match([](int v) { return v * 1.5; }, [](const std::string&) { return 0; });
    static_assert(std::is_same_v<decltype(n), double>);
    EXPECT_EQ(n, 3.0);

    int seen = 0;
    R(Err(std::string("e"))).match([&](int) { seen = 1; }, [&](const std::string&) { seen = 2; });
    EXPECT_EQ(seen, 2);

    Result<void, int> u = Ok();
    EXPECT_EQ(u.match([] { return 1; }, [](int) { return 2; }), 1);
}

TEST(Match, MovesFromRvalues) {
    Counts counts;
    Result<Counted, int> r = Ok(Counted(counts, 5));
    const int copies = counts.copies;
    int v = std::move(r).match([](Counted c) { return c.value(); }, [](int) { return 0; });
    EXPECT_EQ(v, 5);
    EXPECT_EQ(counts.copies, copies);
}

TEST(Zip, AllOk) {
    auto z = result::zip(R(Ok(1)), Result<std::string, std::string>(Ok(std::string("a"))), Result<void, std::string>(Ok()));
    static_assert(std::is_same_v<decltype(z), Result<std::tuple<int, std::string>, std::string>>);
    auto [n, s] = std::move(z).unwrap();
    EXPECT_EQ(n, 1);
    EXPECT_EQ(s, "a");
}

TEST(Zip, FirstErrorInArgumentOrder) {
    R a = Ok(1);
    R b = Err(std::string("b"));
    R c = Err(std::string("c"));
    EXPECT_EQ(result::zip(a, b, c), Err(std::string("b")));
    EXPECT_EQ(result::zip(c, b), Err(std::string("c")));
    EXPECT_EQ(result::zip(a), Ok(std::tuple<int>(1)));
}

TEST(Zip, With) {
    auto add = [](int x, int y) { return x + y; };
    EXPECT_EQ(result::zip_with(add, R(Ok(2)), R(Ok(3))), Ok(5));
    EXPECT_EQ(result::zip_with(add, R(Ok(2)), R(Err(std::string("no")))), Err(std::string("no")));
}

TEST(ExpectedSpellings, SameAsRustNames) {
    R ok = Ok(4);
    R err = Err(std::string("e"));
    EXPECT_TRUE(ok.has_value());
    EXPECT_TRUE(static_cast<bool>(ok));
    EXPECT_FALSE(static_cast<bool>(err));
    EXPECT_EQ(ok.value(), 4);
    EXPECT_EQ(err.error(), "e");
    EXPECT_EQ(err.value_or(9), 9);
    EXPECT_EQ(*ok, 4);
    EXPECT_EQ(ok.transform([](int x) { return x + 1; }), Ok(5));
    EXPECT_EQ(err.transform_error([](const std::string& e) { return e + "!"; }), Err(std::string("e!")));
    EXPECT_THROW((void)err.value(), result::BadResultAccess);
    EXPECT_EQ(R(std::in_place, 4), Ok(4));
    EXPECT_EQ(err.error_or("fallback"), "e");
    EXPECT_EQ(ok.error_or("fallback"), "fallback");
    EXPECT_EQ(R(Err(std::string("moved"))).error_or(""), "moved");

    struct Point {
        int x;
    };
    Result<Point, int> p = Ok(Point{7});
    EXPECT_EQ(p->x, 7);
    p->x = 8;
    EXPECT_EQ(p.unwrap().x, 8);
}

template <class R, class Arg>
concept emplaceable = requires(R r, Arg a) { r.emplace(a); };

/** @brief A value whose constructor is `noexcept` with every standard library, which `emplace` needs. */
struct Point {
    int x;
    int y;
    constexpr Point(int a, int b) noexcept : x(a), y(b) {}
    friend constexpr bool operator==(const Point&, const Point&) = default;
};

TEST(ExpectedSpellings, Emplace) {
    Result<Point, int> r = Err(1);
    Point& p = r.emplace(1, 2);
    EXPECT_EQ(p, Point(1, 2));
    EXPECT_EQ(r, Ok(Point(1, 2)));
    r.emplace(3, 4);
    EXPECT_EQ(r, Ok(Point(3, 4)));

    int a = 1;
    int b = 2;
    Result<int&, int> ref = Ok(std::ref(a));
    ref.emplace(b); // rebinds, as assigning Ok(std::ref(b)) does
    EXPECT_EQ(&ref.unwrap(), &b);
    EXPECT_EQ(a, 1);

    Result<void, int> v_err = Err(5);
    v_err.emplace();
    EXPECT_TRUE(v_err.is_ok());

    // Only when building the value can't throw, as for std::expected.
    static_assert(!emplaceable<Result<std::string, int>, const char*>);
}

TEST(Contains, ComparesWithoutTags) {
    R ok = Ok(4);
    EXPECT_TRUE(ok.contains(4));
    EXPECT_FALSE(ok.contains(5));
    EXPECT_FALSE(ok.contains_err("e"));
    EXPECT_TRUE(R(Err(std::string("e"))).contains_err("e"));
}

TEST(Main, ExitCode) {
    EXPECT_EQ(result::exit_code(R(Ok(1))), 0);
    testing::internal::CaptureStderr();
    EXPECT_EQ(result::exit_code(R(Err(std::string("bad config")))), 1);
    EXPECT_EQ(testing::internal::GetCapturedStderr(), "Error: \"bad config\"\n");
}

namespace {

Result<void, std::string> run(std::span<char*> args) {
    if (args.size() < 2) {
        return Err(std::string("usage: run FILE"));
    }
    return Ok();
}

} // namespace

TEST(Main, RunMain) {
    char name[] = "prog";
    char file[] = "file";
    char* with_file[] = {name, file};
    char* without[] = {name};
    EXPECT_EQ(result::detail::run_main(run, 2, with_file), 0);
    testing::internal::CaptureStderr();
    EXPECT_EQ(result::detail::run_main(run, 1, without), 1);
    EXPECT_EQ(testing::internal::GetCapturedStderr(), "Error: \"usage: run FILE\"\n");
    EXPECT_EQ(result::detail::run_main([] { return R(Ok(1)); }, 1, without), 0);
}
