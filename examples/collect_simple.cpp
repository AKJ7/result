// Many Results into one: all the values, or the first error.
//
//   cx run --example collect_simple

#include <cstdio>
#include <vector>

#include <result/result.hpp>

using result::Err;
using result::Ok;
using result::Result;

int main() {
    std::vector<Result<int, int>> all_ok = {Ok(1), Ok(2), Ok(3)};
    std::vector<Result<int, int>> one_bad = {Ok(1), Err(99), Ok(3)};

    auto values = result::collect<std::vector<int>>(all_ok);
    std::printf("collected %zu values\n", values.unwrap().size());
    std::printf("first error: %d\n", result::collect<std::vector<int>>(one_bad).unwrap_err());
    std::printf("sum: %d\n", result::sum(all_ok).unwrap());
}
