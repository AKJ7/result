// Everything that doesn't panic, print or allocate works in constant expressions.

#include <gtest/gtest.h>

#include <optional>

#include <result/result.hpp>

using result::Err;
using result::Ok;
using result::Result;

namespace {

using R = Result<int, int>;

constexpr R half(int x) { return x % 2 == 0 ? R(Ok(x / 2)) : R(Err(x)); }

constexpr bool construction_and_assignment() {
    R r = Ok(1);
    r = Err(2);
    R copy = r;
    copy = Ok(3);
    return r.is_err() && copy.unwrap() == 3 && r.unwrap_err() == 2;
}

constexpr bool transforming() {
    return R(Ok(8)).and_then(half).and_then(half).map([](int x) { return x + 1; }) == Ok(3) &&
           R(Ok(6)).and_then(half).and_then(half) == Err(3) &&
           R(Err(1)).or_else([](int e) { return R(Ok(e * 10)); }) == Ok(10) &&
           R(Err(1)).map_err([](int e) { return e + 1; }) == Err(2) &&
           R(Ok(2)).map_or(0, [](int x) { return x * 3; }) == 6 &&
           R(Err(2)).map_or_else([](int e) { return -e; }, [](int x) { return x; }) == -2 &&
           R(Ok(2)).and_(Result<long, int>(Ok(5L))) == Ok(5L) && R(Err(1)).or_(R(Ok(4))) == Ok(4) &&
           Result<R, int>(Ok(R(Ok(1)))).flatten() == Ok(1);
}

constexpr bool querying_and_extracting() {
    const R ok = Ok(4);
    return ok.is_ok() && ok.is_ok_and([](int x) { return x == 4; }) && !ok.is_err_and([](int) { return true; }) &&
           ok.unwrap_or(0) == 4 && R(Err(1)).unwrap_or_default() == 0 && ok.ok() == std::optional<int>(4) &&
           ok.as_ref().copied() == ok && ok.iter().size() == 1;
}

constexpr bool references_and_void() {
    int x = 1;
    Result<int&, int> r = Ok(std::ref(x));
    r.unwrap() = 5;
    Result<void, int> v = Ok();
    return x == 5 && v.is_ok() && v.map([] { return 2; }) == Ok(2);
}

constexpr bool ordering() { return R(Ok(1)) < R(Err(0)) && R(Ok(1)) < R(Ok(2)) && R(Err(1)) < R(Err(2)); }

static_assert(construction_and_assignment());
static_assert(transforming());
static_assert(querying_and_extracting());
static_assert(references_and_void());
static_assert(ordering());

} // namespace

TEST(Constexpr, SameChecksAtRunTime) {
    EXPECT_TRUE(construction_and_assignment());
    EXPECT_TRUE(transforming());
    EXPECT_TRUE(querying_and_extracting());
    EXPECT_TRUE(references_and_void());
    EXPECT_TRUE(ordering());
}
