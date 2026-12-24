# Coming from `std::expected`

`result::Result<T, E>` has `std::expected`'s names as well as Rust's, so most code written for
`std::expected` compiles unchanged. Every member of `std::expected`, and what it is on `Result`:

| `std::expected` | `Result` | Also spelled | Note |
| --- | --- | --- | --- |
| `has_value()`, `if (e)` | `has_value()`, `if (r)` | `is_ok()` | |
| `value()` | `value()` | `unwrap()` | panics instead of throwing `std::bad_expected_access` |
| `error()` | `error()` | `unwrap_err()` | panics on an `Ok` instead of being undefined |
| `*e`, `e->m` | `*r`, `r->m` | `unwrap_unchecked()` | undefined on an `Err` with `NDEBUG`, a panic without |
| `value_or(d)` | `value_or(d)` | `unwrap_or(d)` | |
| `error_or(d)` | `error_or(d)` | | the error, or `d` for an `Ok` |
| `transform(f)` | `transform(f)` | `map(f)` | |
| `transform_error(f)` | `transform_error(f)` | `map_err(f)` | |
| `and_then(f)` | `and_then(f)` | | Rust's name too |
| `or_else(f)` | `or_else(f)` | | Rust's name too |
| `emplace(args...)` | `emplace(args...)` | `r = Ok(...)` | only when building the value can't throw, as for `std::expected` |
| `swap(f)`, `std::swap(e, f)` | `swap(s)`, `std::swap(r, s)` | | |
| `e == f` | `r == s` | | `Result`s are also ordered: see below |
| `std::unexpected(x)` | `std::unexpected(x)` | `Err(x)` | C++23 |
| `e = std::unexpected(x)` | `r = std::unexpected(x)` | `r = Err(x)` | C++23 |
| `e == std::unexpected(x)` | `r == std::unexpected(x)` | `r == Err(x)` | C++23 |
| `std::expected<T, E>(std::in_place, args...)` | `Result<T, E>(std::in_place, args...)` | `Result<T, E>(in_place_ok, args...)` | |
| `std::expected<T, E>(std::unexpect, args...)` | `Result<T, E>(std::unexpect, args...)` | `Result<T, E>(in_place_err, args...)` | C++23 |
| `value_type`, `error_type`, `unexpected_type`, `rebind<U>` | the same | | |
| `std::expected<T, E> e = x;`, `return x;` | none | `Ok(x)` | on purpose: see "Where the meaning differs" |
| `e == x` | none | `r == Ok(x)`, `r.contains(x)` | on purpose: see "Where the meaning differs" |

Converting: `result::from_expected(e)` and `r.to_expected()` (or
`static_cast<std::expected<T, E>>(r)`), in C++23. `Err(e)` also converts to a `std::expected`.

## One function, before and after

Switching a function to `Result` changes its return type and the line that returns a value.
`std::unexpected` keeps working:

```cpp
// Before
std::expected<int, std::string> parse_port(std::string_view s) {
    int port = 0;
    auto [end, ec] = std::from_chars(s.data(), s.data() + s.size(), port);
    if (ec != std::errc() || end != s.data() + s.size()) {
        return std::unexpected("not a number: " + std::string(s));
    }
    if (port < 1 || port > 65535) {
        return std::unexpected(std::string("out of range"));
    }
    return port;
}

// After
result::Result<int, std::string> parse_port(std::string_view s) {
    int port = 0;
    auto [end, ec] = std::from_chars(s.data(), s.data() + s.size(), port);
    if (ec != std::errc() || end != s.data() + s.size()) {
        return std::unexpected("not a number: " + std::string(s));
    }
    if (port < 1 || port > 65535) {
        return std::unexpected(std::string("out of range"));
    }
    return result::Ok(port);   // a bare `return port;` doesn't compile: see below
}
```

Its callers compile unchanged:

```cpp
if (auto p = parse_port(text)) {
    std::printf("port %d\n", *p);
} else {
    std::printf("error: %s\n", p.error().c_str());
}
```

