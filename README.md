# result

Rust's [`std::result::Result<T, E>`](https://doc.rust-lang.org/std/result/enum.Result.html)
for C++20: every method with the same meaning, a portable `?` operator, collecting ranges,
`std::format` support, and conversions to and from `std::expected`, exceptions and error codes.
Also Rust's `Option<T>`, and an error type with context in the style of anyhow.
Header-only, built with cx, no dependencies.

```cpp
#include <result/result.hpp>

using result::Result, result::Ok, result::Err;

Result<int, std::string> parse_port(std::string_view s);

Result<Config, std::string> load(std::string_view text) {
    RESULT_TRY_ASSIGN(int port, parse_port(text));       // Rust's `let port = parse_port(text)?;`
    return Ok(Config{port});
}

int port = parse_port(arg)
               .map([](int p) { return p + 1; })
               .unwrap_or(8080);
```

## Features

- **Rust's `Result`, complete.** Every method of `std::result::Result` with the same name and
  meaning (`map`, `and_then`, `unwrap_or_else`, `inspect_err`, `transpose`, `flatten`, ...), its
  traits (comparison, hashing, `Debug` formatting, iteration, `collect`, `sum`, `product`) and
  Rust's panic messages. `Result<void, E>` and `Result<T&, E>` work. See
  `docs/rust-to-cpp.md` for every item.
- **Rust's `?`, portable.** `RESULT_TRY_ASSIGN(auto x, f());` on every compiler, the expression
  `RESULT_TRY(f())` on GCC and Clang, and `co_await f()` in coroutines. It works on `Result`,
  `std::expected` (C++23), `std::optional`, `result::Option` and any type you teach it with
  `result::try_traits`. Errors convert like Rust's `From`. Examples: `try`, `coroutine`,
  `try_anything`, `propagate`.
- **Rust's `Option`.** `result::Option<T>` with every method (`filter`, `zip`, `xor_`, `take_if`,
  `get_or_insert_with`, ...), `Some` and `None`, `Option<T&>`, and `?`. It converts to and from
  `std::optional` and has its method names, so it can replace one. Example: `option_type`.
- **Errors with context, like anyhow.** `result::Error` holds a chain of messages and where the
  error started, in one pointer. `fail("unknown flag `{}`", f)` checks its format string at
  compile time, `RESULT_ENSURE` and `RESULT_BAIL` are `ensure!` and `bail!`, `r.context("...")`
  adds a message, and exceptions, `std::error_code` and formattable errors convert into it. `{:#}`
  prints the whole chain. Examples: `errors`, `exit_codes`.
- **Every error at once.** `result::collect_all` and `result::zip_all` keep every error instead of
  the first, for validation, and `Error::join` merges them. Example: `validate`.
- **`main` and exit codes.** `RESULT_MAIN(run)` exits like Rust's `main`. `BasicError<Kind>` gives
  errors a kind (the innermost one wins), and `exit_code_of(kind)` or a `result::termination<E>`
  specialization turns it into the exit status. Example: `exit_codes`.
- **Interop.** `std::expected` (C++23) both ways and its method names, exceptions
  (`result::try_call`, `r.unwrap_or_throw()`), `errno` and `std::errc` (`result::from_errno`,
  `result::from_errc(std::from_chars(...))`). Examples: `interop`, `exceptions`, `optional`.
- **Small and fast.** `?` and `and_then` cost the same as hand-written error codes and as
  `std::expected`, and far less than exceptions once errors happen (see Benchmarks below).
  `Option<T&>` is one pointer, and `result::niche_traits` makes `Option<T>` and
  `Result<void, E>` as small as `T` and `E`, like Rust's niche optimization. Example: `niche`.
- **Formatting.** `std::format("{}", r)`, `std::cout << r` and their wide versions print `Ok(3)`,
  `Err("boom")`, `Some(3)`, `None`. Examples: `basics`, `wide_format`.
- **Tooling.** Debugger views for GDB, LLDB and Visual Studio; Clang `-Wdangling` warnings for
  references into temporaries; and `import result;` as a C++20 module (see below).

## Usage

```toml
[dependencies]
result = "^1"
```

- Include `<result/result.hpp>`, and `<result/option.hpp>`, `<result/error.hpp>` or
  `<result/coro.hpp>` for those parts. Make values with `Ok(x)`, `Ok()` (for `Result<void, E>`)
  and `Err(e)`. A bare value doesn't convert, so `Result<int, int>` is never ambiguous.
- Rust's names are kept. Only `and`, `or` and `xor` are renamed, to `and_`, `or_` and `xor_`,
  because they are C++ keywords.
- On a temporary (or `std::move(r)`) methods move the payload out; on a named `Result` they pass
  it by reference and leave the `Result` unchanged. `r.as_ref()` borrows explicitly.
