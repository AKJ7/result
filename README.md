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

## Usage

```toml
[dependencies]
result = "^1"
```

- Include `<result/result.hpp>`. Make values with `Ok(x)`, `Ok()` (for `Result<void, E>`) and
  `Err(e)`; a bare value doesn't convert, so `Result<int, int>` is never ambiguous.
- Rust's methods keep their names: `is_ok`, `is_ok_and`, `unwrap`, `expect`, `unwrap_or`,
  `unwrap_or_else`, `ok`, `err`, `as_ref`, `as_deref`, `map`, `map_err`, `map_or`,
  `map_or_else`, `inspect`, `and_then`, `or_else`, `flatten`, `transpose`, `iter`, ...
  Only `and` and `or` are renamed, to `and_` and `or_`, because they are C++ keywords.
- On a temporary (or `std::move(r)`) methods move the payload out; on a named `Result` they pass
  it by reference and leave the `Result` unchanged. `r.as_ref()` borrows explicitly.
- `ok()` and `err()` return a `std::optional`. Rust's `Option` itself is `result::Option`, with
  every method (`<result/option.hpp>`). `Result<T&, E>` holds a reference (make one with
  `Ok(std::ref(x))`).
- Rust's `?` is `RESULT_TRY_ASSIGN(decl, expr)` and `RESULT_TRY_VOID(expr)` everywhere, the
  expression `RESULT_TRY(expr)` on GCC and Clang, and `co_await expr` in coroutines returning a
  `Result` or an `Option` (include `<result/coro.hpp>`). It accepts `Result`, `std::expected`,
  `std::optional`, `result::Option` and any type with a `result::try_traits` specialization.
  Errors convert through constructors or a `result::error_from<To, From>` specialization.
- Errors with context, like Rust's anyhow: `<result/error.hpp>` has `result::Error` (a chain of
  messages and where it started), `result::fail("...", args)`, `RESULT_ENSURE`, `RESULT_BAIL`,
  `r.context("...")` and `r.with_context(f)`. `result::BasicError<Kind>` adds a kind, for exit
  codes.
- Ranges: `result::collect<std::vector<int>>(range)` (all values, or the first error),
  `result::collect_all` (all values, or every error), `result::sum`, `result::product`,
  `result::partition`.
- `r.match(on_ok, on_err)` is Rust's `match`; `result::zip(r1, r2)` combines results
  (`result::zip_all` keeps every error); `RESULT_MAIN(run)` makes `main` exit like Rust's, and a
  `result::termination<E>` specialization picks the output and exit status for an error type.
- Interop: `result::from_expected` / `r.to_expected()` (C++23), `std::expected`'s method names
  (`value()`, `error()`, `transform()`, ...), `result::try_call<Ex>(f)`, `r.unwrap_or_throw()`,
  `result::from_errno(ret)`, `result::from_errc(std::from_chars(...))`, `result::ok_or(opt, e)`.
- A failed `unwrap`/`expect` panics with Rust's message: by default it throws
  `result::BadResultAccess`, or prints and aborts without exceptions (`RESULT_NO_EXCEPTIONS`).
  `result::set_panic_handler` installs your own.
- `std::format("{}", r)` and `std::cout << r` print `Ok(3)` / `Err("boom")`. `Result`s compare
  (every `Ok` is less than every `Err`), hash, and iterate as ranges of zero or one value.
  `#define RESULT_NO_FORMAT` leaves `<format>` out, which halves the include cost.

More: `docs/rust-to-cpp.md` (every Rust item and its C++ spelling, `Option` and `Error` included)
and `docs/from-expected.md` (for `std::expected` users).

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
| `chain`, `parse_config`, `collect`, `interop` | longer programs that combine the above |
| `main` | `RESULT_MAIN`: `cx run --example main -- 3 4` |

## Development

```console
$ cx test                          # GoogleTest suite (debug)
$ cx test --profile asan           # with AddressSanitizer and UBSan
$ cx test --profile cxx23          # C++23: the std::expected interop
$ CXX=clang++ cx test --release --deny-warnings
$ cx bench                         # Google Benchmark: Result vs error codes, exceptions, std::expected
$ cx doc --no-deps --open
$ scripts/release.sh               # every check before a release; --publish to publish
```
