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

    std::printf("good.is_ok() = %d\n", good.is_ok());
    std::printf("bad.is_err() = %d\n", bad.is_err());
    std::printf("good.unwrap() = %d\n", good.unwrap());
    std::printf("bad.unwrap_or(0) = %d\n", bad.unwrap_or(0));
    std::printf("bad.unwrap_err() = %s\n", bad.unwrap_err().c_str());
}
