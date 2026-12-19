// Errors with context, like Rust's anyhow: result::Error, fail, RESULT_ENSURE and .context().
//
//   cx run --example errors

#include <cstdio>
#include <format>
#include <string>
#include <vector>

#include <result/error.hpp>

using result::Error;
using result::Ok;
using result::Result;

Result<int, std::string> to_int(const std::string& s) {
    if (s.empty() || s.find_first_not_of("0123456789") != std::string::npos) {
        return result::Err("not a number: " + s);
    }
    return Ok(std::stoi(s));
}

Result<int, Error> parse_port(const std::string& text) {
    RESULT_TRY_ASSIGN(int port, to_int(text)); // a std::string error converts to Error
    RESULT_ENSURE(port > 0 && port < 65536, "port {} is out of range", port);
    return Ok(port);
}

Result<int, Error> load(const std::string& name, const std::string& text) {
    return parse_port(text).with_context([&] { return std::format("failed to load `{}`", name); });
}

int main() {
    std::printf("%s\n", std::format("{}", load("a.toml", "8080")).c_str()); // Ok(8080)

    auto bad = load("b.toml", "0");
    std::printf("%s\n", std::format("{}", bad.unwrap_err()).c_str()); // failed to load `b.toml`: port 0 ...
    std::printf("%s\n", std::format("{:#}", bad.unwrap_err()).c_str()); // one message per line

    // Every error at once, merged into one Error.
    const std::vector<std::string> ports{"80", "x", "0"};
    std::vector<Result<int, Error>> parsed;
    for (const auto& p : ports) {
        parsed.push_back(parse_port(p));
    }
    auto all = result::collect_all<std::vector<int>>(parsed).map_err(Error::join);
    std::printf("%s\n", all.unwrap_err().to_string().c_str());
}
