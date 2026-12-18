# Changelog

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
