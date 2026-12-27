#!/usr/bin/env bash
# Compares the public API with the last release (the newest v* tag), with `cx semver-check`: fails
# when a change needs a bigger version bump. Needs Clang and the git tags, but no registry: the
# tagged sources are published into a static index under target/semver/.
#
#   scripts/check-semver.sh
#
# Until the version in cx.toml is bumped, the API is checked as the next minor release.
#
# cx compares class templates, such as Result and Option, only by name: a member removed from one
# isn't noticed here. The test suite has to catch that.

set -euo pipefail

cd "$(dirname "$0")/.."
root=$PWD
fail() {
    echo "error: $*" >&2
    exit 1
}
version_of() { sed -n 's/^version = "\(.*\)"/\1/p' "$1/cx.toml" | head -1; }

if [[ -z "$(git tag --list 'v*')" ]]; then
    [[ "$(git rev-parse --is-shallow-repository)" == false ]] || fail "no tags in this shallow clone: fetch them"
    echo "semver: no release to compare with: skipped"
    exit 0
fi
tag=$(git describe --tags --abbrev=0 --match 'v*') || fail "no v* tag is an ancestor of HEAD"

work=$root/target/semver
rm -rf "$work"
mkdir -p "$work/baseline" "$work/current" "$work/index"
echo 'dl = "archives/{name}-{version}.tar.gz"' >"$work/index/config.toml"

git archive "$tag" | tar -x -C "$work/baseline"
(cd "$work/baseline" && cx publish -q --index "$work/index" --no-verify --no-semver-check)

# The working tree, in a copy, so that the version can be changed.
cp -r cx.toml include "$work/current/"
baseline=$(version_of "$work/baseline")
version=$(version_of "$work/current")
IFS=. read -r major minor _ <<<"$baseline"
if [[ "$version" == "$baseline" ]]; then
    version=$major.$((minor + 1)).0
    sed -i.bak "s/^version = \"$baseline\"/version = \"$version\"/" "$work/current/cx.toml"
fi

# cx compiles every public header, and <result/testing.hpp> needs GoogleTest's.
gtest=$(scripts/check-googletest.sh --fetch)
export CPLUS_INCLUDE_PATH=$gtest/googletest/include:$gtest/googlemock/include${CPLUS_INCLUDE_PATH:+:$CPLUS_INCLUDE_PATH}

if log=$(cd "$work/current" && cx semver-check --index "$work/index" --color never 2>&1); then
    echo "$log"
    echo "semver: ok"
    exit 0
fi
echo "$log"
grep -q "has breaking changes for a" <<<"$log" || fail "cx semver-check failed"

# cx 1.5.0 spells the type of a lambda with the path and line of its source, so a function that
# returns one (result::context) always counts as changed. Drop the changes that are only that.
changes=$(grep -E '^ *(removed|changed|added): ' <<<"$log" |
    sed -E 's/\(lambda at [^()]*\)/(lambda)/g' |
    grep -vE 'is now `(.*)` \(was `\1`\)' || true)
# A patch release can't add anything either.
[[ "$version" == "$major.$minor."* ]] || changes=$(grep -vE '^ *added: ' <<<"$changes" || true)
[[ -z "$changes" ]] || fail "the API of $version isn't compatible with $baseline:
$changes"
echo "semver: ok (the only changes reported as breaking are the paths of lambdas)"
