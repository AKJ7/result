// Compiled by scripts/check-headers.sh in every configuration it checks (no exceptions, no RTTI,
// RESULT_NO_FORMAT, no statement expressions, C++20 and C++23), and run: it exits with 0 when
// what it computes is right. It instantiates the common parts of each header.

#include <result/coro.hpp>
#include <result/option.hpp>
#include <result/result.hpp>
#if RESULT_HAS_FORMAT
#include <result/error.hpp>
#endif

#include <optional>
#include <string>
#include <vector>

using result::Err;
using result::Ok;
using result::Result;

namespace {

Result<int, std::string> parse(const std::string& s) {
    if (s.empty()) {
        return Err(std::string("empty"));
    }
    return Ok(static_cast<int>(s.size()));
}

Result<int, std::string> twice(const std::string& s) {
    RESULT_TRY_ASSIGN(int n, parse(s));
    return Ok(2 * n);
}

result::Option<int> half(int x) {
    if (x % 2 != 0) {
        return result::None;
    }
    return result::Some(x / 2);
}

result::Option<int> quarter(int x) {
    int h = co_await half(x);
    co_return co_await half(h);
}

#if RESULT_HAS_FORMAT
Result<int, result::Error> checked(const std::string& s) {
    RESULT_TRY_ASSIGN(int n, twice(s).context("doubling"));
    RESULT_ENSURE(n < 10, "too big: {}", n);
    return Ok(n);
}
#endif

} // namespace

int main() {
    int failures = 0;
    failures += twice("ab") == Ok(4) ? 0 : 1;
    failures += twice("").is_err() ? 0 : 1;
    failures += quarter(8) == result::Some(2) ? 0 : 1;
    failures += quarter(6).is_none() ? 0 : 1;
    const std::vector<std::string> in{"a", "", "bc"};
    std::vector<Result<int, std::string>> parsed;
    for (const auto& s : in) {
        parsed.push_back(parse(s));
    }
    failures += result::collect_all<std::vector<int>>(parsed).unwrap_err().size() == 1 ? 0 : 1;
    failures += result::detail::debug_string(result::Some(3)) == "Some(3)" ? 0 : 1;
#if RESULT_HAS_FORMAT
    failures += checked("abcdef").unwrap_err().to_string() == "too big: 12" ? 0 : 1;
    failures += checked("").unwrap_err().to_string() == "doubling: empty" ? 0 : 1;
#endif
    return failures;
}
