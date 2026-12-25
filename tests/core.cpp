// Construction, assignment, special members and the shape of the type.

#include <gtest/gtest.h>

#include <memory>
#include <mutex>
#include <string>
#include <type_traits>

#include "support/types.hpp"

using namespace test;

// --- the type's traits --------------------------------------------------------------------------

static_assert(std::is_trivially_copyable_v<Result<int, int>>);
static_assert(std::is_trivially_destructible_v<Result<int, double>>);
static_assert(std::is_trivially_copyable_v<Result<void, int>>);
static_assert(std::is_trivially_copyable_v<Result<int&, const long&>>);
static_assert(!std::is_trivially_copyable_v<Result<std::string, int>>);
static_assert(std::is_nothrow_move_constructible_v<Result<std::string, int>>);
static_assert(!std::is_copy_constructible_v<Result<std::unique_ptr<int>, int>>);
static_assert(std::is_move_constructible_v<Result<std::unique_ptr<int>, int>>);
static_assert(!std::is_default_constructible_v<Result<int, int>>);
static_assert(sizeof(Result<int, int>) == 2 * sizeof(int));
static_assert(sizeof(Result<int&, int>) == 2 * sizeof(void*));

// No construction from a bare value: `Result<int, int> r = 3;` would be ambiguous.
static_assert(!std::is_constructible_v<Result<int, int>, int>);
static_assert(!std::is_convertible_v<int, Result<int, std::string>>);

// A reference payload never binds to a temporary.
static_assert(!std::is_constructible_v<Result<const int&, int>, result::OkTag<int>>);
static_assert(std::is_constructible_v<Result<const int&, int>, result::OkTag<int&>>);

// Explicit when the payload conversion is.
static_assert(std::is_constructible_v<Result<std::unique_ptr<int>, int>, result::OkTag<int*>>);
static_assert(!std::is_convertible_v<result::OkTag<int*>, Result<std::unique_ptr<int>, int>>);

TEST(Core, OkAndErr) {
    Result<int, std::string> ok = Ok(3);
    Result<int, std::string> err = Err(std::string("bad"));
    EXPECT_TRUE(ok.is_ok());
    EXPECT_FALSE(ok.is_err());
    EXPECT_TRUE(err.is_err());
    EXPECT_EQ(ok.unwrap(), 3);
    EXPECT_EQ(err.unwrap_err(), "bad");
}

TEST(Core, SameValueAndErrorTypeIsUnambiguous) {
    Result<int, int> ok = Ok(1);
    Result<int, int> err = Err(1);
    EXPECT_TRUE(ok.is_ok());
    EXPECT_TRUE(err.is_err());
    EXPECT_NE(ok, err);
}

TEST(Core, VoidValue) {
    Result<void, std::string> ok = Ok();
    Result<void, std::string> err = Err(std::string("no"));
    EXPECT_TRUE(ok.is_ok());
    EXPECT_TRUE(err.is_err());
    ok.unwrap();
    static_assert(std::is_void_v<decltype(ok.unwrap())>);
}

TEST(Core, ReferencePayloadsRebind) {
    int a = 1;
    int b = 2;
    Result<int&, int> r = Ok(std::ref(a));
    r.unwrap() = 10;
    EXPECT_EQ(a, 10);
    r = Result<int&, int>(Ok(std::ref(b)));
    r.unwrap() = 20;
    EXPECT_EQ(a, 10);
    EXPECT_EQ(b, 20);

    std::string message = "boom";
    Result<int, const std::string&> e = Err(std::cref(message));
    EXPECT_EQ(&e.unwrap_err(), &message);
}

TEST(Core, InPlace) {
    Result<std::mutex, int> m(result::in_place_ok);
    EXPECT_TRUE(m.is_ok());
    Result<int, std::string> e(result::in_place_err, std::size_t{3}, 'x');
    EXPECT_EQ(e.unwrap_err(), "xxx");
    Result<NoDefault, int> n(result::in_place_ok, 7);
    EXPECT_EQ(n.unwrap().value, 7);
}

