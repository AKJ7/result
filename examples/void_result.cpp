// Result<void, E>: an operation that either succeeds with nothing to return, or fails.
//
//   cx run --example void_result

#include <cstdio>
#include <string>

#include <result/result.hpp>

using result::Err;
using result::Ok;
using result::Result;

Result<void, std::string> save(const std::string& name) {
    if (name.empty()) {
        return Err(std::string("empty file name"));
    }
    std::printf("saved %s\n", name.c_str());
    return Ok();
}

int main() {
    if (save("notes.txt").has_value()) {
        std::printf("first save worked\n");
    }
    // A Result can't be ignored by accident: discarding one is a compiler warning.
    Result<void, std::string> second = save("");
    if (!second.has_value()) {
        std::printf("second save failed: %s\n", second.error().c_str());
    }
}
