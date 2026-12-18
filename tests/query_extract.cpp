// Querying the variant and extracting values: is_ok_and, unwrap, expect, unwrap_or, into_ok, ...

#include <gtest/gtest.h>

#include <string>
#include <type_traits>
#include <utility>

#include "support/types.hpp"

using namespace test;

using R = Result<std::string, int>;

// What each value category gets back: references from lvalues, values from rvalues.
static_assert(std::is_same_v<decltype(std::declval<R&>().unwrap()), std::string&>);
static_assert(std::is_same_v<decltype(std::declval<const R&>().unwrap()), const std::string&>);
static_assert(std::is_same_v<decltype(std::declval<R&&>().unwrap()), std::string>);
static_assert(std::is_same_v<decltype(std::declval<const R&&>().unwrap()), std::string>);
static_assert(std::is_same_v<decltype(std::declval<R&>().unwrap_err()), int&>);
static_assert(std::is_same_v<decltype(std::declval<R&&>().unwrap_err()), int>);
static_assert(std::is_same_v<decltype(std::declval<Result<int&, int>&&>().unwrap()), int&>);
static_assert(std::is_same_v<decltype(std::declval<R&>().unwrap_or("x")), std::string>);

// unwrap_or_default needs a default-initializable value; into_ok needs an Infallible error.
template <class X>
concept has_unwrap_or_default = requires(X x) { x.unwrap_or_default(); };
template <class X>
concept has_into_ok = requires(X x) { x.into_ok(); };
static_assert(has_unwrap_or_default<Result<int, int>>);
static_assert(!has_unwrap_or_default<Result<NoDefault, int>>);
static_assert(!has_unwrap_or_default<Result<void, int>>);
static_assert(has_into_ok<Result<int, result::Infallible>>);
static_assert(!has_into_ok<Result<int, int>>);

TEST(Query, IsOkAndIsErrAnd) {
    R ok = Ok(std::string("abc"));
    R err = Err(3);
    EXPECT_TRUE(ok.is_ok_and([](const std::string& s) { return s.size() == 3; }));
    EXPECT_FALSE(ok.is_ok_and([](const std::string& s) { return s.empty(); }));
    EXPECT_FALSE(err.is_ok_and([](const std::string&) { return true; }));
    EXPECT_TRUE(err.is_err_and([](int e) { return e == 3; }));
    EXPECT_FALSE(ok.is_err_and([](int) { return true; }));

    Result<void, int> unit = Ok();
    EXPECT_TRUE(unit.is_ok_and([] { return true; }));
}

TEST(Query, IsOkAndMovesFromRvalues) {
    Counts counts;
    Result<Counted, int> r = Ok(Counted(counts, 1));
    const int copies = counts.copies;
    EXPECT_TRUE(std::move(r).is_ok_and([](Counted c) { return c.value() == 1; }));
    EXPECT_EQ(counts.copies, copies);
}

TEST(Extract, UnwrapAndExpect) {
    R ok = Ok(std::string("v"));
    EXPECT_EQ(ok.unwrap(), "v");
    EXPECT_EQ(ok.expect("present"), "v");
    ok.unwrap() += "w";
    EXPECT_EQ(ok.unwrap(), "vw");
    std::string moved = std::move(ok).unwrap();
    EXPECT_EQ(moved, "vw");
}

TEST(Extract, UnwrapErrAndExpectErr) {
    R err = Err(4);
    EXPECT_EQ(err.unwrap_err(), 4);
    EXPECT_EQ(err.expect_err("failed"), 4);
}

TEST(Extract, UnwrapOr) {
    R ok = Ok(std::string("v"));
    R err = Err(1);
    EXPECT_EQ(ok.unwrap_or("d"), "v");
    EXPECT_EQ(err.unwrap_or("d"), "d");
    EXPECT_EQ(R(Err(1)).unwrap_or(std::string("d")), "d");

    int fallback = 9;
    int value = 1;
    Result<int&, int> ref_ok = Ok(std::ref(value));
    Result<int&, int> ref_err = Err(0);
    EXPECT_EQ(&ref_ok.unwrap_or(fallback), &value);
    EXPECT_EQ(&ref_err.unwrap_or(fallback), &fallback);
}

TEST(Extract, UnwrapOrElseIsLazy) {
    R ok = Ok(std::string("v"));
    bool called = false;
    EXPECT_EQ(ok.unwrap_or_else([&](int) {
        called = true;
        return std::string("d");
    }),
              "v");
    EXPECT_FALSE(called);
    EXPECT_EQ(R(Err(3)).unwrap_or_else([](int e) { return std::to_string(e); }), "3");
}

TEST(Extract, UnwrapOrDefault) {
    EXPECT_EQ(R(Err(1)).unwrap_or_default(), "");
    EXPECT_EQ(R(Ok(std::string("x"))).unwrap_or_default(), "x");
    Result<int, int> e = Err(1);
    EXPECT_EQ(e.unwrap_or_default(), 0);
}

TEST(Extract, Unchecked) {
    R ok = Ok(std::string("v"));
    R err = Err(2);
    EXPECT_EQ(ok.unwrap_unchecked(), "v");
    EXPECT_EQ(err.unwrap_err_unchecked(), 2);
}

TEST(Extract, IntoOkAndIntoErr) {
    Result<int, result::Infallible> always = Ok(5);
    EXPECT_EQ(always.into_ok(), 5);
    Result<result::Infallible, std::string> never = Err(std::string("e"));
    EXPECT_EQ(std::move(never).into_err(), "e");
}
