#!/usr/bin/env bash
# Checks the GDB pretty-printers (tools/gdb/result_printers.py): builds tests/debuggers/printers.cpp,
# stops it in GDB with one value of each kind in scope, and compares what GDB prints with
# tests/debuggers/printers.expected. Skipped when GDB isn't installed.
#
#   scripts/check-debuggers.sh            with $CXX (default g++)

set -euo pipefail

cd "$(dirname "$0")/.."

if ! command -v gdb >/dev/null; then
    echo "gdb not found: skipped"
    exit 0
fi

out=target/debuggers
mkdir -p "$out"
"${CXX:-g++}" -std=c++20 -g -O0 -Iinclude tests/debuggers/printers.cpp -o "$out/printers"

names=$(sed -n 's/^\([a-z_]*\) = .*/\1/p' tests/debuggers/printers.expected)
commands=(-ex "source tools/gdb/result_printers.py" -ex "break inspect" -ex run -ex up)
for name in $names; do
    commands+=(-ex "printf \"$name = \"" -ex "output $name" -ex "echo \\n")
done

gdb -nx -batch "${commands[@]}" "$out/printers" 2>/dev/null |
    grep -E "^[a-z_]+ = " >"$out/printers.actual"

if ! diff -u tests/debuggers/printers.expected "$out/printers.actual"; then
    echo "error: the GDB printers' output changed" >&2
    exit 1
fi
echo "gdb printers: ok"
