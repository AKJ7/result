# Coming from `std::expected`

`result::Result<T, E>` has `std::expected`'s method names as well as Rust's, so most code written
for `std::expected` compiles unchanged:

| `std::expected` | `Result` (also) | Note |
| --- | --- | --- |
| `has_value()`, `if (e)` | `is_ok()` | |
| `value()` | `unwrap()` | panics instead of throwing `std::bad_expected_access` |
| `error()` | `unwrap_err()` | panics on an `Ok` instead of being undefined |
| `value_or(d)` | `unwrap_or(d)` | |
| `*e`, `e->m` | `unwrap_unchecked()` | undefined on an `Err` with `NDEBUG`, a panic without |
| `transform(f)` | `map(f)` | |
| `transform_error(f)` | `map_err(f)` | |
| `and_then(f)`, `or_else(f)` | same | |

Converting: `result::from_expected(e)` and `r.to_expected()` (or
`static_cast<std::expected<T, E>>(r)`), in C++23.

## Where the meaning differs

1. **No construction from a bare value.** `std::expected<int, E> e = 3;` works;
   `Result<int, E> r = 3;` doesn't: write `Ok(3)`. This keeps `Result<int, int>` and
   `Result<std::string, std::string>` unambiguous. The error side is `Err(e)` instead of
   `std::unexpected(e)`.
2. **No comparison with a bare value.** `e == 3` works for `std::expected`; for `Result`, write
   `r == Ok(3)` (or `r.contains(3)`).
3. **Ordering.** `Result`s are ordered like Rust's: every `Ok` is less than every `Err`.
   `std::expected` has no ordering.
4. **Failed access panics.** `value()` on an `Err` (and `error()` on an `Ok`) call the panic
   handler, which throws `result::BadResultAccess` by default, with Rust's message and the call
   site. `std::expected` throws `std::bad_expected_access<E>` (or is undefined for `error()`).

Also new compared to `std::expected`: reference payloads (`Result<T&, E>`), `void` errors as
`result::Unit`, the `?` operator (`RESULT_TRY_ASSIGN`, `co_await`), collecting ranges, and
formatting.
