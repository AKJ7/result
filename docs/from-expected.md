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
`static_cast<std::expected<T, E>>(r)`), in C++23. `Err(e)` also converts to a `std::expected`.

## Using the `?` operator without switching types

`RESULT_TRY_ASSIGN`, `RESULT_TRY_VOID` and `RESULT_TRY` accept a `std::expected` directly, in
functions returning `std::expected` or `Result`, so code can drop its
`if (!r) return std::unexpected(r.error());` blocks before (or without) changing any types:

```cpp
std::expected<Lockfile, Error> parse(const toml::table& t) {
    RESULT_TRY_ASSIGN(auto packages, get_array(t, "package"));    // returns the error early
    RESULT_TRY_VOID(check_version(t));
    return Lockfile{std::move(packages)};
}
```

Code that can't use macros can return a failed `Result`'s error with
`return std::move(r).propagate();`, the counterpart of `return std::unexpected(std::move(r).error());`.

`co_await` works on a `std::expected` too, but only inside a coroutine that returns a `Result` (or
`result::Option`): making a function that returns `std::expected` a coroutine is not allowed.

`<result/error.hpp>`'s `result::context("...")` and `result::with_kind(k)` also work with
`std::expected`'s `transform_error`.

## Lambdas that return both an error and a value

`return Err(e);` and `return Ok(x);` (like `return std::unexpected(e);` and `return x;`) have
different types, so a lambda that has both needs its return type spelled out:

```cpp
auto step = [&](const Entry& e) -> Result<Package, Error> {
    if (e.name.empty()) {
        return result::fail("an entry has no name");
    }
    return Ok(Package{e.name});
};
```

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
