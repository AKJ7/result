// Transforming: map, map_err, map_or, map_or_else, map_or_default, inspect, inspect_err,
// and_, and_then, or_, or_else, flatten.

#include <gtest/gtest.h>

#include <string>
#include <type_traits>
#include <vector>

#include "support/types.hpp"

using namespace test;

using R = Result<int, std::string>;

namespace {

struct User {
    std::string name;
};

R parse(const std::string& s) {
    if (s.empty() || s.find_first_not_of("0123456789") != std::string::npos) {
        return Err("not a number: " + s);
    }
    return Ok(std::stoi(s));
}

R half(int x) {
    if (x % 2 != 0) {
        return Err(std::to_string(x) + " is odd");
    }
    return Ok(x / 2);
}

/** @brief A callable that fails the test if it is called. */
template <class Ret>
auto never(Ret ret) {
    return [ret](auto&&...) {
        ADD_FAILURE() << "called for the wrong variant";
        return ret;
    };
}

} // namespace

TEST(Map, AppliesToOkOnly) {
    EXPECT_EQ(R(Ok(2)).map([](int x) { return x * 10; }), Ok(20));
    EXPECT_EQ(R(Err(std::string("e"))).map(never(0)), Err(std::string("e")));
}

TEST(Map, ChangesTheValueType) {
    auto r = R(Ok(3)).map([](int x) { return std::to_string(x); });
    static_assert(std::is_same_v<decltype(r), Result<std::string, std::string>>);
    EXPECT_EQ(r.unwrap(), "3");
}

TEST(Map, VoidFunctionsAndVoidValues) {
    int seen = 0;
    auto v = R(Ok(4)).map([&](int x) { seen = x; });
    static_assert(std::is_same_v<decltype(v), Result<void, std::string>>);
    EXPECT_TRUE(v.is_ok());
    EXPECT_EQ(seen, 4);
    auto back = v.map([] { return 1; });
    EXPECT_EQ(back, Ok(1));
}

TEST(Map, PointersToMembersAndReferences) {
    Result<User, int> u = Ok(User{"ada"});
    auto name = u.map(&User::name);
    static_assert(std::is_same_v<decltype(name), Result<std::string&, int>>);
    EXPECT_EQ(&name.unwrap(), &u.unwrap().name);

    auto owned = std::move(u).map(&User::name);
    static_assert(std::is_same_v<decltype(owned), Result<std::string, int>>);
    EXPECT_EQ(owned.unwrap(), "ada");
}

TEST(Map, MovesOutOfRvalues) {
    Counts counts;
    Result<Counted, int> r = Ok(Counted(counts, 1));
    const int copies = counts.copies;
    auto m = std::move(r).map([](Counted c) { return c; });
    EXPECT_EQ(m.unwrap().value(), 1);
    EXPECT_EQ(counts.copies, copies);
}

TEST(MapErr, AppliesToErrOnly) {
    auto r = R(Err(std::string("bad"))).map_err([](const std::string& e) { return e.size(); });
    static_assert(std::is_same_v<decltype(r), Result<int, std::size_t>>);
    EXPECT_EQ(r, Err(std::size_t{3}));
    EXPECT_EQ(R(Ok(1)).map_err(never(std::size_t{0})), Ok(1));
}

TEST(MapOr, FallbackAndFunction) {
    EXPECT_EQ(R(Ok(2)).map_or(0, [](int x) { return x + 1; }), 3);
    EXPECT_EQ(R(Err(std::string("e"))).map_or(0, never(1)), 0);
}

TEST(MapOrElse, ErrFunctionComesFirst) {
    auto len = [](const std::string& e) { return static_cast<int>(e.size()); };
    EXPECT_EQ(R(Ok(2)).map_or_else(never(0), [](int x) { return x * 2; }), 4);
    EXPECT_EQ(R(Err(std::string("abc"))).map_or_else(len, never(0)), 3);
}

TEST(MapOrDefault, DefaultForErr) {
    EXPECT_EQ(R(Ok(2)).map_or_default([](int x) { return std::to_string(x); }), "2");
    EXPECT_EQ(R(Err(std::string("e"))).map_or_default(never(std::string("x"))), "");
}

TEST(Inspect, SeesWithoutChanging) {
    int seen = 0;
    R r = Ok(5);
    R& same = r.inspect([&](const int& x) { seen = x; });
    EXPECT_EQ(&same, &r);
    EXPECT_EQ(seen, 5);
    R moved = R(Ok(6)).inspect([&](const int& x) { seen = x; });
    EXPECT_EQ(seen, 6);
    EXPECT_EQ(moved, Ok(6));
    (void)R(Err(std::string("e"))).inspect([](const int&) { ADD_FAILURE(); });
}

