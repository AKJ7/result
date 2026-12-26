#!/usr/bin/env bash
# Checks the public headers outside the test suite's usual configuration:
#
#   1. each public header compiles on its own, warning-free (-Wall -Wextra -Wpedantic -Werror);
#   2. tests/headers/smoke.cpp builds and runs in C++20 and C++23, with -fno-exceptions -fno-rtti,
#      with RESULT_NO_FORMAT, and without GNU statement expressions (as on MSVC);
#   3. <result/error.hpp> stops with its own #error under RESULT_NO_FORMAT, <result/testing.hpp>
#      with one when GoogleTest is missing, RESULT_TRY with a
#      clear static_assert without statement expressions, misused combinators (merge, with_ec,
#      recover<T>, and_also, ensure) with a static_assert that names them, and `?` that would drop
#      a Diagnosed's warnings with one that names the alternatives;
#   4. the include cost: the preprocessed size of the library's own code (not the standard
#      library's) in each header stays within 10% of scripts/include-budget.txt.
#      `--update-budget` records the current sizes.
#
#   scripts/check-headers.sh [--update-budget]      with $CXX (default g++)

set -euo pipefail

cd "$(dirname "$0")/.."

cxx=${CXX:-g++}
out=target/headers
mkdir -p "$out"
warn=(-Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow -Werror)
fail() {
    echo "error: $*" >&2
    exit 1
}

headers=(result.hpp option.hpp error.hpp coro.hpp macros.hpp lazy.hpp bracket.hpp diagnosed.hpp)

echo "== each header on its own ($cxx)"
for h in "${headers[@]}"; do
    for std in c++20 c++23; do
        echo "#include <result/$h>" | "$cxx" -std=$std -Iinclude "${warn[@]}" -x c++ -fsyntax-only - ||
            fail "<result/$h> doesn't compile on its own with -std=$std"
    done
done

