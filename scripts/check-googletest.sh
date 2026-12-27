#!/usr/bin/env bash
# Builds and runs the tests of <result/testing.hpp> with the oldest GoogleTest it supports, 1.12.0
# (the rest of the test suite uses a newer one). Downloads it into target/ on the first run.
#
#   scripts/check-googletest.sh                 with $CXX (default g++)
#   scripts/check-googletest.sh --fetch         only download it, and print where it is

set -euo pipefail

cd "$(dirname "$0")/.."

version=1.12.0
gtest=$PWD/target/googletest-$version
if [[ ! -e "$gtest/googletest/include/gtest/gtest.h" ]]; then
    rm -rf "$gtest"
    git -c advice.detachedHead=false clone -q --depth 1 --branch "release-$version" \
        https://github.com/google/googletest "$gtest"
fi
if [[ "${1:-}" == --fetch ]]; then
    echo "$gtest"
    exit 0
fi

cxx=${CXX:-g++}
out=target/googletest-check/$(basename "$cxx")
mkdir -p "$out"
flags=(-std=c++20 -pthread -isystem "$gtest/googletest/include" -isystem "$gtest/googlemock/include")

# Compiles everything at once, then waits for each job so that a failure isn't lost.
jobs=()
"$cxx" "${flags[@]}" -I"$gtest/googletest" -c "$gtest/googletest/src/gtest-all.cc" -o "$out/gtest.o" &
jobs+=($!)
"$cxx" "${flags[@]}" -I"$gtest/googlemock" -c "$gtest/googlemock/src/gmock-all.cc" -o "$out/gmock.o" &
jobs+=($!)
"$cxx" "${flags[@]}" -c "$gtest/googlemock/src/gmock_main.cc" -o "$out/main.o" &
jobs+=($!)
tests=(testing testing_matchers testing_minimal)
for t in "${tests[@]}"; do
    "$cxx" "${flags[@]}" -Wall -Wextra -Werror -Iinclude -Itests -c "tests/$t.cpp" -o "$out/$t.o" &
    jobs+=($!)
done
for job in "${jobs[@]}"; do
    wait "$job" || { echo "error: <result/testing.hpp> doesn't build with GoogleTest $version ($cxx)" >&2; exit 1; }
done

for t in "${tests[@]}"; do
    "$cxx" -pthread "$out/$t.o" "$out/gtest.o" "$out/gmock.o" "$out/main.o" -o "$out/$t"
    "$out/$t" --gtest_brief=1
done
echo "googletest $version: ok"
