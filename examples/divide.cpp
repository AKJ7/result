// A function that can fail, and `match` to handle both outcomes.
//
//   cx run --example divide

#include <cstdio>
#include <string>

#include <result/result.hpp>

using result::Err;
using result::Ok;
using result::Result;

Result<int, std::string> divide(int a, int b) {
    if (b == 0) {
        return Err(std::string("division by zero"));
    }
    return Ok(a / b);
}

int main() {
    for (int b : {2, 0}) {
        divide(10, b).match([&](int q) { std::printf("10 / %d = %d\n", b, q); },
                            [&](const std::string& e) { std::printf("10 / %d failed: %s\n", b, e.c_str()); });
    }
}
