// Handling a batch: collect (all or the first error), sum, and partition (keep both).
//
//   cx run --example collect

#include <cstdio>
#include <cstdlib>
#include <ranges>
#include <string>
#include <string_view>
#include <vector>

#include <result/result.hpp>

using result::Err;
using result::Ok;
using result::Result;

namespace {

Result<int, std::string> parse(std::string_view s) {
    int n = 0;
    if (s.empty()) {
        return Err(std::string("empty field"));
    }
    for (char c : s) {
        if (c < '0' || c > '9') {
            return Err("not a number: " + std::string(s));
        }
        n = n * 10 + (c - '0');
    }
    return Ok(n);
}

std::vector<std::string_view> split(std::string_view line) {
    std::vector<std::string_view> out;
    for (auto part : line | std::views::split(',')) {
        out.emplace_back(part.begin(), part.end());
    }
    return out;
}

} // namespace

int main() {
    const auto good = split("1,2,3,4");
    const auto bad = split("1,two,3,,5");

    auto all = good | std::views::transform(parse) | result::collect_to<std::vector>();
    auto total = result::sum(good | std::views::transform(parse));
    auto first_error = result::collect<std::vector<int>>(bad | std::views::transform(parse));
    auto [values, errors] = result::partition(bad | std::views::transform(parse));

    std::printf("all:         %s\n", std::format("{}", all.transform([](const std::vector<int>& v) { return v.size(); })).c_str());
    std::printf("total:       %s\n", std::format("{}", total).c_str());
    std::printf("first error: %s\n", std::format("{}", first_error.as_ref().transform(&std::vector<int>::size)).c_str());
    std::printf("partition:   %zu values, %zu errors\n", values.size(), errors.size());

    const bool ok = all == Ok(std::vector<int>{1, 2, 3, 4}) && total == Ok(10) &&
                    first_error == Err(std::string("not a number: two")) && values == std::vector<int>{1, 3, 5} &&
                    errors.size() == 2;
    return ok ? EXIT_SUCCESS : EXIT_FAILURE;
}