echo "== smoke test in each configuration"
configs=(
    "c++20|"
    "c++23|"
    "c++20|-fno-exceptions -fno-rtti"
    "c++23|-fno-exceptions -fno-rtti"
    "c++20|-DRESULT_NO_FORMAT"
    "c++20|-DRESULT_HAS_STATEMENT_EXPRESSIONS=0"
)
i=0
for config in "${configs[@]}"; do
    std=${config%%|*}
    flags=${config#*|}
    i=$((i + 1))
    # shellcheck disable=SC2086
    "$cxx" -std=$std -Iinclude "${warn[@]}" $flags tests/headers/smoke.cpp -o "$out/smoke$i" ||
        fail "the smoke test doesn't build with -std=$std $flags"
    "$out/smoke$i" || fail "the smoke test failed with -std=$std $flags"
    echo "ok: -std=$std $flags"
done

echo "== diagnostics"
if msg=$(echo '#include <result/error.hpp>' | "$cxx" -std=c++20 -Iinclude -DRESULT_NO_FORMAT -x c++ -fsyntax-only - 2>&1); then
    fail "<result/error.hpp> compiled with RESULT_NO_FORMAT"
fi
grep -q "needs <format>" <<<"$msg" || fail "<result/error.hpp>'s RESULT_NO_FORMAT error is missing: $msg"
# <result/testing.hpp> needs GoogleTest, so the test suite compiles it (tests/testing*.cpp include it
# first); here it must say what is missing.
if ! echo '#include <gtest/gtest.h>' | "$cxx" -std=c++20 -x c++ -E - >/dev/null 2>&1; then
    if msg=$(echo '#include <result/testing.hpp>' | "$cxx" -std=c++20 -Iinclude -x c++ -fsyntax-only - 2>&1); then
        fail "<result/testing.hpp> compiled without GoogleTest"
    fi
    grep -q "needs GoogleTest" <<<"$msg" || fail "<result/testing.hpp>'s error about GoogleTest is missing: $msg"
fi
src='#include <result/result.hpp>
result::Result<int, int> f(result::Result<int, int> r) { return result::Ok(RESULT_TRY(r)); }'
if msg=$(echo "$src" | "$cxx" -std=c++20 -Iinclude -DRESULT_HAS_STATEMENT_EXPRESSIONS=0 -x c++ -fsyntax-only - 2>&1); then
    fail "RESULT_TRY compiled without statement expressions"
fi
grep -q "RESULT_TRY needs GNU statement expressions" <<<"$msg" || fail "RESULT_TRY's error message is missing: $msg"
# Each misuse must fail to compile with the message after the `|`.
misuses=(
    "auto x = result::Result<int, long>(result::Ok(1)).merge();|merge: needs a Result<T, T>"
    "auto x = result::with_ec([] { return 1; });|with_ec: the function must accept the error code"
    "auto x = result::Result<int, int>(result::Ok(1)).recover<int>([] { return 0; });|recover<X>: needs a Result<T, Error>"
    "auto x = result::Result<int, int>(result::Ok(1)).and_also([](int) { return 1; });|and_also: the function must return a Result"
    "auto x = result::Result<int, int>(result::Ok(1)).ensure([](int) { return 1; }, \"e\");|ensure: the error"
    "auto x = result::Result<int, int>(result::Ok(1)).and_then_some([](int) { return 1; }, 0);|and_then_some: the function must return"
)
for misuse in "${misuses[@]}"; do
    code=${misuse%%|*}
    expected=${misuse#*|}
    src="#include <result/result.hpp>
void f() { $code static_cast<void>(x); }"
    if msg=$(echo "$src" | "$cxx" -std=c++20 -Iinclude -x c++ -fsyntax-only - 2>&1); then
        fail "this misuse compiled: $code"
    fi
    grep -qF "$expected" <<<"$msg" || fail "the message for \`$code\` is missing \`$expected\`: $msg"
done
# `?` and co_await where they would drop a Diagnosed's warnings.
diagnosed_misuses=(
    "result::Diagnosed<int, int> f() { RESULT_TRY_ASSIGN(int x, d()); return result::Ok(x); }|use Warnings::absorb(d)"
    "result::Result<int, int> f() { result::Warnings<int> w; RESULT_TRY_ASSIGN(int x, w.absorb(d())); return result::Ok(x); }|drops the warnings in a function that returns a Result"
    "result::Result<int, int> f() { int x = co_await d(); co_return x; }|use Warnings::absorb(d)"
)
for misuse in "${diagnosed_misuses[@]}"; do
    code=${misuse%%|*}
    expected=${misuse#*|}
    src="#include <result/diagnosed.hpp>
result::Diagnosed<int, int> d();
$code"
    if msg=$(echo "$src" | "$cxx" -std=c++20 -Iinclude -x c++ -fsyntax-only - 2>&1); then
        fail "this misuse compiled: $code"
    fi
    grep -qF "$expected" <<<"$msg" || fail "the message for \`$code\` is missing \`$expected\`: $msg"
done
echo "ok"

echo "== include cost"
budget=scripts/include-budget.txt
update=false
[[ "${1:-}" == --update-budget ]] && update=true
$update && : >"$budget.new"
for variant in "result.hpp|" "result.hpp|-DRESULT_NO_FORMAT" "option.hpp|" "error.hpp|" "coro.hpp|" "lazy.hpp|" "bracket.hpp|" "diagnosed.hpp|"; do
    h=${variant%%|*}
    flags=${variant#*|}
    # shellcheck disable=SC2086
    # Only the library's own lines count, from the preprocessor's line markers, so the number
    # doesn't depend on the standard library.
    bytes=$(echo "#include <result/$h>" | "$cxx" -std=c++20 -Iinclude $flags -x c++ -E - |
        awk '/^# [0-9]+ "/ { ours = index($3, "include/result/") > 0; next } ours { n += length($0) + 1 } END { print n + 0 }')
    key="$h${flags:+ $flags}"
    if $update; then
        echo "$key|$bytes" >>"$budget.new"
        echo "$key: $bytes bytes"
        continue
    fi
    limit=$(grep -F "$key|" "$budget" | head -1 | cut -d'|' -f2 || true)
    [[ -n "$limit" ]] || fail "no budget for '$key' in $budget: run with --update-budget"
    max=$((limit + limit / 10))
    echo "$key: $bytes bytes (budget $limit, at most $max)"
    ((bytes <= max)) || fail "including <result/$h> $flags grew past its budget"
done
if $update; then
    {
        echo "# Preprocessed size in bytes of the library's own code in each header (scripts/check-headers.sh)."
        echo "# The check allows 10% more; record new sizes with scripts/check-headers.sh --update-budget."
        cat "$budget.new"
    } >"$budget"
    rm "$budget.new"
fi
echo "headers: ok"
