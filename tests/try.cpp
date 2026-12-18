// The ? operator: RESULT_TRY, RESULT_TRY_ASSIGN, RESULT_TRY_VOID and error conversion.

#include <gtest/gtest.h>

#include <string>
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

Result<void, std::string> check_positive(int x) {
    if (x <= 0) {
        return Err(std::string("not positive"));
    }
    return Ok();
}

std::vector<std::string> steps;

Result<int, std::string> sum_assign(const std::string& a, const std::string& b) {
    steps.clear();
    RESULT_TRY_ASSIGN(int x, parse(a));
    steps.emplace_back("a");
    RESULT_TRY_ASSIGN(const int y, parse(b));
    steps.emplace_back("b");
    RESULT_TRY_VOID(check_positive(x + y));
    steps.emplace_back("checked");
    return Ok(x + y);
}

#if RESULT_HAS_STATEMENT_EXPRESSIONS
Result<int, std::string> sum_expr(const std::string& a, const std::string& b) {
    return Ok(RESULT_TRY(parse(a)) + RESULT_TRY(parse(b)));
}
#endif

Result<int, WrappedError> converted(const std::string& s) {
    RESULT_TRY_ASSIGN(int x, parse(s)); // std::string converts to WrappedError
    return Ok(x);
}

Result<int, AppError> from_code(Result<int, int> r) {
    RESULT_TRY_ASSIGN(int x, std::move(r)); // through error_from<AppError, int>
    return Ok(x);
}

Result<const std::string&, int> first(const std::vector<std::string>& v) {
    if (v.empty()) {
        return Err(0);
    }
    return Ok(std::cref(v.front()));
}

Result<std::size_t, int> first_size(const std::vector<std::string>& v) {
    RESULT_TRY_ASSIGN(const std::string& s, first(v));
    return Ok(s.size());
}

Result<MoveOnly, int> make_move_only(int v) { return Ok(MoveOnly(v)); }

Result<int, int> unwrap_move_only() {
    RESULT_TRY_ASSIGN(MoveOnly m, make_move_only(3));
    return Ok(m.value());
}

} // namespace

TEST(Try, AssignAllOk) {
    EXPECT_EQ(sum_assign("2", "3"), Ok(5));
    EXPECT_EQ(steps, (std::vector<std::string>{"a", "b", "checked"}));
}

TEST(Try, AssignStopsAtTheFirstError) {
    EXPECT_EQ(sum_assign("x", "3"), Err(std::string("not a number: x")));
    EXPECT_TRUE(steps.empty());
    EXPECT_EQ(sum_assign("2", "y"), Err(std::string("not a number: y")));
    EXPECT_EQ(steps, (std::vector<std::string>{"a"}));
    EXPECT_EQ(sum_assign("0", "0"), Err(std::string("not positive")));
    EXPECT_EQ(steps, (std::vector<std::string>{"a", "b"}));
}

#if RESULT_HAS_STATEMENT_EXPRESSIONS
TEST(Try, Expression) {
    EXPECT_EQ(sum_expr("4", "5"), Ok(9));
    EXPECT_EQ(sum_expr("4", "z"), Err(std::string("not a number: z")));
}

TEST(Try, InsideLambdas) {
    auto f = [](const std::string& s) -> Result<int, std::string> { return Ok(RESULT_TRY(parse(s)) * 2); };
    EXPECT_EQ(f("21"), Ok(42));
    EXPECT_TRUE(f("?").is_err());
}
#endif

TEST(Try, ConvertsErrors) {
    EXPECT_EQ(converted("q").unwrap_err().message, "not a number: q");
    EXPECT_EQ(from_code(Err(5)).unwrap_err().what, "code 5");
    EXPECT_EQ(from_code(Ok(5)), Ok(5));
}

TEST(Try, KeepsReferences) {
    std::vector<std::string> v = {"four"};
    EXPECT_EQ(first_size(v), Ok(std::size_t{4}));
    EXPECT_EQ(first_size({}), Err(0));
}

TEST(Try, MoveOnlyValues) { EXPECT_EQ(unwrap_move_only(), Ok(3)); }
