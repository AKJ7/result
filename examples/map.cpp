// Changing the value with transform, and the error with transform_error, without taking it out.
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

    auto doubled = ok.transform([](int x) { return x * 2; });                           // Ok(42)
    auto message = err.transform_error([](int code) { return "HTTP " + std::to_string(code); }); // Err("HTTP 404")

    std::printf("%d\n", doubled.value());
    std::printf("%s\n", message.error().c_str());

    // map_or: a value in both cases.
    std::printf("%d %d\n", ok.map_or(0, [](int x) { return x + 1; }), err.map_or(0, [](int x) { return x + 1; }));
}
