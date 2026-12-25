# Rust's `Result` in C++: the reference

Every public item of Rust's `std::result` (as of Rust 1.100), its C++ spelling, and where the two
differ. `R` is a `result::Result<T, E>`. All of it is in `<result/result.hpp>`, except `co_await`
(`<result/coro.hpp>`), Rust's `Option` (`<result/option.hpp>`, see [below](#option)) and the
anyhow-style error type (`<result/error.hpp>`, see [below](#error-handling-like-anyhow)).

## The rules that apply everywhere

- **`Ok` and `Err` are functions** that make tags: `return Ok(42);`, `return Err(e);`,
  `return Ok();` for `Result<void, E>`. A bare value never converts to a `Result`, so
  `Result<int, int>` is unambiguous.
- **`self` is a value category.** Where Rust consumes `self`, C++ has overloads: on an rvalue (a
  temporary or `std::move(r)`) the payload is moved out; on an lvalue it is passed by reference or
  copied and `r` is unchanged. `value()` on an lvalue returns a reference into `r`.
- **`ok()` and `err()` return `std::optional`.** For references,
  `std::optional<std::reference_wrapper<T>>` (`std::optional<T&>` from C++26). It converts to
  `result::Option` (below), which has all of Rust's `Option` methods.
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
| `is_ok()`, `is_err()` | `has_value()` (or `if (r)`), `!r.has_value()` | Rust's names work too |
| `is_ok_and(f)`, `is_err_and(f)` | same | `f` gets the payload by reference (lvalue) or moved (rvalue) |
| `ok()`, `err()` | same | return `std::optional` |
| `as_ref()`, `as_mut()` | same | `Result<const T&, const E&>`, `Result<T&, E&>`; deleted on rvalues |
| `as_deref()`, `as_deref_mut()` | same | through `result::deref_traits`: pointers and smart pointers, `std::optional`, `std::string` → `std::string_view`, `std::vector`/`std::array` → `std::span` |
| `map(f)`, `map_err(f)` | `transform(f)`, `transform_error(f)` | Rust's names work too. `f` may return `void`, or a reference (kept on lvalues); pointers to members work |
| `map_or(d, f)`, `map_or_else(d, f)`, `map_or_default(f)` | same | `map_or_else` takes the `Err` function first, as in Rust |
| `inspect(f)`, `inspect_err(f)` | same | `f` gets a `const&` |
| `iter()`, `iter_mut()` | same | `result::Iter<T>`, `result::IterMut<T>`: views of 0 or 1 element |
| `into_iter()` | same | `result::IntoIter<T>`, owning |
| `expect(msg)`, `unwrap()` | `expect(msg)`, `value()` | `unwrap()` works too |
| `unwrap_or_default()` | same | `T{}` |
| `expect_err(msg)`, `unwrap_err()` | `expect_err(msg)`, `error()` | `unwrap_err()` works too; `error()` on an `Ok` panics |
| `into_ok()`, `into_err()` (nightly) | same | only when the other side is `result::Infallible` |
| `and(r)`, `or(r)` | `and_(r)`, `or_(r)` | `and`/`or` are C++ keywords |
| `and_then(f)`, `or_else(f)` | same | `f` must keep the error (value) type; convert with `transform_error` first |
| `unwrap_or(d)`, `unwrap_or_else(f)` | `value_or(d)`, `unwrap_or_else(f)` | `unwrap_or(d)` works too |
| `unwrap_unchecked()`, `unwrap_err_unchecked()` | same | checked (a panic) in builds without `NDEBUG` |
| `copied()`, `cloned()` | same | on `Result<T&, E>`; `copied` needs a trivially copyable `T` |
| `transpose()` | same | the inverse is the free function `result::transpose(opt)` |
| (`return Err(e)` after a check) | `std::move(r).propagate()` | `Err(error)`, for returning a failed `Result` from a function with another value type; panics on `Ok` |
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
| `Termination` | `result::exit_code(r)`, `RESULT_MAIN(fn)`; a `result::termination<E>` specialization chooses the output and exit status for an error type |
| `ExitCode` | `result::ExitCode`; `Result<ExitCode, E>` exits with it on `Ok` |
| `#[must_use]` | `[[nodiscard]]` |

## The `?` operator

| Rust | C++ |
| --- | --- |
| `let x = f()?;` | `RESULT_TRY_ASSIGN(auto x, f());` (every compiler) |
| `f()?;` | `RESULT_TRY_VOID(f());` |
| `g(f()?)` | `g(RESULT_TRY(f()))` (GCC and Clang) or `g(co_await f())` in a coroutine (`<result/coro.hpp>`) |
| `impl From<E1> for E2` | a constructor of `E2` from `E1`, or a `result::error_from<E2, E1>` specialization |
| `Try`, `FromResidual` | a `result::try_traits<R>` specialization: `is_break`, `continue_value`, `residual` |

The operand may be a `Result`, a `std::expected` (C++23), a `std::optional`, a `result::Option`, or
any type with a `try_traits` specialization. As in Rust, an optional's `?` returns `None` and only
works in a function returning an optional; a `Result`'s or `std::expected`'s returns `Err(e)`,
which converts to a `Result` or (C++23) a `std::expected`.

`#define RESULT_SHORT_MACROS` adds `TRY`, `TRY_ASSIGN` and `TRY_VOID`.

## Extras with no Rust counterpart

- `r.match(on_ok, on_err)`: Rust's `match`.
- `result::zip(r1, r2, ...)`, `result::zip_with(f, r1, r2, ...)`: combine results with the same
  error type.
- `result::partition(range)`: the values and the errors, both kept.
- `result::collect_all<C>(range)`, `range | result::collect_all_to<std::vector>()` and
  `result::zip_all(r1, r2, ...)`: like `collect` and `zip`, but `Err` holds every error, for
  validation that reports all problems at once.
- `r.contains(x)`, `r.contains_err(e)`.
- `std::expected` interop: `result::from_expected(e)`, `r.to_expected()` (C++23), and
  `std::expected`'s method names (see [from-expected.md](from-expected.md)).
- Exceptions: `result::try_call<Ex>(f, args...)`, `result::catch_all(f)`,
  `result::catching<Ex>(f)`, `r.unwrap_or_throw()`.
- C APIs: `result::from_errno(ret)`, `result::from_errno_void(ret)`, `result::from_errc(...)`.
- `std::optional`: `result::ok_or(opt, e)`, `result::ok_or_else(opt, f)` (Rust's
  `Option::ok_or`).
- `std::error_code` out-parameters, as in `<filesystem>`: `result::with_ec([&](auto& ec) { ... })`
  returns `Err(ec)` if the function set it, otherwise `Ok` with what it returned.

### Combinators that replace a hand-written lambda

Each removes a lambda that chains otherwise spell out by hand. They follow `Result`'s rules for
value categories, `constexpr` and `noexcept`, and convert errors the way `RESULT_TRY` does.

| C++ | What it does |
| --- | --- |
| `r.and_also(f)` | `inspect` whose callback can fail: on `Ok(v)`, `f(v)` returns a `Result`; its error is returned, otherwise `Ok(v)` unchanged. Also on `Option` (`f` returns an `Option` or a `bool`) |
| `r.ensure(pred, make_err)` | `Option::filter` for `Result`: an `Ok` whose value fails `pred` becomes `Err(make_err(v))`, `Err(make_err())` or a ready-made `Err(make_err)`. `make_err` may return `fail(...)` |
| `r.recover(f)` | every error becomes `f(e)` or `f()`, which returns a `T` (always recovers) or a `Result<T, E>` (may fail again); the chain goes on |
| `r.recover_if(pred, f)` | the same for the errors that match `pred`; the others pass on untouched, the same object |
| `r.recover<X>(f)` | for `Result<T, Error>`: the errors converted from an `X` (`e.is<X>()`); `f` gets the original `const X&` |
| `r.err_into<E2>()`, `result::err_into<E2>` | `map_err(Into::into)`, with `RESULT_TRY`'s conversion; the function object works with `std::expected::transform_error` |
| `r.merge()` | the value from either side of a `Result<T, T>` (nightly Rust's `into_ok_or_err`) |
| `r.and_then_some(f, make_err)` | chain a lookup that returns an `Option` or a `std::optional`: `Some(u)` becomes `Ok(u)`, `None` becomes an `Err` from `make_err`, as for `ensure` |
| `result::try_transform<C>(rng, f)`, `result::try_transform_all<C>(rng, f)` | `collect` (or `collect_all`) over `rng` mapped with `f` |
| `rng \| result::try_map(f)` | `std::views::transform`, for pipes that end in `collect_to` or `collect_all_to` |
| `result::first_ok(rng)` | the first `Ok` of a range, read lazily, or `Err` with every error in order; for `Option`s, the first `Some` |
| `result::then(cond, f)`, `result::then_some(cond, v)` | Rust's `bool::then` and `bool::then_some`, in `<result/option.hpp>` |

### Releases that can fail: `<result/bracket.hpp>`

A destructor can't report an error, so RAII loses the failure of a release that is part of the
work: closing a file you wrote, `fsync`, committing a transaction. (For releases that can't fail,
a destructor stays the right answer.)

- `result::bracket(acquire, use, release)` (Haskell's `bracket`; also known as `with_resource`):
  `release` always runs once `acquire` succeeded, even when `use` throws. `use`'s error wins over
  `release`'s; a `result::Error` keeps the release error as a note (`Error::with_note`), and a
  fourth argument, `merge(use_error, release_error)`, combines them for other error types.
- `result::finally(f)`: a scope guard whose release returns a `Result`. `dismiss()` cancels it;
  `std::move(guard).release()` runs it now and returns the result. An error from the destructor
  goes to `result::set_release_error_handler`'s handler (dropped by default).
- `result::merge_errors(main, released)`: the same rule for code that releases by hand.

### Deferred work: `<result/lazy.hpp>`

`result::lazy(f)` wraps a callable without running it. `map`, `map_err`, `and_then`, `or_else`,
`inspect` and `inspect_err` return a new step, and `run()` runs it: `lazy(f).map(g).run()` is
`f().map(g)`. On top of that:

- `step.retry({.attempts = 3, .when = pred, .backoff = result::exponential(250ms), .on_retry = log})`
  runs again while it fails with an error worth retrying. The library never sleeps on its own:
  `result::exponential` and `result::fixed` are backoffs that do.
- `step.memoize()` keeps the first `Ok` and runs again after an `Err` (Rust's unstable
  `OnceCell::get_or_try_init`); `get()` returns `Result<const T&, E>`. `memoize_sync()` is the
  same for several threads, `memoize_errors()` keeps an `Err` too.
- `result::AnyLazy<R>` erases the step's type, for containers.
- `result::first_ok(step1, step2, ...)` runs fallbacks in turn, like `first_ok(range)`.

### Results with warnings: `<result/diagnosed.hpp>`

Rust's `std` has no such type (Haskell calls it `These`; compilers keep `Diagnostics`). Work that
succeeded, or failed, with something to say: a config parser that skips an unknown key, a
resolver that picks a version nobody pinned. Warnings are values, so nothing is printed until the
caller asks, and a test can check them.

- `result::Diagnosed<T, E, W = E>` is a `Result<T, E>` and an ordered list of `W`. `Ok(v)`,
  `Err(e)` and a `Result` convert to it with no warnings. `d.warn(w)`, `d.warn("unknown key
  `{}`", k)` (checked at compile time; an `Error` records where) and `d.warn_all(range)` add
  warnings; `warnings()`, `has_warnings()`, `warning_count()` and `take_warnings()` read them.
- `has_value()`, `value()`, `error()`, `value_or()`, `operator*`, `expect()` and the Rust names
  `is_ok()`, `is_err()` work as on a `Result`; `result()` gives the `Result` for everything else.
- `transform`, `transform_error` (and `map`, `map_err`), `inspect`, `inspect_err`,
  `map_warnings` and `inspect_warnings` keep the warnings. `and_then(f)` takes an `f` that returns
  a `Result` or a `Diagnosed`, whose warnings come after these; `or_else(f)` keeps the warnings of
  the failed attempt.
- Taking it apart: `into_result()` drops the warnings, `split()` returns both, `report(f)` calls
  `f` with each warning and returns the `Result` (the bridge to a logger), and `deny_warnings()`
  turns warnings into an `Err`, like `-Werror` (`Error::join` merges several `Error`s;
  `deny_warnings(f)` makes other errors).
- `?` doesn't accept a `Diagnosed`, as it would drop the warnings. In a function that returns
  one, collect them with `result::Warnings<W>`: `RESULT_TRY_ASSIGN(auto x,
  warnings.absorb(step()))` keeps `step`'s warnings, and on an error returns every warning with
  it; `std::move(warnings).with_value(v)` (or `with_error(e)`, `with_result(r)`) makes the
  function's `Diagnosed`. Or use `co_await step()`, which keeps them by itself;
  `co_await result::warning(w)` adds one.
- `result::collect_diagnosed<C>(range)` stops at the first error and keeps every warning up to it;
  `result::collect_all<C>(range)` keeps every error and every warning.
- `truncate_warnings(n)` keeps the first `n` and counts the rest.
- `std::format("{}", d)` prints `Ok(3) [2 warnings]`; `{:#}` lists the warnings, one per line.
- With no warnings, a chain of `and_then` costs the same as on a `Result`: an empty
  `std::vector` allocates nothing.

## `Option`

`<result/option.hpp>` has Rust's `std::option::Option<T>` as `result::Option<T>`, with the same
rules as `Result` (value categories, panics, `Debug`). `Some(x)` makes one, `None` is the empty one
(it is `std::nullopt`, so it also empties a `std::optional`), and `Option<T&>` holds a reference.

| Rust | C++ | Notes |
| --- | --- | --- |
| `is_some()`, `is_none()`, `is_some_and(f)`, `is_none_or(f)` | `has_value()` (or `if (o)`), `!o.has_value()`, `is_some_and(f)`, `is_none_or(f)` | `is_some()` and `is_none()` work too |
| `as_ref()`, `as_mut()`, `as_deref()`, `as_deref_mut()` | same | |
| `expect(msg)`, `unwrap()`, `unwrap_or(d)`, `unwrap_or_else(f)`, `unwrap_or_default()`, `unwrap_unchecked()` | `expect(msg)`, `value()`, `value_or(d)`, `unwrap_or_else(f)`, `unwrap_or_default()`, `unwrap_unchecked()` | `unwrap()` and `unwrap_or(d)` work too; `expect`'s message is the whole panic message, as in Rust |
| `map(f)`, `inspect(f)`, `map_or(d, f)`, `map_or_else(d, f)`, `map_or_default(f)` | `transform(f)`, `inspect(f)`, `map_or(d, f)`, `map_or_else(d, f)`, `map_or_default(f)` | `map(f)` works too; with a `void` function it gives `Option<Unit>` |
| `ok_or(e)`, `ok_or_else(f)` | same | return a `Result` |
| `and(o)`, `or(o)`, `xor(o)` | `and_(o)`, `or_(o)`, `xor_(o)` | C++ keywords |
| `and_then(f)`, `or_else(f)`, `filter(p)` | same | |
| `insert(v)`, `get_or_insert(v)`, `get_or_insert_default()`, `get_or_insert_with(f)` | same | return a reference to the value |
| `take()`, `take_if(p)`, `replace(v)` | same | |
| `zip(o)`, `zip_with(o, f)`, `unzip()` | same | Rust's tuples are `std::pair` |
| `copied()`, `cloned()`, `transpose()`, `flatten()` | same | |
| `iter()`, `iter_mut()`, `into_iter()`, `IntoIterator` | same, `begin()`/`end()` | |
| `PartialEq`, `PartialOrd`, `Hash`, `Debug` | `==`, `<=>`, `std::hash`, `std::formatter`, `operator<<` | `None` is less than every `Some` |
| `FromIterator`, `Sum`, `Product` | `result::collect<C>(range)`, `result::sum(range)`, `result::product(range)` | |
| `?` | `RESULT_TRY_ASSIGN`, `co_await` | in functions returning an `Option` or a `std::optional` |

It converts to and from `std::optional` implicitly and has `std::optional`'s spellings
(`has_value()`, `value()`, `value_or()`, `*o`, `o->m`, `transform()`, `reset()`, `emplace()`), so it
can replace one. It also compares with a bare value (`o == 3`), as `std::optional` does.

## Error handling like anyhow

`<result/error.hpp>` has `result::Error`, an owning error with a chain of messages, for
applications (anyhow's `Error`). It needs `<format>`.

| anyhow | C++ |
| --- | --- |
| `anyhow::Error` | `result::Error`, one pointer in size; `result::BasicError<Kind>` adds a kind (an enum) |
| `anyhow!("...", x)` | `result::Error(std::format(...))`, or `result::fail("...", x)`, which is `Err(...)` |
| `bail!(...)`, `ensure!(cond, ...)` | `RESULT_BAIL(...)`, `RESULT_ENSURE(cond, ...)` |
| `.context(msg)`, `.with_context(f)` | `r.context(msg)`, `r.with_context(f)`, on any `Result` whose error converts to `Error` |
| `?` converting any `std::error::Error` | `RESULT_TRY` converts exceptions, `std::error_code`, error-code enums and formattable types |
| `e.chain()`, `e.root_cause()` | same |
| `e.downcast_ref::<T>()`, `e.is::<T>()` | `e.downcast<T>()` (a pointer), `e.is<T>()`; no RTTI needed |
| `{}`, `{:#}` / `{:?}` | `{}` prints the chain on one line; `{:#}` one message per line, with where the error was created |

The kind is for programs that map errors to exit codes: `fail(Kind::Network, "...")` sets it,
`r.with_kind(k)` sets it unless an inner error already did (the innermost kind wins), and
`RESULT_MAIN` exits with `exit_code_of(kind)` when the kind's namespace declares that function.
`Error::join(errors)` merges the errors of `collect_all` into one.

## Not ported

`CloneFromCell`, `UseCloned`, `StructuralPartialEq` and the `Poll`/`Yeet` residuals have no C++
meaning, and C++ has no auto traits (`Send`, `Sync`, ...).

**Niches** are opt-in: C++ types don't say which of their values can't occur, so a
`result::niche_traits<T>` specialization declares one. Then `Option<T>` stores it for `None` and
`Result<void, T>` for `Ok`, and both are as small as `T`. `Option<T&>` needs none: a null
pointer is `None`. `Option<T*>` keeps its flag, because a null pointer is a valid `Some` in C++.
`Result<T, E>` with two non-empty payloads always has a flag, as in Rust.
