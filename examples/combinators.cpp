// Combinators that replace hand-written lambdas: and_also, ensure, recover<T>, and_then_some,
// first_ok and with_ec.
//
//   cx run --example combinators

#include <cstdio>
#include <filesystem>
#include <format>
#include <map>
#include <optional>
#include <ranges>
#include <string>
#include <vector>

#include <result/error.hpp>

using result::Error;
using result::Ok;
using result::Result;

struct Config {
    std::string name;
    int port = 0;
};

struct NotFound {
    std::string path;
};

template <>
struct std::formatter<NotFound> : std::formatter<std::string> {
    auto format(const NotFound& n, std::format_context& ctx) const {
        return std::formatter<std::string>::format(std::format("`{}` not found", n.path), ctx);
    }
};

Result<Config, Error> parse(const std::string& text) {
    if (text == "missing") {
        return result::Err(Error::from(NotFound{"cx.toml"}));
    }
    const auto colon = text.find(':');
    RESULT_ENSURE(colon != std::string::npos, "expected `name:port`, got `{}`", text);
    return Ok(Config{text.substr(0, colon), std::stoi(text.substr(colon + 1))});
}

Result<void, Error> validate(const Config& c) {
    RESULT_ENSURE(!c.name.empty(), "the name is empty");
    return Ok();
}

// A check that can fail (and_also), a condition (ensure), and one error handled (recover<T>), with
// every other error passed on untouched.
Result<Config, Error> load(const std::string& text) {
    return parse(text)
        .and_also(validate)
        .ensure([](const Config& c) { return c.port != 0; }, [] { return result::fail("the port must be set"); })
        .recover<NotFound>([] { return Config{"default", 8080}; });
}

int main() {
    for (const std::string text : {"web:80", "missing", ":80", "web:0", "web"}) {
        load(text).match([](const Config& c) { std::printf("ok:    %s on %d\n", c.name.c_str(), c.port); },
                         [](const Error& e) { std::printf("error: %s\n", e.to_string().c_str()); });
    }

    // A lookup that returns an optional, in the middle of a chain.
    const std::map<int, std::string> users{{1, "ada"}, {2, "linus"}};
    auto find = [&](int id) -> std::optional<std::string> {
        auto it = users.find(id);
        return it == users.end() ? std::nullopt : std::optional(it->second);
    };
    for (int id : {2, 7}) {
        Result<std::string, Error> name =
            Result<int, Error>(Ok(id)).and_then_some(find, [](int missing) { return result::fail("no user {}", missing); });
        std::printf("user %d: %s\n", id, name.is_ok() ? name.unwrap().c_str() : name.unwrap_err().to_string().c_str());
    }

    // The first candidate that works, or why each one didn't.
    const std::vector<std::string> candidates{"", "x", "api:9000"};
    auto first = result::first_ok(candidates | std::views::transform(parse)).map_err(Error::join);
    std::printf("first: %s\n", first.is_ok() ? first.unwrap().name.c_str() : first.unwrap_err().to_string().c_str());

    // <filesystem>'s std::error_code& out-parameter, as a Result.
    auto size = result::with_ec([](auto& ec) { return std::filesystem::file_size("/no/such/file", ec); })
                    .context("could not read the size");
    std::printf("size: %s\n", size.unwrap_err().to_string().c_str());
}
