# Changelog

## 1.6.0 - 2026-12-27

### Added

- `<result/testing.hpp>`: GoogleTest helpers for code that returns a `Result`. `RESULT_EXPECT_OK`,
  `RESULT_ASSERT_OK`, `RESULT_EXPECT_ERR` and `RESULT_ASSERT_ERR` print the error (a `result::Error`
  with its causes and location) or the value when they fail, and `RESULT_ASSERT_OK_AND_ASSIGN(decl,
  expr)` also declares the value. They accept everything `?` does, and `Diagnosed`. The matchers
  `IsOk`, `IsErr`, `IsSome`, `IsNone`, `HasMessage`, `HasKind` and `HasContext`, in
  `result::matchers`, work with GoogleMock's `EXPECT_THAT`. No other header includes it, so the
  library still has no dependencies. Example: `testing`.

### Changed

- The README and the package description describe the library in C++ terms first; `docs/rust-to-cpp.md` maps it to Rust's.
- The mcpp package `akj7.result` is in the mcpp index: `mcpp add akj7.result@1.5.0`.
- CI also builds, installs and uses the library with CMake (Linux, macOS and Windows), Conan, vcpkg,
  xmake and mcpp, runs the tests of `<result/testing.hpp>` with GoogleTest 1.12.0, the oldest it
  supports, and compares the API with the last release.
- `scripts/release.sh` checks the API against the last git tag (`scripts/check-semver.sh`), and its
  dry run no longer needs a configured registry.

## 1.5.0 - 2026-12-26

### Added

- Combinators that replace the lambdas chains write by hand: `r.and_also(f)` (a check that can
  fail, keeping the value; also on `Option`), `r.ensure(pred, make_err)`, `r.recover(f)`,
  `r.recover_if(pred, f)`, `r.recover<X>(f)` for `Result<T, Error>`, `r.err_into<E2>()` and the
  function object `result::err_into<E2>`, `merge()` on `Result<T, T>`, and
  `r.and_then_some(f, make_err)` for lookups that return an `Option` or a `std::optional`. Errors
  convert the way `RESULT_TRY` converts them. Misuse fails with a `static_assert` that names the
  member.
- `result::try_transform<C>(range, f)`, `result::try_transform_all<C>(range, f)` and
  `range | result::try_map(f)`: map a range with a function that can fail, and collect.
  `result::first_ok(range)`: the first `Ok`, read lazily, or every error.
- `result::with_ec(f)`: calls a function that reports errors through a `std::error_code&`
  out-parameter (as `<filesystem>` does) and returns a `Result`.
- `result::then(cond, f)` and `result::then_some(cond, v)`: Rust's `bool::then` and
  `bool::then_some`, in `<result/option.hpp>`.
- `<result/bracket.hpp>`: `result::bracket(acquire, use, release)` for resources whose release can
  fail (closing a written file, committing a transaction). The release always runs, even when
  `use` throws; a failed release is reported, and `use`'s error wins when both fail. Also
  `result::finally(f)`, a scope guard whose release returns a `Result`,
  `result::set_release_error_handler`, and `result::merge_errors(main, released)`.
- `<result/lazy.hpp>`: `result::lazy(f)`, a step that runs when asked, with `map`, `and_then`,
  `or_else` and the other combinators; `retry` with a `RetryPolicy` (attempts, which errors,
  `result::exponential` or `result::fixed` backoff, a callback); `memoize`, which keeps the first
  `Ok` and runs again after an `Err`, `memoize_sync` for several threads, and `memoize_errors`;
  `result::AnyLazy<R>`, the type-erased form; and `result::first_ok(step1, step2, ...)`.
- `Error::with_note(note)` and `Error::notes()`: a related problem that isn't the error's cause.
  `{}` prints notes in parentheses after the chain, and `{:#}` under "Notes:".
