// The basics: make an Ok or an Err, ask which one it is, get the value out.
//
//   cx run --example basics

#include <cstdio>
#include <string>

#include <result/result.hpp>

using result::Err;
using result::Ok;
using result::Result;

Result<int, std::string> parse_age(int raw) {
    if (raw < 0) {
        return Err(std::string("age can't be negative"));
    }
    return Ok(raw);
}

int main() {
    Result<int, std::string> good = parse_age(42);
    Result<int, std::string> bad = parse_age(-1);

    std::printf("good.has_value() = %d\n", good.has_value());
    std::printf("bad.has_value() = %d\n", bad.has_value());
    std::printf("good.value() = %d\n", good.value());
    std::printf("bad.value_or(0) = %d\n", bad.value_or(0));
    std::printf("bad.error() = %s\n", bad.error().c_str());
}
