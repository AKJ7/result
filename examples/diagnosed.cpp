// Results with warnings: a config parser that keeps going past unknown and deprecated keys, steps
// chained after it with and_then, and the caller deciding what to do with the warnings: print
// them, or fail like -Werror.
//
//   cx run --example diagnosed

#include <charconv>
#include <cstdio>
#include <format>
#include <map>
#include <string>
#include <string_view>

#include <result/diagnosed.hpp>
#include <result/error.hpp>

using result::Diagnosed;
using result::Error;
using result::Ok;
using result::Result;
using result::Warnings;

namespace {

struct Config {
    std::string host;
    int port = 0;
};

using Table = std::map<std::string, std::string>;

Result<int, Error> parse_port(std::string_view text) {
    int port = 0;
    auto [end, ec] = std::from_chars(text.data(), text.data() + text.size(), port);
    if (ec != std::errc() || end != text.data() + text.size()) {
        return result::fail("port: not a number: `{}`", text);
    }
    return Ok(port);
}

// The macro form: Warnings collects, absorb keeps the warnings of each step, and on an error `?`
// returns them with it.
Diagnosed<Config, Error> parse_config(const Table& table) {
    Warnings<Error> warnings;
    Config config;
    for (const auto& [key, value] : table) {
        if (key == "host") {
            config.host = value;
        } else if (key == "port") {
            RESULT_TRY_ASSIGN(config.port, warnings.absorb(parse_port(value)));
        } else if (key == "hostname") {
            warnings.warn("`hostname` is deprecated: use `host`");
            config.host = value;
        } else {
            warnings.warn("unknown key `{}` (ignored)", key);
        }
    }
    if (config.port != 0 && config.port < 1024) {
        warnings.warn("port {} needs privileges", config.port);
    }
    return std::move(warnings).with_value(config);
}

// A next step that has warnings of its own: and_then puts them after parse_config's.
Diagnosed<std::string, Error> endpoint(const Config& config) {
    Warnings<Error> warnings;
    if (config.host.empty()) {
        return std::move(warnings).with_error(Error("no host"));
    }
    if (config.port == 80) {
        warnings.warn("port 80 is plain HTTP: prefer 443");
    }
    return std::move(warnings).with_value(std::format("{}:{}", config.host, config.port));
}

// A step without warnings returns a plain Result; and_then keeps the warnings it already has.
Result<std::string, Error> with_scheme(const std::string& address) { return Ok("http://" + address); }

// The coroutine form: each co_await keeps the warnings of what it awaits.
Diagnosed<std::string, Error> address(const Table& table) {
    co_await result::warning(Error("resolving the address"));
    Config config = co_await parse_config(table);
    co_return std::format("{}:{}", config.host, config.port);
}

} // namespace

int main() {
    const Table good{{"host", "example.org"}, {"port", "8080"}};
    const Table noisy{{"hostname", "example.org"}, {"port", "80"}, {"colour", "blue"}};
    const Table broken{{"colour", "blue"}, {"port", "eighty"}};

    // {} counts the warnings, {:#} lists them.
    std::printf("%s\n", std::format("{}", parse_config(good).transform(&Config::port)).c_str());
    std::printf("%s\n", std::format("{:#}", parse_config(noisy).transform(&Config::port)).c_str());
    std::printf("%s\n", std::format("{:#}", parse_config(broken).transform(&Config::port)).c_str());

    // report: hand each warning to a logger, then carry on with a plain Result.
    Result<Config, Error> config = parse_config(noisy).report([](const Error& w) { std::printf("warning: %s\n", w.to_string().c_str()); });
    std::printf("host: %s\n", config.value().host.c_str());

    // deny_warnings: warnings become the error, like -Werror.
    Result<Config, Error> strict = parse_config(noisy).deny_warnings();
    std::printf("strict: %s\n", std::format("{}", strict.error()).c_str());

    std::printf("%s\n", std::format("{:#}", address(good)).c_str());

    // and_then: each step's warnings come after the previous ones; an error stops the chain and
    // keeps the warnings so far.
    auto url = parse_config(noisy).and_then(endpoint).and_then(with_scheme);
    std::printf("%s\n", std::format("{:#}", url).c_str());
    auto no_url = parse_config(broken).and_then(endpoint).and_then(with_scheme);
    std::printf("%s\n", std::format("{:#}", no_url).c_str());

    const bool ok = parse_config(good).has_value() && !parse_config(good).has_warnings() &&
                    parse_config(noisy).warning_count() == 3 && !parse_config(broken).has_value() &&
                    parse_config(broken).warning_count() == 1 && address(good).value() == "example.org:8080" &&
                    address(good).warning_count() == 1 && url.value() == "http://example.org:80" &&
                    url.warning_count() == 4 && !no_url.has_value() && no_url.warning_count() == 1;
    return ok ? 0 : 1;
}