- A `tsan` profile (`cx test --profile tsan`) runs the tests under ThreadSanitizer.
- `<result/diagnosed.hpp>`: `result::Diagnosed<T, E, W = E>`, a `Result` with an ordered list of
  warnings, for work that succeeded (or failed) with something to say. `warn` (also with a format
  string checked at compile time), `warn_all`, `warnings()`, `take_warnings()` and
  `truncate_warnings(n)`; `transform`, `transform_error`, `map_warnings`, `inspect_warnings`,
  `and_then` (with a function that returns a `Result` or a `Diagnosed`) and `or_else`, which keep
  the warnings in order; `into_result()`, `split()`, `report(f)` (hands each warning to `f`) and
  `deny_warnings()` (warnings become the error, merged with `Error::join`). `result::Warnings<W>`
  collects warnings in a function, and its `absorb(step)` keeps a step's warnings through
  `RESULT_TRY_ASSIGN` and returns all of them with an error; in a function that returns a
  `Diagnosed`, `co_await` keeps them by itself, and `co_await result::warning(w)` adds one. `?`
  refuses a `Diagnosed`, with a message that names these. `result::collect_diagnosed<C>(range)`,
  and `result::collect_all` over `Diagnosed`. `{}` prints `Ok(3) [2 warnings]`, `{:#}` lists
  them. The GDB, LLDB and Visual Studio views show a `Diagnosed` as `Ok(3) [2 warnings]`, with its
  warnings when expanded. Example: `diagnosed`.
- Builds without cx, described in `docs/build-systems.md`:
  - CMake (3.23+): the target `result::result`, an install with a CMake package
    (`find_package(result)`, which also sets `result_MODULE_INTERFACE` to the installed
    `result.cppm`), and the tests, examples and benchmarks;
  - a Conan 2 recipe (`conanfile.py`, with `test_package/`);
  - a vcpkg overlay port (`ports/result/`), and a `vcpkg.json` that provides the test
    dependencies to the CMake build;
  - xmake (`xmake.lua`): the target `result`, its install, and the tests, examples and
    benchmarks;
  - mcpp (`mcpp.toml`): the package `akj7.result`, which is the module (`import result;`) and
    exports the headers, and its tests.

  The installed packages also contain the module interface unit and the GDB, LLDB and natvis
  support, under `share/result/`. CMake, Conan and xmake read the version from `cx.toml`;
  `scripts/release.sh` checks that the vcpkg and mcpp manifests state the same one.

### Changed

- The README, the docs, the examples and the benchmarks use `std::expected`'s and
  `std::optional`'s names where the library has them (`value()`, `error()`, `has_value()`,
  `value_or()`, `transform()`, `transform_error()`); Rust's names still work. The `codegen`
  benchmark's `unwrap_ok` and `BM_UnwrapOk` are now `value_ok` and `BM_ValueOk`.
- Including `<result/result.hpp>` costs about a quarter more preprocessed code (the new members).
- `import result;` needs GCC 15, or Clang 20 or newer: GCC 14's module support can't build the
  module (a missing guard variable at link time, and an internal compiler error on the
  workaround). CI checks the module with Clang 20.
- Windows (MSVC) passes in CI, and its job must pass. The tests now compile as C++20 there: cx 1.5.0
  added googletest's `-std:c++17` after the package's `-std:c++20`, and the test dependencies are
  now built as C++20 so that it has nothing to add.

### Fixed

- MSVC warnings at `/W4` in code that includes the library: the headers no longer report C4459
  when their local names (`R`, `E`, ...) match a global of the including file, and no longer leave
  parameters unreferenced (C4100) or code unreachable (C4702) in some instantiations.
- Coroutines on MSVC: a function returning a `Result`, an `Option` or a `Diagnosed` that used
  `co_await` didn't compile, as MSVC converts the coroutine's return object as an lvalue.
- Coroutines on GCC 13 and 14: a `Result` or `Option` coroutine that an exception left crashed
  with a double free, because these compilers free the frame twice. The second free is ignored.
- Coroutines on Clang 18 and older didn't compile: the frame cache called the sized
  `operator delete`, which these compilers don't enable by default. It is used only where it
  exists.
- `Result`'s `<=>` on Clang 20 and older with libstdc++ 14: checking whether a `Result` of a type
  that only has `==` can be ordered was a hard error inside `<compare>` instead of `false`.
- Tests that assumed libstdc++'s `noexcept` on `std::string_view`'s and `std::optional`'s
  constructors failed with libc++ (macOS), and the consumer project used `std::expected` where
  it doesn't exist (Clang 18 with libstdc++).
- CI ran nothing: the workflow used `setup-cx@v1`, a tag that doesn't exist, so every job failed
  before building. It pins `setup-cx@v1.5.0`, and the Clang jobs install the sanitizer runtimes
  the `asan` profile needs. GCC 13 and 14, Clang 18 and 20, Apple Clang and MSVC now pass.

