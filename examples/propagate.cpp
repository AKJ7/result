// Returning a failed Result's error from a function with another value type, without a macro:
// std::move(r).propagate().
//
//   cx run --example propagate

#include <cstdio>
#include <format>
#include <string>
#include <vector>

#include <result/result.hpp>

using result::Err;
using result::Ok;
using result::Result;

Result<int, std::string> parse(const std::string& s) {
    if (s.empty() || s.find_first_not_of("0123456789") != std::string::npos) {
        return Err("not a number: " + s);
    }
    return Ok(std::stoi(s));
}

// A loop where a chain of and_then doesn't fit, and a macro isn't wanted.
Result<std::vector<int>, std::string> parse_all(const std::vector<std::string>& fields) {
    std::vector<int> out;
    for (const auto& field : fields) {
        auto n = parse(field);
        if (!n.has_value()) {
            return std::move(n).propagate(); // Err(error): converts to this function's Result
        }
        out.push_back(n.value());
    }
    return Ok(std::move(out));
}

int main() {
    std::printf("%s\n", std::format("{}", parse_all({"1", "2", "3"}).transform(&std::vector<int>::size)).c_str()); // Ok(3)
    std::printf("%s\n", std::format("{}", parse_all({"1", "x"}).transform(&std::vector<int>::size)).c_str());      // Err(..)
}
