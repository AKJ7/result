// Comparing and sorting Results: every Ok sorts before every Err.
//
//   cx run --example compare

#include <algorithm>
#include <cstdio>
#include <format>
#include <vector>

#include <result/result.hpp>

using result::Err;
using result::Ok;
using result::Result;

int main() {
    Result<int, int> r = Ok(3);
    std::printf("r == Ok(3): %d, r == Err(3): %d\n", r == Ok(3), r == Err(3));

    std::vector<Result<int, int>> list = {Err(1), Ok(9), Ok(2)};
    std::sort(list.begin(), list.end());
    for (const auto& item : list) {
        std::printf("%s ", std::format("{}", item).c_str());
    }
    std::printf("\n"); // Ok(2) Ok(9) Err(1)
}