## 1.2.0 - 2026-12-19

### Added

- The rest of `std::expected`'s interface, so more code moves over unchanged: `Result` is built
  from, assigned from and compared with a `std::unexpected` (C++23), and has the `std::in_place`
  and `std::unexpect` (C++23) constructors, `error_or`, `emplace` and `unexpected_type`. A bare
  value still doesn't convert to a `Result`: write `Ok(x)`. `docs/from-expected.md` maps every
  member of `std::expected` to `Result`, with examples.

### Changed

- `co_await` in `Result` and `Option` coroutines is about a third faster: each thread recycles
  coroutine frames (up to 1 KiB, at most 4 of each size class) instead of allocating every call
  on the heap. Builds with AddressSanitizer allocate every frame, as before.
- Members that only copy, move or compare payloads are `noexcept` exactly when those operations
  are: the `Err` and converting constructors, `ok`, `err`, `unwrap_or`, `unwrap_or_default`,
  `into_ok`, `into_err`, `and_`, `or_`, `xor_`, `zip`, `flatten`, `copied`, `cloned`, `clone`,
  `into_iter`, `to_expected`, `insert`, `emplace`, `take`, `replace`, `Some`, the comparisons,
  `from_expected`, `ok_or` and what `?` and `co_await` call. `from_errno` and `from_errno_void`
  are `noexcept`. Members that can panic stay without `noexcept`, as a panic throws.
- `map` marks its error path `[[unlikely]]`. With Clang, an `and_then` chain ending in `map` was
  about 10% slower than the same chain on `std::expected`; it now costs the same. GCC is unchanged.

### Fixed

- Converting a `result::Error` into a `BasicError<Kind>` by moving was `noexcept`, but it
  allocates: running out of memory there ended the program instead of throwing `std::bad_alloc`.
- `benches/runtime.cpp` called the `Result` steps through a function pointer and the
  `std::expected` step directly, so `Result` looked up to 25% slower than `std::expected`. Both
  are inlined now, and cost the same.
- `benches/features.cpp` and `benches/codegen.cpp` compared against hand-written code that GCC
  compiles badly for reasons unrelated to the library (a `const std::optional` local, a
  mispredicted branch), so `Option` and `RESULT_TRY_ASSIGN` looked up to twice as fast as the
  code they replace. The hand-written versions are fixed, a C++23 `std::optional` method chain
  is added, and the README's benchmark numbers are measured again.

## 1.1.0 - 2026-12-19

### Added

- `result::Option<T>` (`<result/option.hpp>`): Rust's `Option` with every stable method, `Some`
  and `None`, `Option<T&>`, comparison (`None` before every `Some`), hashing, formatting
  (`Some(3)`, `None`), iteration, and `collect`, `sum` and `product` over ranges of `Option`s. It
  converts to and from `std::optional` implicitly and has `std::optional`'s method names.
- `result::Error` and `result::BasicError<Kind>` (`<result/error.hpp>`): an owning error with a
  chain of context messages and the place it was created, like Rust's anyhow. `result::fail`,
  `RESULT_ENSURE`, `RESULT_BAIL`; `r.context(msg)`, `r.with_context(f)` and `r.with_kind(k)` on
  `Result`; `result::context(msg)` and `result::with_kind(k)` for `map_err` and
  `std::expected::transform_error`; `downcast<T>()` to the original error; `Error::join`.
  Exceptions, `std::error_code`, error-code enums and formattable types convert to it.
- `result::try_traits`: `RESULT_TRY`, `RESULT_TRY_ASSIGN`, `RESULT_TRY_VOID` and `co_await` now
  accept `std::expected` (C++23), `std::optional`, `result::Option` and any type with a
  specialization, not only `Result`. `Err(e)` converts to `std::expected` in C++23.
- Coroutines returning `result::Option`.
- `result::collect_all`, `result::collect_all_to` and `result::zip_all`, which keep every error
  instead of the first.
- `result::termination<E>`, to choose the output and exit status of an error returned from
  `main`, and `result::ExitCode` for `Result<ExitCode, E>`. `RESULT_MAIN` accepts functions
  returning `ExitCode`.
- `Result::propagate()`: `Err(error)` from a failed `Result`, to return it from a function with
  another value type.
- Niche storage: `result::niche_traits<T>` makes `Option<T>` and `Result<void, T>` as small as
  `T`; `Option<T&>` is one pointer.