TEST(Core, ConvertingConstruction) {
    Result<int, const char*> narrow = Ok(3);
    Result<long, std::string> wide = narrow;
    EXPECT_EQ(wide.unwrap(), 3L);

    Result<int, const char*> err = Err("bad");
    Result<long, std::string> wide_err = err;
    EXPECT_EQ(wide_err.unwrap_err(), "bad");

    Result<std::unique_ptr<int>, int> owned = Result<std::unique_ptr<int>, int>(Ok(new int(5)));
    EXPECT_EQ(*owned.unwrap(), 5);
}

TEST(Core, ErrorFromConversion) {
    Result<int, AppError> r = Err(42);
    EXPECT_EQ(r.unwrap_err().what, "code 42");

    Result<int, int> code = Err(7);
    Result<int, AppError> converted = code;
    EXPECT_EQ(converted.unwrap_err().what, "code 7");
}

TEST(Core, CopiesAndMovesBalance) {
    Counts counts;
    {
        Result<Counted, int> a = Ok(Counted(counts, 1));
        Result<Counted, int> b = a;
        Result<Counted, int> c = std::move(a);
        EXPECT_EQ(b.unwrap().value(), 1);
        EXPECT_EQ(c.unwrap().value(), 1);
        EXPECT_EQ(counts.copies, 1);
    }
    EXPECT_EQ(counts.live, 0);
}

TEST(Core, AssignmentAcrossVariants) {
    Counts counts;
    {
        Result<Counted, std::string> r = Ok(Counted(counts, 1));
        r = Result<Counted, std::string>(Err(std::string("e")));
        EXPECT_TRUE(r.is_err());
        EXPECT_EQ(counts.live, 0);
        r = Result<Counted, std::string>(Ok(Counted(counts, 2)));
        EXPECT_EQ(r.unwrap().value(), 2);
        Result<Counted, std::string> other = Ok(Counted(counts, 3));
        r = other;
        EXPECT_EQ(r.unwrap().value(), 3);
    }
    EXPECT_EQ(counts.live, 0);
}

TEST(Core, AssignmentFromTags) {
    Result<std::string, int> r = Err(1);
    r = Ok(std::string("now ok"));
    EXPECT_EQ(r.unwrap(), "now ok");
    r = Err(2);
    EXPECT_EQ(r.unwrap_err(), 2);
}

TEST(Core, AssignmentKeepsOldValueWhenConstructionThrows) {
    Result<Throwing, int> r = Err(1);
    const Result<Throwing, int> source(result::in_place_ok, 5);
    Throwing::fail = true;
    EXPECT_THROW(r = source, std::runtime_error);
    Throwing::fail = false;
    ASSERT_TRUE(r.is_err());
    EXPECT_EQ(r.unwrap_err(), 1);
}

TEST(Core, Swap) {
    Result<std::string, int> a = Ok(std::string("a"));
    Result<std::string, int> b = Err(2);
    swap(a, b);
    EXPECT_EQ(a.unwrap_err(), 2);
    EXPECT_EQ(b.unwrap(), "a");
    a.swap(b);
    EXPECT_EQ(a.unwrap(), "a");
}

TEST(Core, CloneLeavesTheOriginal) {
    Result<std::string, int> a = Ok(std::string("keep"));
    auto len = a.clone().map([](std::string s) { return s.size(); });
    EXPECT_EQ(len.unwrap(), 4U);
    EXPECT_EQ(a.unwrap(), "keep");
}

TEST(Core, MoveOnlyPayloads) {
    Result<MoveOnly, MoveOnly> r = Ok(MoveOnly(1));
    Result<MoveOnly, MoveOnly> moved = std::move(r);
    EXPECT_EQ(moved.unwrap().value(), 1);
    MoveOnly out = std::move(moved).unwrap();
    EXPECT_EQ(out.value(), 1);
}
