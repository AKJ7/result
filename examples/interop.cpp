// The boundaries of a program: errno, std::from_chars, exceptions and std::optional, all turned
// into Results, and back into an exception where an API needs one.
//
//   cx run --example interop

#include <charconv>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <system_error>

#include <result/result.hpp>

using result::Err;
using result::Ok;
using result::Result;

namespace {

/** @brief A C API: errno and a null pointer. */
Result<std::FILE*, std::error_code> open_file(const char* path) { return result::from_errno(std::fopen(path, "r")); }

/** @brief std::from_chars: an errc, converted to std::error_code on the way out. */
Result<int, std::error_code> to_int(const std::string& s) {
    int value = 0;
    RESULT_TRY_ASSIGN(const char* end, result::from_errc(std::from_chars(s.data(), s.data() + s.size(), value)));
    if (end != s.data() + s.size()) {
        return Err(std::make_error_code(std::errc::invalid_argument));
    }
    return Ok(value);
}

/** @brief A throwing library function. */
int strict_parse(const std::string& s) {
    if (s.empty()) {
        throw std::invalid_argument("empty input");
    }
    return std::stoi(s);
}

/** @brief An optional from a lookup. */
std::optional<std::string> env(const std::map<std::string, std::string>& vars, const std::string& key) {
    auto it = vars.find(key);
    return it == vars.end() ? std::nullopt : std::optional<std::string>(it->second);
}

} // namespace

int main() {
    auto missing = open_file("/nonexistent/config");
    std::printf("open:         %s\n", std::format("{}", missing.transform([](std::FILE*) { return 0; })).c_str());

    std::printf("to_int(\"12\"):  %s\n", std::format("{}", to_int("12")).c_str());
    std::printf("to_int(\"1x\"):  %s\n", std::format("{}", to_int("1x").transform_error([](auto e) { return e.message(); })).c_str());

    auto caught = result::try_call<std::invalid_argument>(strict_parse, std::string());
    std::printf("try_call:     %s\n", std::format("{}", caught).c_str());

    const std::map<std::string, std::string> vars = {{"PORT", "8080"}};
    auto port = result::ok_or(env(vars, "PORT"), std::string("PORT is not set")).and_then([](const std::string& s) {
        return to_int(s).transform_error([](std::error_code e) { return e.message(); });
    });
    std::printf("PORT:         %s\n", std::format("{}", port).c_str());

    bool threw = false;
    try {
        (void)to_int("nope").unwrap_or_throw();
    } catch (const std::system_error& e) {
        threw = true;
        std::printf("rethrown:     %s\n", e.what());
    }

    const bool ok = !missing.has_value() && to_int("12") == Ok(12) && !to_int("1x").has_value() && !caught.has_value() &&
                    port == Ok(8080) && threw;
    return ok ? EXIT_SUCCESS : EXIT_FAILURE;
}