- `std::format(L"...")` and wide streams for `Result` and `Option`.
- `<result/macros.hpp>` (the macros alone) and `modules/result.cppm`, the library as a C++20
  module.
- Debugger support: GDB printers, LLDB formatters and a Visual Studio `.natvis` file in `tools/`.
- Clang warns (`-Wdangling`) about references into temporaries from `Error::message()`,
  `Option::insert()` and the like.
- Without GNU statement expressions (MSVC), `RESULT_TRY` is a compile error that names the
  alternatives. `RESULT_HAS_STATEMENT_EXPRESSIONS` can be predefined.
- Examples `try_anything`, `propagate`, `validate`, `exit_codes`, `niche` and `wide_format`; a
  `features` benchmark (`Option`, niches, `Error`, `?` on `std::expected`, `collect_all`) and a
  `release-cxx23` profile for the `std::expected` benchmarks. The README has a features overview
  and the benchmark results.
- CI on Linux, macOS and Windows, and `scripts/check-headers.sh`, `check-debuggers.sh` and
  `check-module.sh`, which the release script runs.

### Changed

- `<result/coro.hpp>` includes `<result/option.hpp>`, for `Option` coroutines.
- `r.context(msg)` makes the message a `std::string` only for an `Err`, so it never allocates on
  the `Ok` path.

## 1.0.0 - 2026-12-18

The first release: Rust's `std::result::Result<T, E>` (as of Rust 1.100) for C++20, header-only.

### Added

- `result::Result<T, E>`, made with `Ok(x)`, `Ok()` and `Err(e)`. `void` and reference payloads;
  trivially copyable when both payloads are; the strong exception guarantee on assignment;
  `constexpr` throughout; `[[nodiscard]]`.
- Every method of Rust's `Result`: `is_ok`, `is_ok_and`, `is_err`, `is_err_and`, `ok`, `err`,
  `as_ref`, `as_mut`, `as_deref`, `as_deref_mut`, `map`, `map_err`, `map_or`, `map_or_else`,
  `map_or_default`, `inspect`, `inspect_err`, `iter`, `iter_mut`, `into_iter`, `expect`, `unwrap`,
  `unwrap_or_default`, `expect_err`, `unwrap_err`, `into_ok`, `into_err`, `and_`, `and_then`, `or_`,
  `or_else`, `unwrap_or`, `unwrap_or_else`, `unwrap_unchecked`, `unwrap_err_unchecked`, `copied`,
  `cloned`, `transpose`, `flatten`. (`and` and `or` are C++ keywords, hence the underscore.)
- Rust's traits: comparison (`==`, `<=>` with every `Ok` before every `Err`), `std::hash`,
  `std::format` and `operator<<` with Rust's `Debug` text, iteration as a range, and
  `result::collect`, `collect_to`, `sum`, `product` and `partition` over ranges.
- Panics with Rust's messages and the caller's location: `BadResultAccess` by default, an abort
  without exceptions, or your own handler with `set_panic_handler`.
- Rust's `?`: `RESULT_TRY_ASSIGN`, `RESULT_TRY_VOID`, `RESULT_TRY` (GCC and Clang), and `co_await`
  in coroutines returning a `Result` (`<result/coro.hpp>`). Errors convert through constructors or
  `result::error_from`.
- C++ extras: `match`, `clone`, `contains`, `contains_err`, `result::zip`, `zip_with`,
  `exit_code` and `RESULT_MAIN`.
- `std::expected` interop: its method names (`has_value`, `value`, `error`, `value_or`,
  `operator*`, `operator->`, `transform`, `transform_error`), and `from_expected` and
  `to_expected` in C++23.
- Other interop: `ok_or` and `ok_or_else` for `std::optional`; `try_call`, `catch_all`,
  `catching` and `unwrap_or_throw` for exceptions; `from_errno`, `from_errno_void` and `from_errc`
  for C APIs and `std::from_chars`/`std::to_chars`.
- `RESULT_NO_FORMAT` to leave `<format>` out, and `RESULT_NO_EXCEPTIONS` to never throw.
- Examples, from `basics` to `coroutine`, and a reference of every Rust item's C++ spelling
  (`docs/rust-to-cpp.md`).

Tested with GCC 15 and Clang 21, in C++20 and C++23, with AddressSanitizer and UBSan.
