// Parsing a small "key = value" config with RESULT_TRY_ASSIGN, map_err and error conversion.
//
//   cx run --example parse_config

#include <cstdio>
#include <cstdlib>
#include <string>
#include <string_view>

#include <result/result.hpp>

using result::Err;
using result::Ok;
using result::Result;

namespace {

/** @brief What can go wrong while reading one field. */
struct FieldError {
    std::string field;
    std::string problem;
};

/** @brief What can go wrong while reading the whole config. */
struct ConfigError {
    std::string message;
    ConfigError(FieldError e) : message(e.field + ": " + e.problem) {} // NOLINT: converts like Rust's From
};

struct Config {
    std::string host;
    int port;
};

Result<std::string_view, FieldError> field(std::string_view text, std::string_view key) {
    const auto at = text.find(std::string(key) + " = ");
    if (at == std::string_view::npos) {
        return Err(FieldError{std::string(key), "missing"});
    }
    auto rest = text.substr(at + key.size() + 3);
    return Ok(rest.substr(0, rest.find('\n')));
}

Result<int, FieldError> port(std::string_view text) {
    RESULT_TRY_ASSIGN(std::string_view value, field(text, "port"));
    int n = 0;
    for (char c : value) {
        if (c < '0' || c > '9') {
            return Err(FieldError{"port", "not a number: " + std::string(value)});
        }
        n = n * 10 + (c - '0');
    }
    return Ok(n);
}

Result<Config, ConfigError> parse(std::string_view text) {
    RESULT_TRY_ASSIGN(std::string_view host, field(text, "host")); // FieldError becomes ConfigError
    RESULT_TRY_ASSIGN(int p, port(text));
    return Ok(Config{std::string(host), p});
}

} // namespace

int main() {
    const auto good = parse("host = example.org\nport = 8080\n");
    const auto bad = parse("host = example.org\nport = eighty\n");
    const auto missing = parse("port = 1\n");

    for (const auto* r : {&good, &bad, &missing}) {
        r->match([](const Config& c) { std::printf("ok: %s:%d\n", c.host.c_str(), c.port); },
                 [](const ConfigError& e) { std::printf("error: %s\n", e.message.c_str()); });
    }

    const bool expected = good.is_ok_and([](const Config& c) { return c.port == 8080; }) &&
                          bad.is_err_and([](const ConfigError& e) { return e.message == "port: not a number: eighty"; }) &&
                          missing.is_err_and([](const ConfigError& e) { return e.message == "host: missing"; });
    return expected ? EXIT_SUCCESS : EXIT_FAILURE;
}
