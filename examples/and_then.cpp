// Chaining steps that can each fail: and_then runs the next step only after a success.
//
//   cx run --example and_then

#include <cstdio>
#include <string>

#include <result/result.hpp>

using result::Err;
using result::Ok;
using result::Result;

Result<int, std::string> must_be_positive(int x) {
    if (x <= 0) {
        return Err(std::string("not positive"));
    }
    return Ok(x);
}

Result<int, std::string> must_be_even(int x) {
    if (x % 2 != 0) {
        return Err(std::string("not even"));
    }
    return Ok(x);
}

int main() {
    for (int x : {4, 3, -2}) {
        auto r = must_be_positive(x).and_then(must_be_even);
        std::printf("%d: %s\n", x, r.is_ok() ? "accepted" : r.unwrap_err().c_str());
    }
}
