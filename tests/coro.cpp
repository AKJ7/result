// co_await as ?: coroutines that return a Result.

#include <gtest/gtest.h>

#include <stdexcept>
#include <string>
#include <vector>

#include <result/coro.hpp>

#include "support/types.hpp"

using namespace test;

namespace {

using R = Result<int, std::string>;

std::vector<std::string> steps;

R parse(const std::string& s) {
    if (s.empty() || s.find_first_not_of("0123456789") != std::string::npos) {
        return Err("not a number: " + s);
    }
    return Ok(std::stoi(s));
}

Result<void, std::string> check_positive(int x) {
    if (x <= 0) {
        return Err(std::string("not positive"));
    }
    return Ok();
}

R sum(std::string a, std::string b) {
    steps.clear();
    int x = co_await parse(a);
    steps.emplace_back("a");
    int y = co_await parse(b);
    steps.emplace_back("b");
    co_await check_positive(x + y);
    steps.emplace_back("checked");
    co_return x + y;
}

Result<void, std::string> only_checks(int x) {
    co_await check_positive(x);
    co_return Ok();
}

R early_err(bool fail) {
    if (fail) {
        co_return Err(std::string("early"));
    }
    co_return Ok(1);
}

Result<int, WrappedError> converted(std::string s) {
    int x = co_await parse(s); // std::string converts to WrappedError
    co_return x;
}

Result<int, AppError> from_code(Result<int, int> r) {
    co_return co_await std::move(r); // through error_from<AppError, int>
}

R throws() {
    co_await parse("1");
    throw std::runtime_error("inside");
}

Result<MoveOnly, int> make_move_only() { return Ok(MoveOnly(3)); }

Result<int, int> move_only() {
    MoveOnly m = co_await make_move_only();
    co_return m.value();
}

Result<int, int> lvalue_await() {
    Result<int, int> r = Ok(5);
    int v = co_await r;
    co_return v + r.unwrap();
}

R nested(std::string a) {
    int x = co_await sum(a, "1");
    co_return x * 10;
}

} // namespace

TEST(Coro, AllOk) {
    EXPECT_EQ(sum("2", "3"), Ok(5));
    EXPECT_EQ(steps, (std::vector<std::string>{"a", "b", "checked"}));
}

TEST(Coro, StopsAtTheFirstError) {
    EXPECT_EQ(sum("x", "3"), Err(std::string("not a number: x")));
    EXPECT_TRUE(steps.empty());
    EXPECT_EQ(sum("2", "y"), Err(std::string("not a number: y")));
    EXPECT_EQ(steps, (std::vector<std::string>{"a"}));
    EXPECT_EQ(sum("0", "0"), Err(std::string("not positive")));
    EXPECT_EQ(steps, (std::vector<std::string>{"a", "b"}));
}

TEST(Coro, VoidResults) {
    EXPECT_EQ(only_checks(1), Ok());
    EXPECT_EQ(only_checks(0), Err(std::string("not positive")));
}

TEST(Coro, CoReturnErr) {
    EXPECT_EQ(early_err(true), Err(std::string("early")));
    EXPECT_EQ(early_err(false), Ok(1));
}

TEST(Coro, ConvertsErrors) {
    EXPECT_EQ(converted("q").unwrap_err().message, "not a number: q");
    EXPECT_EQ(from_code(Err(5)).unwrap_err().what, "code 5");
    EXPECT_EQ(from_code(Ok(5)), Ok(5));
}

TEST(Coro, ExceptionsPropagate) { EXPECT_THROW((void)throws(), std::runtime_error); }

TEST(Coro, MoveOnlyAndLvalues) {
    EXPECT_EQ(move_only(), Ok(3));
    EXPECT_EQ(lvalue_await(), Ok(10));
}

TEST(Coro, Nested) {
    EXPECT_EQ(nested("4"), Ok(50));
    EXPECT_EQ(nested("z"), Err(std::string("not a number: z")));
}

TEST(Coro, ManyCalls) {
    int oks = 0;
    for (int i = 0; i < 1000; ++i) {
        oks += sum(std::to_string(i % 3), "x").is_ok() ? 1 : 0;
        oks += sum(std::to_string(i % 3), "1").is_ok() ? 1 : 0;
    }
    EXPECT_EQ(oks, 1000);
}
