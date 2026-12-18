// In a function returning a Result, `co_await` works like Rust's `?`.
//
//   cx run --example coroutine

#include <cstdio>
#include <format>
#include <string>

#include <result/coro.hpp>

using result::Err;
using result::Ok;
using result::Result;

Result<int, std::string> half(int x) {
    if (x % 2 != 0) {
        return Err(std::to_string(x) + " is odd");
    }
    return Ok(x / 2);
}

Result<int, std::string> quarter(int x) {
    int h = co_await half(x); // returns the Err if x is odd
    co_return co_await half(h);
}

int main() {
    std::printf("%s\n", std::format("{}", quarter(20)).c_str()); // Ok(5)
    std::printf("%s\n", std::format("{}", quarter(6)).c_str());  // Err("3 is odd")
}
