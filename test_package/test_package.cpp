// Uses `result` the way a project that installed it does: parses two numbers and adds them.

#include <cstdio>
#include <string>

#include <result/macros.hpp>
#include <result/option.hpp>
#include <result/result.hpp>

using result::Err;
using result::Ok;
using result::Result;

namespace {

Result<int, std::string> parse(const std::string& s) {
    if (s.empty() || s.find_first_not_of("0123456789") != std::string::npos) {
        return Err("not a number: " + s);
    }
    return Ok(std::stoi(s));
}

Result<int, std::string> sum(const std::string& a, const std::string& b) {
    RESULT_TRY_ASSIGN(int x, parse(a));
    RESULT_TRY_ASSIGN(int y, parse(b));
    return Ok(x + y);
}

} // namespace

int main() {
    const bool ok = sum("2", "3") == Ok(5) && sum("2", "x").is_err() &&
                    result::Option<int>(4).map([](int v) { return v * 2; }).unwrap_or(0) == 8;
    std::puts(ok ? "result: ok" : "result: FAILED");
    return ok ? 0 : 1;
}
