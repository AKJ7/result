// A main that returns a Result, like Rust's `fn main() -> Result<(), E>`.
//
//   cx run --example main -- 3 4       prints 7, exits with 0
//   cx run --example main -- 3 x       prints `Error: "not a number: x"`, exits with 1

#include <cstdio>
#include <span>
#include <string>

#include <result/coro.hpp>
#include <result/result.hpp>

using result::Err;
using result::Ok;
using result::Result;

namespace {

Result<int, std::string> parse(const std::string& s) {
    if (s.empty() || s.find_first_not_of("0123456789") != std::string::npos) {
        return Err("not a number: " + s);
    }
    return Ok(std::stoi(s));
}

/** @brief The program, written as a coroutine: `co_await` is Rust's `?`. */
Result<void, std::string> run(std::span<char*> args) {
    if (args.size() != 3) {
        co_return Err(std::string("usage: main A B"));
    }
    const int a = co_await parse(args[1]);
    const int b = co_await parse(args[2]);
    std::printf("%d\n", a + b);
    co_return Ok();
}

} // namespace

RESULT_MAIN(run)
