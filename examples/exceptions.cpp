// Calling code that throws, and getting a Result instead.
//
//   cx run --example exceptions

#include <cstdio>
#include <stdexcept>
#include <string>

#include <result/result.hpp>

int checked_stoi(const std::string& s) { return std::stoi(s); } // throws std::invalid_argument

int main() {
    auto good = result::try_call<std::invalid_argument>(checked_stoi, std::string("12"));
    auto bad = result::try_call<std::invalid_argument>(checked_stoi, std::string("twelve"));
    std::printf("%d\n", good.unwrap());
    std::printf("caught: %s\n", bad.unwrap_err().what());
}
