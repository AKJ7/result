// Rust's ? operator: RESULT_TRY_ASSIGN returns the error early, or gives you the value.
//
//   cx run --example try

#include <cstdio>
#include <format>
#include <string>

#include <result/result.hpp>

using result::Err;
using result::Ok;
using result::Result;

Result<int, std::string> to_int(const std::string& s) {
    if (s.empty() || s.find_first_not_of("0123456789") != std::string::npos) {
        return Err("not a number: " + s);
    }
    return Ok(std::stoi(s));
}

Result<int, std::string> add(const std::string& a, const std::string& b) {
    RESULT_TRY_ASSIGN(int x, to_int(a)); // returns the Err if a isn't a number
    RESULT_TRY_ASSIGN(int y, to_int(b));
    return Ok(x + y);
}

int main() {
    std::printf("%s\n", std::format("{}", add("2", "3")).c_str());   // Ok(5)
    std::printf("%s\n", std::format("{}", add("2", "x")).c_str());   // Err("not a number: x")
}