- A failed `unwrap`/`expect` panics with Rust's message: by default it throws
  `result::BadResultAccess`, or prints and aborts without exceptions (`RESULT_NO_EXCEPTIONS`).
  `result::set_panic_handler` installs your own.
- `#define RESULT_NO_FORMAT` leaves `<format>` out, which halves the include cost (not with
  `<result/error.hpp>`).
- Coming from `std::expected`? Read `docs/from-expected.md`.

## Compilers, debuggers and modules

- **Compilers:** GCC and Clang (C++20 and C++23) are tested on every change, on Linux and macOS;
  MSVC builds the tests in C++20. `RESULT_TRY`, the expression form of `?`, needs GCC or Clang;
  elsewhere it is a compile error that names `RESULT_TRY_ASSIGN`, `RESULT_TRY_VOID` and
  `co_await`, which work everywhere.
- **Debuggers:** `tools/gdb/result_printers.py`, `tools/lldb/result_formatters.py` and
  `tools/natvis/result.natvis` show a `Result` as `Ok(3)`, an `Option` as `Some(3)` and an
  `Error` as `Error("outer: inner")`. Load them with `source <path>` in `~/.gdbinit`,
  `command script import <path>` in `~/.lldbinit`, or by adding the `.natvis` file to a Visual
  Studio project.
- **Lifetimes:** Clang's `-Wdangling` warns when a reference into a temporary outlives it, as in
  `std::string_view m = make_error().message();`.
