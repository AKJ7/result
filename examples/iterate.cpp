// A Result is a range of zero or one value: loop over it, or keep only the Ok values of a list.
//
//   cx run --example iterate

#include <cstdio>
#include <ranges>
#include <string>
#include <vector>

#include <result/result.hpp>

using result::Err;
using result::Ok;
using result::Result;

int main() {
    Result<int, std::string> one = Ok(5);
    for (int v : one) {
        std::printf("the value is %d\n", v);
    }

    std::vector<Result<int, std::string>> results = {Ok(1), Err(std::string("bad")), Ok(3)};
    for (int v : results | std::views::join) { // skips the errors
        std::printf("ok: %d\n", v);
    }
}
