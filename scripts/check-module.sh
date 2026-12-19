#!/usr/bin/env bash
# Checks modules/result.cppm: generates a small cx project in target/module-check that copies the
# module into its src/, imports it, uses the macros, formatting, hashing and a coroutine, and runs.
# Needs what cx needs for modules: CMake 3.28+, Ninja, and GCC 14+, Clang 17+ or MSVC 17.4+.
#
#   scripts/check-module.sh            with $CXX

set -euo pipefail

cd "$(dirname "$0")/.."
root=$(pwd)
dir=target/module-check
rm -rf "$dir"
mkdir -p "$dir/src"

cat >"$dir/cx.toml" <<TOML
[package]
name = "result-module-check"
version = "0.0.0"
language = "c++"
standard = 20

[dependencies]
result = { path = "$root" }
TOML

cp modules/result.cppm "$dir/src/result.cppm"

cat >"$dir/src/main.cpp" <<'CPP'
#include <coroutine>
#include <cstdio>
#include <format>
#include <string>
#include <unordered_set>

import result;
#include <result/macros.hpp>

using result::Err;
using result::Ok;
using result::Result;

namespace {

Result<int, std::string> parse(const std::string& s) {
    if (s.empty()) {
        return Err(std::string("empty"));
    }
    return Ok(static_cast<int>(s.size()));
}

Result<int, result::Error> twice(const std::string& s) {
    RESULT_TRY_ASSIGN(int n, parse(s).context("parsing"));
    RESULT_ENSURE(n < 10, "too long: {}", n);
    return Ok(2 * n);
}

result::Option<int> half(int x) {
    if (x % 2 != 0) {
        return result::None;
    }
    return result::Some(x / 2);
}

result::Option<int> quarter(int x) {
    int h = co_await half(x);
    co_return co_await half(h);
}

} // namespace

int main() {
    std::unordered_set<Result<int, int>> set{Ok(1), Err(1)};
    const std::string text = std::format("{} {} {} {} {}", twice("abc"), twice("").unwrap_err(), quarter(8),
                                         quarter(6), set.size());
    std::puts(text.c_str());
    return text == "Ok(6) parsing: empty Some(2) None 2" ? 0 : 1;
}
CPP

(cd "$dir" && cx run -q)
echo "module: ok"
