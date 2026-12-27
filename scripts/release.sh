#!/usr/bin/env bash
# Checks a release of `result` and, with --publish, publishes it and tags it.
#
#   scripts/release.sh                          every check, then `cx publish --dry-run`
#   scripts/release.sh --publish                ... then `cx publish` and `git tag vX.Y.Z`
#   scripts/release.sh --publish --index DIR    publish into a static index instead
#   scripts/release.sh --publish --registry N   publish to a named registry
#
# Stops at the first failure. Steps:
#   1. the working tree is clean, the version is new, CHANGELOG.md has an entry for it, and the
#      vcpkg and mcpp manifests carry it;
#   2. the test matrix: GCC and Clang, each in debug, release, asan and cxx23, warnings as errors;
#   3. the examples build and exit with 0, and the benchmarks build;
#   4. the consumer project (consumer/) builds and runs;
#   5. the headers in other configurations and their include cost (scripts/check-headers.sh),
#      the GDB printers (scripts/check-debuggers.sh) and the module (scripts/check-module.sh),
#      and <result/testing.hpp> with the oldest GoogleTest (scripts/check-googletest.sh), with GCC
#      and Clang;
#   6. `cx doc` has no warnings;
#   7. the API is compatible with the last tagged release (scripts/check-semver.sh);
#   8. `cx publish --dry-run`, then with --publish: `cx publish` and the git tag. Without a registry,
#      the dry run uses the index that step 7 made; --publish needs one, and step 1 checks it.

set -euo pipefail

cd "$(dirname "$0")/.."

publish=false
registry_args=()
while [[ $# -gt 0 ]]; do
    case "$1" in
    --publish) publish=true ;;
    --index | --registry)
        registry_args+=("$1" "$2")
        shift
        ;;
    -h | --help)
        sed -n '2,22p' "$0" | sed 's/^# \{0,1\}//'
        exit 0
        ;;
    *)
        echo "error: unknown argument $1" >&2
        exit 2
        ;;
    esac
    shift
done

step() { printf '\n\033[1m==> %s\033[0m\n' "$*"; }
fail() {
    echo "error: $*" >&2
    exit 1
}

version=$(sed -n 's/^version = "\(.*\)"/\1/p' cx.toml | head -1)
[[ -n "$version" ]] || fail "no version in cx.toml"

step "release $version: checking the working tree"
[[ -z "$(git status --porcelain)" ]] || fail "the working tree has uncommitted changes"
! git rev-parse -q --verify "refs/tags/v$version" >/dev/null || fail "tag v$version exists already: bump the version"
grep -q "^## \[\?$version\]\?" CHANGELOG.md || fail "CHANGELOG.md has no '## $version' section"
for manifest in vcpkg.json ports/result/vcpkg.json; do
    grep -q "\"version\": \"$version\"" "$manifest" || fail "$manifest doesn't have version $version"
done
grep -q "^version *= \"$version\"" mcpp.toml || fail "mcpp.toml doesn't have version $version"
if ! registry_log=$(cx publish "${registry_args[@]}" --dry-run --no-verify --no-semver-check 2>&1); then
    if ! $publish && grep -q "no package registry is configured" <<<"$registry_log"; then
        registry_args=(--index target/semver/index)
    else
        echo "$registry_log" >&2
        fail "cx can't publish this package"
    fi
fi

for cxx in g++ clang++; do
    for profile in debug release asan cxx23; do
        step "tests: $cxx, $profile"
        args=()
        case "$profile" in
        debug) ;;
        release) args=(--release) ;;
        *) args=(--profile "$profile") ;;
        esac
        CXX=$cxx cx test "${args[@]}" --deny-warnings
    done
done

step "examples"
cx build --examples --deny-warnings
for example in examples/*.cpp; do
    name=$(basename "$example" .cpp)
    [[ "$name" == main ]] && continue
    "target/debug/examples/$name" >/dev/null || fail "example $name failed"
done
target/debug/examples/main 3 4 >/dev/null || fail "example main failed"
if target/debug/examples/main 3 x 2>/dev/null; then fail "example main should fail on bad input"; fi

step "benchmarks build"
cx bench -- --benchmark_min_time=0.001s >/dev/null

step "consumer project"
(cd consumer && cx run -q)

for cxx in g++ clang++; do
    step "headers, debuggers, module and GoogleTest: $cxx"
    CXX=$cxx scripts/check-headers.sh
    CXX=$cxx scripts/check-debuggers.sh
    rm -rf target/module-check
    CXX=$cxx scripts/check-module.sh
    CXX=$cxx scripts/check-googletest.sh
done

step "documentation"
doc_log=$(cx doc --no-deps 2>&1)
if grep -q warning <<<"$doc_log"; then
    grep warning <<<"$doc_log" >&2
    fail "cx doc has warnings"
fi

step "semver check"
scripts/check-semver.sh

step "publish (dry run)"
# Without its own API check: the step above did it, without cx's false alarm about lambdas.
cx publish "${registry_args[@]}" --dry-run --no-semver-check

if $publish; then
    step "publish"
    cx publish "${registry_args[@]}" --no-semver-check
    git tag -a "v$version" -m "result $version"
    echo "tagged v$version; push it with: git push origin v$version"
else
    echo
    echo "all checks passed; run with --publish to publish $version"
fi
