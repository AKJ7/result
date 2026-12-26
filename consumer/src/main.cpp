// Uses the public headers only, under C++23, the way a consumer of the package would.

#include <cstdio>
#include <cstdlib>
#include <expected>
#include <string>
#include <vector>

#include <result/coro.hpp>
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

Result<int, std::string> add(const std::string& a, const std::string& b) {
    co_return co_await parse(a) + co_await parse(b);
}

} // namespace

int main() {
    const std::vector<std::string> fields = {"1", "2", "3"};
    const auto total = result::sum(fields | std::views::transform(parse));
    std::printf("%s %s\n", std::format("{}", total).c_str(), std::format("{}", add("2", "3")).c_str());
#if defined(__cpp_lib_expected) // not with Clang 18 and libstdc++, even in C++23
    const std::expected<int, std::string> e = add("2", "x").to_expected();
    std::printf("%s\n", e.has_value() ? "?" : e.error().c_str());
    if (e.has_value()) {
        return EXIT_FAILURE;
    }
#endif
    return total == Ok(6) ? EXIT_SUCCESS : EXIT_FAILURE;
}
