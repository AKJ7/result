// Rust's ? on more than Result: std::optional, std::expected (C++23) and your own types, through
// result::try_traits.
//
//   cx run --example try_anything

#include <cstdio>
#include <format>
#include <map>
#include <optional>
#include <string>

#include <result/result.hpp>

#if defined(__cpp_lib_expected)
#include <expected>
#endif

using result::Err;
using result::Ok;
using result::Result;

// --- std::optional: ? returns std::nullopt early ------------------------------------------------

std::optional<int> lookup(const std::map<std::string, int>& m, const std::string& key) {
    auto it = m.find(key);
    return it == m.end() ? std::nullopt : std::optional<int>(it->second);
}

std::optional<int> total(const std::map<std::string, int>& stock) {
    RESULT_TRY_ASSIGN(int apples, lookup(stock, "apples"));
    RESULT_TRY_ASSIGN(int pears, lookup(stock, "pears"));
    return apples + pears;
}

// --- a status-or-value type from another library ------------------------------------------------

struct Status {
    int code; // 0 means success
    std::string value;
};

template <>
struct result::try_traits<Status> {
    static bool is_break(const Status& s) { return s.code != 0; }
    static std::string continue_value(Status&& s) { return std::move(s.value); }
    static auto residual(Status&& s) { return result::Err(s.code); } // becomes the function's error
};

Status legacy_read(const std::string& name) {
    return name == "missing" ? Status{404, ""} : Status{0, "contents of " + name};
}

Result<std::size_t, int> read_length(const std::string& name) {
    RESULT_TRY_ASSIGN(std::string text, legacy_read(name)); // returns Err(404) early
    return Ok(text.size());
}

#if defined(__cpp_lib_expected)
// --- std::expected, without changing any types ---------------------------------------------------

std::expected<int, std::string> parse_digit(char c) {
    if (c < '0' || c > '9') {
        return std::unexpected(std::string("not a digit: ") + c);
    }
    return c - '0';
}

std::expected<int, std::string> two_digits(const std::string& s) {
    RESULT_TRY_ASSIGN(int tens, parse_digit(s.at(0))); // returns std::unexpected early
    RESULT_TRY_ASSIGN(int ones, parse_digit(s.at(1)));
    return tens * 10 + ones;
}
#endif

int main() {
    const std::map<std::string, int> stock{{"apples", 3}, {"pears", 4}};
    std::printf("total: %d\n", total(stock).value_or(-1)); // 7
    std::printf("%s %s\n", std::format("{}", read_length("notes.txt")).c_str(),
                std::format("{}", read_length("missing")).c_str()); // Ok(21) Err(404)
#if defined(__cpp_lib_expected)
    std::printf("%d %s\n", two_digits("42").value(), two_digits("4x").error().c_str()); // 42 not a digit: x
#else
    std::printf("(std::expected needs C++23: build with --profile cxx23)\n");
#endif
}