TEST(InspectErr, SeesWithoutChanging) {
    std::string seen;
    R r = Err(std::string("bad"));
    r.inspect_err([&](const std::string& e) { seen = e; });
    EXPECT_EQ(seen, "bad");
    (void)R(Ok(1)).inspect_err([](const std::string&) { ADD_FAILURE(); });
}

TEST(AndThen, Chains) {
    EXPECT_EQ(parse("8").and_then(half).and_then(half), Ok(2));
    EXPECT_EQ(parse("6").and_then(half).and_then(half), Err(std::string("3 is odd")));
    EXPECT_EQ(parse("x").and_then(half), Err(std::string("not a number: x")));
}

TEST(AndThen, ChangesTheValueType) {
    auto r = R(Ok(3)).and_then([](int x) { return Result<std::string, std::string>(Ok(std::to_string(x))); });
    static_assert(std::is_same_v<decltype(r), Result<std::string, std::string>>);
    EXPECT_EQ(r.unwrap(), "3");
}

TEST(OrElse, Recovers) {
    auto recover = [](const std::string&) { return R(Ok(0)); };
    EXPECT_EQ(parse("x").or_else(recover), Ok(0));
    EXPECT_EQ(parse("7").or_else(never(R(Ok(0)))), Ok(7));

    auto to_code = [](const std::string& e) { return Result<int, std::size_t>(Err(e.size())); };
    auto r = parse("ab").or_else(to_code);
    static_assert(std::is_same_v<decltype(r), Result<int, std::size_t>>);
    EXPECT_EQ(r, Err(std::size_t{16}));
}

// Rust's truth tables for and, or, and_then and or_else, from the std::result documentation.
TEST(BooleanOperators, RustTruthTables) {
    using Ri = Result<int, std::string>;
    const Ri ok2 = Ok(2);
    const Ri late = Err(std::string("late error"));
    const Ri early = Err(std::string("early error"));
    const Result<std::string, std::string> foo = Ok(std::string("foo"));
    const Result<std::string, std::string> nope = Err(std::string("late error"));

    EXPECT_EQ(ok2.and_(nope), Err(std::string("late error")));
    EXPECT_EQ(early.and_(foo), Err(std::string("early error")));
    EXPECT_EQ(early.and_(nope), Err(std::string("early error")));
    EXPECT_EQ(ok2.and_(foo), Ok(std::string("foo")));

    EXPECT_EQ(ok2.or_(late), Ok(2));
    EXPECT_EQ(early.or_(Ri(Ok(2))), Ok(2));
    EXPECT_EQ(early.or_(late), Err(std::string("late error")));
    EXPECT_EQ(ok2.or_(Ri(Ok(100))), Ok(2));

    auto sq = [](int x) { return Ri(Ok(x * x)); };
    auto err = [](int x) { return Ri(Err(std::to_string(x))); };
    EXPECT_EQ(Ri(Ok(2)).and_then(sq).and_then(sq), Ok(16));
    EXPECT_EQ(Ri(Ok(2)).and_then(sq).and_then(err), Err(std::string("4")));
    EXPECT_EQ(Ri(Ok(2)).and_then(err).and_then(sq), Err(std::string("2")));

    auto sq_e = [](const std::string& e) { return Ri(Ok(static_cast<int>(e.size()))); };
    auto keep = [](const std::string& e) { return Ri(Err(e)); };
    EXPECT_EQ(Ri(Ok(2)).or_else(sq_e).or_else(sq_e), Ok(2));
    EXPECT_EQ(Ri(Err(std::string("abc"))).or_else(keep).or_else(sq_e), Ok(3));
    EXPECT_EQ(Ri(Err(std::string("abc"))).or_else(keep).or_else(keep), Err(std::string("abc")));
}

TEST(Flatten, RemovesOneLevel) {
    using Nested = Result<R, std::string>;
    Nested ok_ok = Ok(R(Ok(1)));
    Nested ok_err = Ok(R(Err(std::string("inner"))));
    Nested err = Err(std::string("outer"));
    static_assert(std::is_same_v<decltype(ok_ok.flatten()), R>);
    EXPECT_EQ(ok_ok.flatten(), Ok(1));
    EXPECT_EQ(ok_err.flatten(), Err(std::string("inner")));
    EXPECT_EQ(std::move(err).flatten(), Err(std::string("outer")));
}

TEST(Transform, ChainOfEverything) {
    std::vector<std::string> log;
    const int port = parse("8080")
                         .map_err([](std::string e) { return WrappedError(std::move(e)); })
                         .inspect([&](const int& p) { log.push_back("parsed " + std::to_string(p)); })
                         .and_then([](int p) {
                             return p < 65536 ? Result<int, WrappedError>(Ok(p))
                                              : Result<int, WrappedError>(Err(std::string("too large")));
                         })
                         .unwrap_or(80);
    EXPECT_EQ(port, 8080);
    EXPECT_EQ(log, std::vector<std::string>{"parsed 8080"});
}