`std::expected`'s names and Rust's can be mixed, so a chain can be left as it is or rewritten
over time:

```cpp
int port = parse_port(text).transform([](int p) { return p + 1; }).value_or(80);
int same = parse_port(text).map([](int p) { return p + 1; }).unwrap_or(80);
```

The newer `std::expected` members work too:

```cpp
result::Result<std::string_view, int> state = std::unexpected(3);
int code = state.error_or(0);   // 3
state.emplace("ready");         // now Ok("ready")
```

## Moving one function at a time

A function that returns `Result` can call functions that still return `std::expected`, with
`RESULT_TRY_ASSIGN` taking either:

```cpp
std::expected<Config, std::string> read_config(std::string_view text);   // not moved yet

result::Result<Server, std::string> start(std::string_view text) {
    RESULT_TRY_ASSIGN(Config config, read_config(text));     // a std::expected
    RESULT_TRY_ASSIGN(int port, parse_port(config.port));    // a Result
    return result::Ok(Server{config.host, port});
}
```

Where a caller or a library still wants `std::expected`, convert at that boundary:

```cpp
std::expected<int, std::string> legacy = parse_port("8080").to_expected();
result::Result<int, std::string> back = result::from_expected(legacy);
```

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
`std::expected`'s `transform_error`, and so does `result::err_into<E2>`, which converts an error the
way `RESULT_TRY` does.

## Checks and error handling without a lambda

Two `or_else` and `and_then` patterns come up in almost every chain, and `Result` has a member for
each:

```cpp
// std::expected
auto cfg = parse(text)
               .and_then([](Config c) -> std::expected<Config, Error> {
                   if (c.port == 0) return std::unexpected(Error("port must be set"));
                   return c;
               })
               .or_else([](Error e) -> std::expected<Config, Error> {
                   if (e.is<NotFound>()) return default_config();
                   return std::unexpected(std::move(e));
               });

// Result
auto cfg = parse(text)
               .ensure([](const Config& c) { return c.port != 0; }, [] { return result::fail("port must be set"); })
               .recover<NotFound>([] { return default_config(); });
```

`ensure` turns an `Ok` into an `Err` when a check fails. `recover_if(pred, f)` (and `recover<X>(f)`
for `result::Error`) handles only the errors it matches and passes the others on untouched, where
`or_else` has to rebuild them; `recover(f)` handles every error, with `f` returning a plain value.
`and_also(f)` runs a check that can fail and keeps the value.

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
   `Result<std::string, std::string>` unambiguous. The error side needs no change:
   `return std::unexpected(e);` works, and so does `return Err(e);`.
2. **No comparison with a bare value.** `e == 3` works for `std::expected`; for `Result`, write
   `r == Ok(3)` (or `r.contains(3)`).
3. **Ordering.** `Result`s are ordered like Rust's: every `Ok` is less than every `Err`.
   `std::expected` has no ordering.
4. **Failed access panics.** `value()` on an `Err` (and `error()` on an `Ok`) call the panic
   handler, which throws `result::BadResultAccess` by default, with Rust's message and the call
   site. `std::expected` throws `std::bad_expected_access<E>` (or is undefined for `error()`), so
   `catch` blocks need the new type:

   ```cpp
   try {
       int port = parse_port("x").value();
   } catch (const result::BadResultAccess& e) {   // was: std::bad_expected_access<std::string>
       std::puts(e.what());   // called `Result::unwrap()` on an `Err` value: "not a number: x" at main.cpp:12:38
   }
   ```

   Without exceptions (`-fno-exceptions` or `RESULT_NO_EXCEPTIONS`), the message is printed and
   the program aborts.

Also new compared to `std::expected`: reference payloads (`Result<T&, E>`), `void` errors as
`result::Unit`, the `?` operator (`RESULT_TRY_ASSIGN`, `co_await`), collecting ranges, and
formatting.
