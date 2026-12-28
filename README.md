<!--! \cond
-->
<h1 align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/assets/banner-dark.svg">
    <img src="docs/assets/banner-light.svg" alt="result" width="100%">
  </picture>
</h1>
<!--! \endcond
-->

<div align="center">

[![CI](https://github.com/AKJ7/result/actions/workflows/ci.yml/badge.svg?branch=main)](https://github.com/AKJ7/result/actions/workflows/ci.yml?query=branch%3Amain)
[![Release](https://img.shields.io/github/v/release/AKJ7/result)](https://github.com/AKJ7/result/releases/latest)
[![C++20 | 23](https://img.shields.io/badge/C%2B%2B-20%20%7C%2023-blue)](https://github.com/AKJ7/result#compilers-debuggers-and-modules)
[![License: MIT](https://img.shields.io/github/license/AKJ7/result)](LICENSE)

</div>

Error handling for C++20 with return values instead of exceptions. A function returns a
`Result<T, E>`: either its value or its error. The compiler warns when a caller ignores it, one
macro passes an error up, and steps chain without nested `if`s.

The library adds what `std::expected` leaves to you: early return on error, an error type that
carries context, an `Option`, collecting over ranges, and conversions to and from `std::expected`,
exceptions and error codes. It is header-only, has no dependencies, and works with cx, CMake, Conan,
vcpkg, xmake and mcpp.

```cpp
#include <result/result.hpp>

using result::Result, result::Ok, result::Err;

Result<int, std::string> parse_port(std::string_view s);

Result<Config, std::string> load(std::string_view text) {
    RESULT_TRY_ASSIGN(int port, parse_port(text));       // declares port, or returns the error
    return Ok(Config{port});
}

int port = parse_port(arg)
               .transform([](int p) { return p + 1; })
               .value_or(8080);
```

The design comes from Rust's `Result`, `Option` and `?`. You don't need to know Rust to use it: the
methods also have the names of `std::expected` and `std::optional`. If you do know it,
`docs/rust-to-cpp.md` lists the C++ form of every item.

## Features

- **A complete `Result`.** Transform it, chain it, inspect it, compare it, hash it, print it or loop
  over it, with `transform`, `and_then`, `or_else`, `value_or`, `inspect_err`, `match` and many more.
  `Result<void, E>` and `Result<T&, E>` work, also in `constexpr` code. Examples: `basics`, `map`,
  `and_then`.
- **Early return on error.** `RESULT_TRY_ASSIGN(auto x, f());` on every compiler, the expression
  `RESULT_TRY(f())` on GCC and Clang, and `co_await f()` in coroutines. They work on `Result`,
  `std::expected` (C++23), `std::optional`, `result::Option` and any type you describe with
  `result::try_traits`, and convert the error to the type your function returns. Examples: `try`,
  `coroutine`, `try_anything`, `propagate`.
- **Errors with context.** `result::Error` holds a chain of messages and where the error started, in
  one pointer. `fail("unknown flag `{}`", f)` makes one, with its format string checked at compile
  time; `RESULT_ENSURE(cond, ...)` returns one unless a condition holds; `r.context("...")` adds a
  message. Exceptions, `std::error_code` and formattable errors convert into it, and `{:#}` prints
  the whole chain. Examples: `errors`, `exit_codes`.
- **An `Option` with more than `std::optional`.** `result::Option<T>` adds `filter`, `zip`, `xor_`,
  `take_if`, `get_or_insert_with`, references (`Option<T&>`) and early return. It converts to and
  from `std::optional` and has its method names, so it can replace one. Example: `option_type`.
- **Ranges of results.** `result::collect<std::vector<T>>(range)` gives every value or the first
  error, and `sum` and `product` do the same for totals; `partition` separates the values from the
  errors. Examples: `collect_simple`, `collect`.
- **Every error at once.** `result::collect_all` and `result::zip_all` keep every error instead of
  the first, for validation, and `Error::join` merges them. Example: `validate`.
- **Fewer lambdas in chains.** `r.and_also(validate)`, `r.ensure(pred, err)`,
  `r.recover<NotFound>(f)`, `r.err_into<Error>()`, `r.and_then_some(lookup, err)`,
  `result::first_ok(candidates)`, `result::try_transform<C>(range, f)`, and
  `result::with_ec(f)` for `<filesystem>`'s `std::error_code&` out-parameters. Example:
  `combinators`.
- **Releases that can fail.** `result::bracket(acquire, use, release)` always releases and reports
  a failed release (a `close` that hits a full disk) without hiding the error of the work;
  `result::finally(f)` is a scope guard whose release returns a `Result`. Example: `write_file`.
- **Results with warnings.** `result::Diagnosed<T, E>` is a `Result` with a list of warnings, for
  work that succeeded (or failed) with something to say. `result::Warnings` collects them in a
  function, `absorb` keeps them through `RESULT_TRY_ASSIGN` and `co_await` keeps them by itself;
  `report(f)` hands them to a logger and `deny_warnings()` turns them into an error. Example:
  `diagnosed`.
- **Deferred work.** `result::lazy(f)` composes a step without running it, then `retry`s it with a
  backoff, or `memoize`s it so it runs once (and again after an error), also across threads.
  Example: `retry`.
- **`main` and exit codes.** `RESULT_MAIN(run)` defines a `main` that calls `run`, prints its
  error and exits with 1. `BasicError<Kind>` gives errors a kind (the innermost one wins), and
  `exit_code_of(kind)` or a `result::termination<E>` specialization turns it into the exit status.
  Example: `exit_codes`.
- **Interop.** `std::expected` (C++23) both ways and its method names, exceptions
  (`result::try_call`, `r.unwrap_or_throw()`), `errno` and `std::errc` (`result::from_errno`,
  `result::from_errc(std::from_chars(...))`). Examples: `interop`, `exceptions`, `optional`.
- **Small and fast.** `RESULT_TRY_ASSIGN` costs the same as hand-written error codes, `and_then` the
  same as `std::expected`'s, and both far less than exceptions once errors happen (see Benchmarks
  below).
  `Option<T&>` is one pointer, and `result::niche_traits` makes `Option<T>` and
  `Result<void, E>` as small as `T` and `E`, by using a value that `T` never has. Example: `niche`.
- **Formatting.** `std::format("{}", r)`, `std::cout << r` and their wide versions print `Ok(3)`,
  `Err("boom")`, `Some(3)`, `None`. Examples: `basics`, `wide_format`.
- **Test helpers.** `<result/testing.hpp>` has GoogleTest assertions that print the error
  (`RESULT_EXPECT_OK(f())`, `RESULT_ASSERT_OK_AND_ASSIGN(auto x, f())`) and, for GoogleMock's
  `EXPECT_THAT`, the matchers `IsOk(m)`, `IsErr(m)`, `IsSome(m)`, `HasMessage(m)`, `HasKind(k)` and
  `HasContext(m)` in `result::matchers`. Only tests include it, so the library needs no GoogleTest.
  Example: `testing`.
- **Tooling.** Debugger views for GDB, LLDB and Visual Studio; Clang `-Wdangling` warnings for
  references into temporaries; and `import result;` as a C++20 module (see below).

## Usage

```toml
[dependencies]
result = "^1"
```

- Include `<result/result.hpp>`, and `<result/option.hpp>`, `<result/error.hpp>`,
  `<result/coro.hpp>`, `<result/bracket.hpp>`, `<result/lazy.hpp>` or `<result/diagnosed.hpp>`
  for those parts, and `<result/testing.hpp>` in tests.
- Make values with `Ok(x)`, `Ok()` (for `Result<void, E>`) and `Err(e)`. A bare value doesn't
  convert, so `Result<int, int>` is never ambiguous.
- Many methods have two names: the standard library's (`value`, `transform`, `value_or`) and Rust's
  (`unwrap`, `map`, `unwrap_or`). Use either. `and_`, `or_` and `xor_` end in an underscore because
  the plain words are C++ keywords.
- On a temporary (or `std::move(r)`) methods move the payload out; on a named `Result` they pass
  it by reference and leave the `Result` unchanged. `r.as_ref()` borrows explicitly.
- Calling `value()` or `expect` on an error is a bug in the caller, and panics with the error's text
  and the caller's location: by default it throws `result::BadResultAccess`, or prints and aborts without exceptions (`RESULT_NO_EXCEPTIONS`).
  `result::set_panic_handler` installs your own.
- Members that only copy, move or compare payloads (`ok`, `value_or`, `and_`, `==`, the
  constructors, ...) are `noexcept` whenever those operations are, so `Result<int, Code>` and
  `Option<int>` never throw. Members that can panic (`value`, `expect`, `operator*`, ...) are
  never `noexcept`, as a panic throws.
- `#define RESULT_NO_FORMAT` leaves `<format>` out, which cuts the include cost by about a third
  (not with `<result/error.hpp>`).
- Coming from `std::expected`? Read `docs/from-expected.md`.

### Without cx

The library is header-only: any build that puts `include/` on the include path and compiles as
C++20 can use it. The repository also carries the configuration of other build systems, each
described in `docs/build-systems.md`:

| Build system | Use it with |
| --- | --- |
| CMake 3.23+ | `find_package(result CONFIG REQUIRED)`, `FetchContent` or `add_subdirectory`; link `result::result` |
| Conan 2 | `conan create .`, then `requires("result/1.6.0")` |
| vcpkg | `vcpkg install result --overlay-ports=<checkout>/ports` |
| xmake | `includes("<checkout>")` and `add_deps("result")` |
| mcpp | `mcpp add akj7.result@1.5.0` (from the mcpp index), then `import result;` |

#### CMake example

`CMakeLists.txt` downloads the library and links it; nothing has to be installed first:

```cmake
cmake_minimum_required(VERSION 3.23)
project(app LANGUAGES CXX)

include(FetchContent)
FetchContent_Declare(result
  GIT_REPOSITORY https://github.com/AKJ7/result
  GIT_TAG v1.6.0)
FetchContent_MakeAvailable(result)

add_executable(app main.cpp)
target_link_libraries(app PRIVATE result::result)   # also requires C++20
```

`main.cpp`:

```cpp
#include <iostream>
#include <string>

#include <result/result.hpp>

using result::Result, result::Ok, result::Err;

Result<int, std::string> divide(int a, int b) {
    if (b == 0) return Err(std::string("division by zero"));
    return Ok(a / b);
}

int main() {
    std::cout << divide(12, 3) << '\n';               // Ok(4)
    std::cout << divide(1, 0).value_or(-1) << '\n';   // -1
}
```

```console
$ cmake -B build && cmake --build build
$ ./build/app
```

With an installed copy, replace the three `FetchContent` commands with
`find_package(result 1 CONFIG REQUIRED)`.

## Compilers, debuggers and modules

- **Compilers:** CI tests every change with GCC 13 and 14, Clang 18 and 20 (with libstdc++) and
  Apple Clang (with libc++), in C++20 and C++23, with AddressSanitizer and UBSan, and the
  maintainer's machine adds GCC 15 and Clang 21. GCC 13 and Clang 18 are the oldest supported. The
  `std::expected` interop needs C++23 and a standard library that has it (not Clang 18 with
  libstdc++). CI also tests every change with MSVC (Visual Studio 2026), in C++20.
- **`RESULT_TRY`**, the form that is an expression, needs GCC or Clang; elsewhere it is a compile
  error that names `RESULT_TRY_ASSIGN`, `RESULT_TRY_VOID` and `co_await`, which work everywhere.
- **Debuggers:** `tools/gdb/result_printers.py`, `tools/lldb/result_formatters.py` and
  `tools/natvis/result.natvis` show a `Result` as `Ok(3)`, an `Option` as `Some(3)`, an
  `Error` as `Error("outer: inner")` and a `Diagnosed` as `Ok(3) [2 warnings]`, with its warnings
  when expanded. Load them with `source <path>` in `~/.gdbinit`,
  `command script import <path>` in `~/.lldbinit`, or by adding the `.natvis` file to a Visual
  Studio project.
- **Lifetimes:** Clang's `-Wdangling` warns when a reference into a temporary outlives it, as in
  `std::string_view m = make_error().message();`.
- **Modules:** `modules/result.cppm` is the library as `import result;` (GCC 15 or Clang 20 and
  newer; GCC 14's experimental module support can't build it). Add it to your build as
  a module interface unit (with cx, copy it into your package's `src/`; with mcpp, it is the
  package; with CMake, see `docs/build-systems.md`), and include `<result/macros.hpp>` after the
  import for the macros (and `<coroutine>` before it for `co_await`).

## Examples

Each is one small program; run it with `cx run --example <name>`.

| Example | Shows |
| --- | --- |
| `basics` | `Ok`, `Err`, `has_value`, `value`, `value_or`, `error` |
| `divide` | a function that can fail, and `match` |
| `map` | `transform`, `transform_error`, `map_or` |
| `and_then` | chaining steps that can fail |
| `try` | `RESULT_TRY_ASSIGN`: returning early on an error |
| `void_result` | `Result<void, E>` |
| `optional` | `ok()`, `err()`, `result::ok_or` |
| `references` | `as_ref()` and `Result<T&, E>` |
| `iterate` | a `Result` as a range; keeping the `Ok` values of a list |
| `collect_simple` | `result::collect` and `result::sum` |
| `zip` | combining results with `result::zip` |
| `compare` | `==` and sorting |
| `panic` | what a failed `expect` does |
| `exceptions` | `result::try_call` around throwing code |
| `coroutine` | `co_await` as an early return |
| `option_type` | `result::Option`, `Some`, `None`, and early return with an `Option` |
| `errors` | `result::Error`: `fail`, `RESULT_ENSURE`, `.context()`, `collect_all` |
| `try_anything` | `RESULT_TRY_ASSIGN` on `std::optional`, `std::expected` (with `--profile cxx23`) and a type of your own |
| `propagate` | `std::move(r).propagate()`: returning an error without a macro |
| `validate` | every problem at once: `zip_all`, `collect_all`, `Error::join` |
| `combinators` | `and_also`, `ensure`, `recover<T>`, `and_then_some`, `first_ok`, `with_ec` |
| `write_file` | `result::bracket`: an atomic write that reports a failed `close` and cleans up |
| `retry` | `result::lazy`: a flaky step retried with a backoff, and a memoised config |
| `diagnosed` | `result::Diagnosed`: a config parser that warns and keeps going; `report` and `deny_warnings` |
| `testing` | `<result/testing.hpp>`: assertions that print the error, and matchers for `EXPECT_THAT` |
| `exit_codes` | `BasicError<Kind>`, `exit_code_of` and `RESULT_MAIN`: `cx run --example exit_codes -- --fetch` |
| `niche` | `niche_traits`: `Option<T>` and `Result<void, E>` without a flag |
| `wide_format` | `std::format(L"{}", r)` and `std::wcout << r` |
| `chain`, `parse_config`, `collect`, `interop` | longer programs that combine the above |
| `main` | `RESULT_MAIN`: `cx run --example main -- 3 4` |

## Benchmarks

`cx bench --profile release-cxx23` runs three Google Benchmark programs in `benches/`; the rows
not marked C++23 measure the same with `--profile release`. The numbers below are nanoseconds,
**GCC 15.2 / Clang 21.1**, on an Intel Core Ultra 5 226V under Linux, measured on 2026-12-28
with each benchmark pinned to one core (`taskset -c 2`), median of 9 runs of 0.1 s in random order.
The arguments are the share of inputs that fail. Lower is better; differences under about 5% are noise.

**Error handling styles** (`benches/runtime.cpp`): parse two numbers and add them, per call.

| Style | 0% fail | 1% fail | 50% fail |
| --- | --- | --- | --- |
| Error codes (`bool` + out parameter) | 5.4 / 4.5 | 5.6 / 4.4 | 3.3 / 2.7 |
| `Result`, `RESULT_TRY_ASSIGN` | 5.4 / 4.5 | 5.6 / 4.4 | 3.3 / 2.7 |
| `Result`, `and_then` | 5.4 / 5.0 | 5.6 / 4.9 | 3.2 / 3.0 |
| `Result`, `co_await` | 10.5 / 8.1 | 10.7 / 8.1 | 8.7 / 8.2 |
| `std::expected`, `and_then` (C++23) | 5.4 / 5.2 | 5.6 / 4.9 | 3.2 / 3.0 |
| Exceptions | 4.7 / 4.9 | 11.8 / 11.0 | 448.6 / 366.0 |

- `RESULT_TRY_ASSIGN` costs the same as error codes, with both compilers. `and_then` costs the same as
  `std::expected`'s `and_then`; with Clang, both chains cost 10% to 14% more than it.
- `co_await` costs about twice as much as `RESULT_TRY_ASSIGN`: each call is a coroutine, with a
  frame. Frames are recycled per thread, so a call doesn't reach the heap, but the coroutine
  machinery remains: use it for convenience, not in hot loops.
- Exceptions are cheapest with GCC when nothing fails, and more than 100 times slower than error codes or
  `RESULT_TRY_ASSIGN` when half the inputs fail.

**New features** (`benches/features.cpp`), per input:

| Benchmark | 0% fail | 1% fail | 50% fail |
| --- | --- | --- | --- |
| `Option`: `filter`, `transform`, `value_or` | 2.8 / 3.0 | 2.9 / 3.0 | 2.3 / 2.2 |
| `std::optional`: `and_then`, `transform`, `value_or` (C++23) | 2.8 / 2.9 | 3.0 / 2.8 | 2.3 / 2.0 |
| `std::optional`, the same by hand | 2.8 / 2.8 | 2.9 / 2.7 | 2.2 / 1.9 |
| `RESULT_TRY_ASSIGN` on `std::expected` (C++23) | 5.5 / 4.9 | 5.7 / 4.8 | 3.4 / 2.8 |
| `std::expected`, early returns by hand | 5.5 / 4.7 | 5.8 / 4.6 | 3.4 / 2.7 |
| `Result<int, enum>` | 2.7 / 2.3 | 2.9 / 2.3 | 2.3 / 1.7 |
| `Result<int, std::string>` | 2.8 / 2.2 | 3.0 / 2.2 | 7.2 / 5.7 |
| `Result<int, Error>` with `fail` and `.context()` | 2.7 / 3.6 | 3.3 / 4.0 | 35.6 / 37.3 |
| `collect` (stops at the first error) | 3.1 / 2.3 | 0.24 / 0.16 | 0.01 / 0.02 |
| `collect_all` (keeps every error) | 3.5 / 2.5 | 3.4 / 2.3 | 2.8 / 2.1 |
| `Result<int, enum>`: 3 steps of `and_then` | 3.3 / 4.2 | 3.5 / 4.1 | 2.4 / 3.0 |
| `Diagnosed<int, enum>`: the same, with no warnings | 3.6 / 3.1 | 3.8 / 3.0 | 2.5 / 2.2 |

- `Option`'s methods cost the same as `std::optional`'s with GCC. With Clang they cost up to 19%
  more than the hand-written loop, and up to 9% more than `std::optional`'s methods.
- With GCC 15, a `const std::optional` local can make a loop twice as slow: GCC stores it to the
  stack in two parts and reads it back in one, which stalls the CPU. `const` locals of `Option`
  and `Result` don't hit this.
- `RESULT_TRY_ASSIGN` on a `std::expected` costs the same as writing the early returns by hand with GCC, and up
  to 4% more with Clang.
- `result::Error` costs nothing extra while nothing fails with GCC, and about 1.6 times an enum
  error with Clang, as its `Result` isn't trivially copyable. A failure costs 60 to 70 ns: the
  message is formatted, and the error and its context are allocated. Use an enum error in hot
  loops where failures are common.
- `collect` stops reading at the first error, so its per-input cost falls as errors get common;
  `collect_all` always reads everything.
- A `Diagnosed` that doesn't warn costs up to 9% more than a `Result` with GCC, and with Clang
  about a quarter less, as Clang compiles the `Result` chain into slower code.

**Niche storage**: summing 1 Mi `Option<Fd>` (4 bytes each, with a `niche_traits`) takes
**184 / 160 µs**, against **331 / 286 µs** for `std::optional<Fd>` (8 bytes each): half the
memory, about 45% less time.

**Generated code** (`benches/codegen.cpp`, `cx asm benches/codegen.cpp <function> --release`):
`value()` on an `Ok` takes 0.67 / 0.67 ns, a `transform`/`and_then`/`transform_error` chain 0.70 / 1.10 ns, and
two `RESULT_TRY_ASSIGN` steps 1.36 / 1.59 ns. The same two steps written by hand take 2.80 / 1.61
ns. Clang compiles both into the same instructions. GCC turns the hand-written second check into
a branch, which the benchmark's one-in-eight failures make mispredict, and `RESULT_TRY_ASSIGN`'s
into a conditional move; when nothing fails, the hand-written version is the faster one (1.12
against 1.31 ns). Neither is faster in general.

## Development

```console
$ cx test                          # GoogleTest suite (debug)
$ cx test --profile asan           # with AddressSanitizer and UBSan
$ cx test --profile cxx23          # C++23: the std::expected interop
$ cx test --profile tsan           # with ThreadSanitizer
$ CXX=clang++ cx test --release --deny-warnings
$ cx bench                         # Google Benchmark, release profile; see Benchmarks above
$ cx doc --no-deps --open
$ scripts/check-headers.sh         # each header alone, no exceptions/RTTI/format, include cost
$ scripts/check-debuggers.sh       # the GDB printers
$ scripts/check-module.sh          # import result;
$ scripts/check-googletest.sh      # <result/testing.hpp> with the oldest supported GoogleTest
$ scripts/check-semver.sh          # the API against the last release (needs Clang)
$ scripts/release.sh               # every check before a release; --publish to publish
```

The other builds run the same tests:

```console
$ cmake -B build && cmake --build build && ctest --test-dir build
$ xmake f --tests=y && xmake && xmake test
$ mcpp test
$ conan create .                   # the package, and test_package/ against it
```
