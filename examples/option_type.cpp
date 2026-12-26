// Rust's Option: result::Option, Some, None, and the ? operator in functions returning one.
//
//   cx run --example option_type

#include <cstdio>
#include <format>
#include <map>
#include <string>

#include <result/option.hpp>

using result::None;
using result::Option;
using result::Some;

Option<int> lookup(const std::map<std::string, int>& m, const std::string& key) {
    auto it = m.find(key);
    if (it == m.end()) {
        return None;
    }
    return Some(it->second);
}

Option<int> total(const std::map<std::string, int>& m) {
    RESULT_TRY_ASSIGN(int apples, lookup(m, "apples")); // returns None early
    RESULT_TRY_ASSIGN(int pears, lookup(m, "pears"));
    return Some(apples + pears);
}

int main() {
    const std::map<std::string, int> stock{{"apples", 3}, {"pears", 4}};

    Option<int> big = lookup(stock, "apples").filter([](int n) { return n > 2; });
    std::printf("%s\n", std::format("{}", big).c_str());                                     // Some(3)
    std::printf("%s\n", std::format("{}", lookup(stock, "plums").transform([](int n) { return n * 2; })).c_str()); // None
    std::printf("%s\n", std::format("{}", total(stock)).c_str());                            // Some(7)

    auto plums = lookup(stock, "plums").ok_or(std::string("no plums")); // a Result
    std::printf("%s\n", std::format("{}", plums).c_str()); // Err("no plums")

    std::optional<int> as_std = lookup(stock, "pears"); // converts to std::optional
    std::printf("%d\n", *as_std);
}