- **Modules:** `modules/result.cppm` is the library as `import result;`. Add it to your build as
  a module interface unit (with cx, copy it into your package's `src/`), and include
  `<result/macros.hpp>` after the import for the macros (and `<coroutine>` before it for
  `co_await`).

## Examples

Each is one small program; run it with `cx run --example <name>`.

| Example | Shows |
| --- | --- |
| `basics` | `Ok`, `Err`, `is_ok`, `unwrap`, `unwrap_or` |
| `divide` | a function that can fail, and `match` |
| `map` | `map`, `map_err`, `map_or` |
| `and_then` | chaining steps that can fail |
| `try` | `RESULT_TRY_ASSIGN`, Rust's `?` |
| `void_result` | `Result<void, E>` |
| `optional` | `ok()`, `err()`, `result::ok_or` |
| `references` | `as_ref()` and `Result<T&, E>` |
| `iterate` | a `Result` as a range; keeping the `Ok` values of a list |
| `collect_simple` | `result::collect` and `result::sum` |
| `zip` | combining results with `result::zip` |
| `compare` | `==` and sorting |
| `panic` | what a failed `expect` does |
| `exceptions` | `result::try_call` around throwing code |
| `coroutine` | `co_await` as `?` |
| `option_type` | `result::Option`, `Some`, `None`, and `?` on an `Option` |
| `errors` | `result::Error`: `fail`, `RESULT_ENSURE`, `.context()`, `collect_all` |
| `try_anything` | `?` on `std::optional`, `std::expected` (with `--profile cxx23`) and a type of your own |
| `propagate` | `std::move(r).propagate()`: returning an error without a macro |
| `validate` | every problem at once: `zip_all`, `collect_all`, `Error::join` |
| `exit_codes` | `BasicError<Kind>`, `exit_code_of` and `RESULT_MAIN`: `cx run --example exit_codes -- --fetch` |
| `niche` | `niche_traits`: `Option<T>` and `Result<void, E>` without a flag |
| `wide_format` | `std::format(L"{}", r)` and `std::wcout << r` |
| `chain`, `parse_config`, `collect`, `interop` | longer programs that combine the above |
| `main` | `RESULT_MAIN`: `cx run --example main -- 3 4` |

## Benchmarks

`cx bench --profile release` (and `--profile release-cxx23` for the C++23 rows) runs three Google
Benchmark programs in `benches/`. The numbers below are nanoseconds, **GCC 15.2 / Clang 21.1**,
on an Intel Core Ultra 5 226V under Linux, measured on 2026-12-19 with each benchmark pinned to
one core (`taskset -c 2`), median of 9 runs. The arguments are the share of inputs that fail.
Lower is better; differences under about 5% are noise.

**Error handling styles** (`benches/runtime.cpp`): parse two numbers and add them, per call.

| Style | 0% fail | 1% fail | 50% fail |
| --- | --- | --- | --- |
| Error codes (`bool` + out parameter) | 5.4 / 4.7 | 5.6 / 4.6 | 3.2 / 2.8 |
| `Result`, `RESULT_TRY_ASSIGN` | 5.5 / 4.5 | 5.7 / 4.5 | 3.2 / 2.7 |
| `Result`, `and_then` | 5.5 / 5.4 | 5.8 / 5.3 | 3.3 / 3.2 |
| `Result`, `co_await` | 10.7 / 8.6 | 11.0 / 8.7 | 9.5 / 8.5 |
| `std::expected`, `and_then` (C++23) | 5.4 / 5.1 | 5.6 / 5.0 | 3.3 / 3.0 |
| Exceptions | 4.6 / 5.1 | 11.8 / 11.3 | 454.6 / 372.6 |

- `?` and `and_then` cost the same as error codes and as `std::expected`, with both compilers:
  the generated code is the same.
- `co_await` costs about twice as much as `RESULT_TRY_ASSIGN`: each call is a coroutine, with a
  frame. Frames are recycled per thread, so a call doesn't reach the heap, but the coroutine
  machinery remains: use it for convenience, not in hot loops.
- Exceptions are cheapest when nothing fails, and about 100 times slower than error codes or `?`
  when half the inputs fail.

**New features** (`benches/features.cpp`), per input:

| Benchmark | 0% fail | 1% fail | 50% fail |
| --- | --- | --- | --- |
| `Option`: `filter`, `map`, `unwrap_or` | 2.9 / 3.0 | 3.0 / 2.9 | 2.2 / 2.2 |
| `std::optional`: `and_then`, `transform`, `value_or` (C++23) | 2.9 / 2.9 | 3.0 / 2.8 | 2.2 / 2.1 |
| `std::optional`, the same by hand | 2.9 / 2.8 | 3.0 / 2.7 | 2.2 / 1.9 |
| `RESULT_TRY_ASSIGN` on `std::expected` (C++23) | 5.6 / 5.0 | 5.8 / 4.9 | 3.3 / 2.8 |
| `std::expected`, early returns by hand | 5.5 / 4.8 | 5.8 / 4.7 | 3.3 / 2.8 |
| `Result<int, enum>` | 2.8 / 2.4 | 2.9 / 2.4 | 2.2 / 1.8 |
| `Result<int, std::string>` | 2.9 / 2.4 | 3.1 / 2.3 | 7.2 / 5.7 |
| `Result<int, Error>` with `fail` and `.context()` | 2.8 / 3.6 | 3.3 / 4.1 | 34.4 / 37.6 |
| `collect` (stops at the first error) | 3.2 / 2.3 | 0.25 / 0.16 | 0.01 / 0.01 |
| `collect_all` (keeps every error) | 3.6 / 2.5 | 3.5 / 2.3 | 2.7 / 1.9 |

- `Option`'s methods cost the same as `std::optional`'s with GCC. With Clang they cost up to 16%
  more than the hand-written loop, and about the same as `std::optional`'s methods.
- With GCC 15, a `const std::optional` local can make a loop twice as slow: GCC stores it to the
  stack in two parts and reads it back in one, which stalls the CPU. `const` locals of `Option`
  and `Result` don't hit this.
- `?` on a `std::expected` costs the same as writing the early returns by hand.
- `result::Error` costs nothing extra while nothing fails with GCC, and about 1.5 times an enum
  error with Clang, as its `Result` isn't trivially copyable. A failure costs about 65 ns: the
  message is formatted, and the error and its context are allocated. Use an enum error in hot
  loops where failures are common.
- `collect` stops reading at the first error, so its per-input cost falls as errors get common;
  `collect_all` always reads everything.

**Niche storage**: summing 1 Mi `Option<Fd>` (4 bytes each, with a `niche_traits`) takes
**187 / 160 µs**, against **345 / 291 µs** for `std::optional<Fd>` (8 bytes each): half the
memory, about 45% less time.

**Generated code** (`benches/codegen.cpp`, `cx asm benches/codegen.cpp <function> --release`):
`unwrap()` on an `Ok` takes 0.67 / 0.67 ns, a `map`/`and_then`/`map_err` chain 0.70 / 1.08 ns, and
two `RESULT_TRY_ASSIGN` steps 1.34 / 1.53 ns. The same two steps written by hand take 2.78 / 1.54
ns. Clang compiles both into the same instructions. GCC turns the hand-written second check into
a branch, which the benchmark's one-in-eight failures make mispredict, and `RESULT_TRY_ASSIGN`'s
into a conditional move; when nothing fails, the hand-written version is the faster one (1.12
against 1.31 ns). Neither is faster in general.

## Development

```console
$ cx test                          # GoogleTest suite (debug)
$ cx test --profile asan           # with AddressSanitizer and UBSan
$ cx test --profile cxx23          # C++23: the std::expected interop
$ CXX=clang++ cx test --release --deny-warnings
$ cx bench --profile release       # Google Benchmark; see Benchmarks above
$ cx doc --no-deps --open
$ scripts/check-headers.sh         # each header alone, no exceptions/RTTI/format, include cost
$ scripts/check-debuggers.sh       # the GDB printers
$ scripts/check-module.sh          # import result;
$ scripts/release.sh               # every check before a release; --publish to publish
```
