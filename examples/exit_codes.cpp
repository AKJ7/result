// Exit codes from errors: result::BasicError<Kind>, exit_code_of and RESULT_MAIN.
//
//   cx run --example exit_codes                     exits with 0
//   cx run --example exit_codes -- --port 0         exits with 2 (a usage error)
//   cx run --example exit_codes -- --fetch          exits with 5 (a network error)

#include <cstdio>
#include <span>
#include <string>
#include <string_view>

#include <result/error.hpp>

namespace app {

enum class ErrorKind { Other, Usage, Network };

/** @brief Found by RESULT_MAIN through argument-dependent lookup: each kind's exit status. */
constexpr int exit_code_of(ErrorKind kind) {
    switch (kind) {
    case ErrorKind::Usage: return 2;
    case ErrorKind::Network: return 5;
    case ErrorKind::Other: break;
    }
    return 1;
}

using Error = result::BasicError<ErrorKind>;

} // namespace app

using result::Ok;
using result::Result;

Result<void, app::Error> fetch(std::string_view url) {
    return result::fail(app::ErrorKind::Network, "could not reach `{}`", url);
}

Result<void, app::Error> run(std::span<char*> args) {
    for (std::size_t i = 1; i < args.size(); ++i) {
        const std::string_view arg = args[i];
        if (arg == "--port") {
            const bool valid = i + 1 < args.size() && std::string_view(args[i + 1]) != "0";
            RESULT_ENSURE(valid, app::ErrorKind::Usage, "--port needs a port above 0");
            ++i;
        } else if (arg == "--fetch") {
            // The innermost kind wins: this stays a network error, with context added.
            RESULT_TRY_VOID(fetch("example.com").with_kind(app::ErrorKind::Other).context("failed to update"));
        }
    }
    std::puts("nothing went wrong");
    return Ok();
}

// On Err: prints "Error: " and the error's chain to stderr, and exits with exit_code_of(kind).
RESULT_MAIN(run)
