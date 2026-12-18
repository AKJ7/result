# Rust's `Result` in C++: the reference

Every public item of Rust's `std::result` (as of Rust 1.100), its C++ spelling, and where the two
differ. `R` is a `result::Result<T, E>`. All of it is in `<result/result.hpp>`, except `co_await`
(`<result/coro.hpp>`).

## The rules that apply everywhere

- **`Ok` and `Err` are functions** that make tags: `return Ok(42);`, `return Err(e);`,
  `return Ok();` for `Result<void, E>`. A bare value never converts to a `Result`, so
  `Result<int, int>` is unambiguous.
- **`self` is a value category.** Where Rust consumes `self`, C++ has overloads: on an rvalue (a
  temporary or `std::move(r)`) the payload is moved out; on an lvalue it is passed by reference or
  copied and `r` is unchanged. `unwrap()` on an lvalue returns a reference into `r`.
- **`Option` is `std::optional`.** For references, `std::optional<std::reference_wrapper<T>>`
  (`std::optional<T&>` from C++26).
- **`()` is `void`** for the value type (`Result<void, E>`); for the error type, use
  `result::Unit`.
- **References** are payloads too: `Result<T&, E>`, made with `Ok(std::ref(x))`. They rebind on
  assignment, and never bind to a temporary.
- **Panics** call the panic handler (`result::set_panic_handler`), which throws
  `result::BadResultAccess` by default, or prints and aborts without exceptions. Messages are
  Rust's, word for word.
- **`Debug`** is `std::format("{}", r)` and `operator<<`: `Ok(3)`, `Err("boom")`, `Ok(())`.

## Methods

| Rust | C++ | Notes |
| --- | --- | --- |
| `is_ok()`, `is_err()` | same | |
| `is_ok_and(f)`, `is_err_and(f)` | same | `f` gets the payload by reference (lvalue) or moved (rvalue) |
| `ok()`, `err()` | same | return `std::optional` |
| `as_ref()`, `as_mut()` | same | `Result<const T&, const E&>`, `Result<T&, E&>`; deleted on rvalues |
| `as_deref()`, `as_deref_mut()` | same | through `result::deref_traits`: pointers and smart pointers, `std::optional`, `std::string` → `std::string_view`, `std::vector`/`std::array` → `std::span` |
| `map(f)`, `map_err(f)` | same | `f` may return `void`, or a reference (kept on lvalues); pointers to members work |
| `map_or(d, f)`, `map_or_else(d, f)`, `map_or_default(f)` | same | `map_or_else` takes the `Err` function first, as in Rust |
| `inspect(f)`, `inspect_err(f)` | same | `f` gets a `const&` |
| `iter()`, `iter_mut()` | same | `result::Iter<T>`, `result::IterMut<T>`: views of 0 or 1 element |
| `into_iter()` | same | `result::IntoIter<T>`, owning |
| `expect(msg)`, `unwrap()` | same | |
| `unwrap_or_default()` | same | `T{}` |
| `expect_err(msg)`, `unwrap_err()` | same | |
| `into_ok()`, `into_err()` (nightly) | same | only when the other side is `result::Infallible` |
| `and(r)`, `or(r)` | `and_(r)`, `or_(r)` | `and`/`or` are C++ keywords |
| `and_then(f)`, `or_else(f)` | same | `f` must keep the error (value) type; convert with `map_err` first |
| `unwrap_or(d)`, `unwrap_or_else(f)` | same | |
| `unwrap_unchecked()`, `unwrap_err_unchecked()` | same | checked (a panic) in builds without `NDEBUG` |
| `copied()`, `cloned()` | same | on `Result<T&, E>`; `copied` needs a trivially copyable `T` |
| `transpose()` | same | the inverse is the free function `result::transpose(opt)` |
| `flatten()` | same | on `Result<Result<T, E>, E>` |

## Traits

| Rust | C++ |
| --- | --- |
| `Clone`, `Copy` | copy constructor and assignment; trivially copyable when `T` and `E` are. `r.clone()` makes an explicit copy |
| `PartialEq`, `Eq` | `==`, also `r == Ok(x)` and `r == Err(e)`; never against a bare value |
| `PartialOrd`, `Ord` | `<=>`: every `Ok` is less than every `Err` |
| `Hash` | `std::hash<Result<T, E>>` |
| `Debug` | `std::formatter`, `operator<<` |
| `FromIterator` | `result::collect<C>(range)`, `range \| result::collect_to<std::vector>()` |
| `Sum`, `Product` | `result::sum(range)`, `result::product(range)` |
| `IntoIterator` | `begin()`/`end()`: `for (auto& v : r)` |
| `Termination` | `result::exit_code(r)`, `RESULT_MAIN(fn)` |
| `#[must_use]` | `[[nodiscard]]` |

## The `?` operator

| Rust | C++ |
| --- | --- |
| `let x = f()?;` | `RESULT_TRY_ASSIGN(auto x, f());` (every compiler) |
| `f()?;` | `RESULT_TRY_VOID(f());` |
| `g(f()?)` | `g(RESULT_TRY(f()))` (GCC and Clang) or `g(co_await f())` in a coroutine (`<result/coro.hpp>`) |
| `impl From<E1> for E2` | a constructor of `E2` from `E1`, or a `result::error_from<E2, E1>` specialization |

`#define RESULT_SHORT_MACROS` adds `TRY`, `TRY_ASSIGN` and `TRY_VOID`.

## Extras with no Rust counterpart

- `r.match(on_ok, on_err)`: Rust's `match`.
- `result::zip(r1, r2, ...)`, `result::zip_with(f, r1, r2, ...)`: combine results with the same
  error type.
- `result::partition(range)`: the values and the errors, both kept.
- `r.contains(x)`, `r.contains_err(e)`.
- `std::expected` interop: `result::from_expected(e)`, `r.to_expected()` (C++23), and
  `std::expected`'s method names (see [from-expected.md](from-expected.md)).
- Exceptions: `result::try_call<Ex>(f, args...)`, `result::catch_all(f)`,
  `result::catching<Ex>(f)`, `r.unwrap_or_throw()`.
- C APIs: `result::from_errno(ret)`, `result::from_errno_void(ret)`, `result::from_errc(...)`.
- `std::optional`: `result::ok_or(opt, e)`, `result::ok_or_else(opt, f)` (Rust's
  `Option::ok_or`).

## Not ported

`CloneFromCell`, `UseCloned`, `StructuralPartialEq` and the `Poll`/`Yeet` residuals have no C++
meaning; C++ has no auto traits (`Send`, `Sync`, ...); and there is no niche optimization, so
`Result<NonZeroI32, ()>` is not 4 bytes.
