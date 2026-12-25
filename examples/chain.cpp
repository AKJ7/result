// A pipeline of combinators: transform, and_then, or_else, inspect_err, map_or.
//
//   cx run --example chain

#include <cstdio>
#include <cstdlib>
#include <string>

#include <result/result.hpp>

using result::Err;
using result::Ok;
using result::Result;

namespace {

Result<int, std::string> parse(const std::string& s) {
    if (s.empty() || s.find_first_not_of("-0123456789") != std::string::npos) {
        return Err("not a number: " + s);
    }
    return Ok(std::stoi(s));
}

Result<int, std::string> positive(int x) {
    if (x <= 0) {
        return Err(std::to_string(x) + " is not positive");
    }
    return Ok(x);
}

Result<int, std::string> halve(int x) {
    if (x % 2 != 0) {
        return Err(std::to_string(x) + " is odd");
    }
    return Ok(x / 2);
}

/** @brief Parses, checks and halves `input`, falling back to 1 for odd numbers and logging errors. */
std::string process(const std::string& input) {
    return parse(input)
        .and_then(positive)
        .and_then(halve)
        .or_else([](const std::string& e) {
            return e.ends_with("is odd") ? Result<int, std::string>(Ok(1)) : Result<int, std::string>(Err(e));
        })
        .inspect_err([&](const std::string& e) { std::printf("  (%s rejected: %s)\n", input.c_str(), e.c_str()); })
        .transform([](int x) { return x * 10; })
        .map_or(std::string("n/a"), [](int x) { return std::to_string(x); });
}

} // namespace

int main() {
    bool ok = true;
    for (const auto& [input, expected] : {std::pair<std::string, std::string>{"8", "40"},
                                          {"7", "10"},
                                          {"-4", "n/a"},
                                          {"x", "n/a"}}) {
        const std::string got = process(input);
        std::printf("%s -> %s\n", input.c_str(), got.c_str());
        ok = ok && got == expected;
    }
    return ok ? EXIT_SUCCESS : EXIT_FAILURE;
}
