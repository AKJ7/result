// Combining Results: zip succeeds only if every input does.
//
//   cx run --example zip

#include <cstdio>
#include <string>

#include <result/result.hpp>

using result::Err;
using result::Ok;
using result::Result;

int main() {
    Result<std::string, std::string> host = Ok(std::string("localhost"));
    Result<int, std::string> port = Ok(8080);
    Result<int, std::string> missing = Err(std::string("port is not set"));

    auto [h, p] = result::zip(host, port).unwrap();
    std::printf("%s:%d\n", h.c_str(), p);
    std::printf("%s\n", result::zip(host, missing).unwrap_err().c_str());
}
