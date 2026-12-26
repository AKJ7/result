// What value() or expect() does on an Err: it panics, which throws result::BadResultAccess by default.
//
//   cx run --example panic

#include <cstdio>
#include <string>

#include <result/result.hpp>

using result::Err;
using result::Result;

int main() {
    Result<int, std::string> r = Err(std::string("file not found"));
    try {
        int v = r.expect("the config file must exist");
        std::printf("%d\n", v);
    } catch (const result::BadResultAccess& e) {
        std::printf("panicked: %s\n", e.what());
    }
}
