// Changing the value with map, and the error with map_err, without unwrapping.
//
//   cx run --example map

#include <cstdio>
#include <string>

#include <result/result.hpp>

using result::Err;
using result::Ok;
using result::Result;

int main() {
    Result<int, int> ok = Ok(21);
    Result<int, int> err = Err(404);

    auto doubled = ok.map([](int x) { return x * 2; });                           // Ok(42)
    auto message = err.map_err([](int code) { return "HTTP " + std::to_string(code); }); // Err("HTTP 404")

    std::printf("%d\n", doubled.unwrap());
    std::printf("%s\n", message.unwrap_err().c_str());

    // map_or: a value in both cases.
    std::printf("%d %d\n", ok.map_or(0, [](int x) { return x + 1; }), err.map_or(0, [](int x) { return x + 1; }));
}
