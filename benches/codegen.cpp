// Small functions to read the generated code of, and benchmarks that keep them honest.
//
//   cx asm benches/codegen.cpp value_ok --release
//   cx asm benches/codegen.cpp chain --release
//
// What to expect at -O2/-O3:
// - value_ok: a test of the flag and a load; the panic is a call to a cold function.
// - chain: no calls at all; the three steps are inlined into branches.
// - try_assign: the same code as the early returns written by hand, try_by_hand, with Clang. GCC
//   adds a few instructions, as `?` builds a new `Err` from the error instead of returning the
//   operand; both take the same time.
// - size_of_*: the sizes in the comments.
// - combinators and combinators_by_hand: the same branches; ensure, and_also and recover_if add no
//   calls. Clang's combinators version is about 15% faster, GCC's about 7% slower (it moves the
//   packed Result between registers a few more times).
// - lazy_map and eager_map: the same code; a Lazy step adds nothing once inlined.

#include <benchmark/benchmark.h>

#include <cstdint>

#include <result/lazy.hpp>
#include <result/result.hpp>

using result::Err;
using result::Ok;
using result::Result;

using R = Result<int, int>;

static_assert(sizeof(R) == 8);                          // size_of_int_int: two ints
static_assert(sizeof(Result<void, int>) == 8);          // size_of_void_int: the error and the flag
static_assert(sizeof(Result<std::int64_t, char>) == 16); // the flag rounds up to the alignment

extern "C" {

[[gnu::noinline]] int value_ok(const R& r) { return r.value(); }

[[gnu::noinline]] int value_or_zero(const R& r) { return r.value_or(0); }

[[gnu::noinline]] R chain(R r) {
    return r.transform([](int x) { return x + 1; }).and_then([](int x) { return x > 100 ? R(Err(x)) : R(Ok(x * 2)); }).transform_error([](int e) {
        return -e;
    });
}

[[gnu::noinline]] R step(int x) { return x < 0 ? R(Err(x)) : R(Ok(x)); }

[[gnu::noinline]] R try_assign(int a, int b) {
    RESULT_TRY_ASSIGN(int x, step(a));
    RESULT_TRY_ASSIGN(int y, step(b));
    return Ok(x + y);
}

[[gnu::noinline]] R try_by_hand(int a, int b) {
    const R x = step(a);
    if (!x.has_value()) {
        return x;
    }
    const R y = step(b);
    if (!y.has_value()) {
        return y;
    }
    return Ok(x.unwrap_unchecked() + y.unwrap_unchecked());
}

[[gnu::noinline]] Result<void, int> check(int x) { return x % 7 == 0 ? Result<void, int>(Err(7)) : Result<void, int>(Ok()); }

[[gnu::noinline]] R combinators(R r) {
    return r.and_also(check).ensure([](int x) { return x != 0; }, 1).recover_if([](int e) { return e == 1; }, [] { return 42; });
}

[[gnu::noinline]] R combinators_by_hand(R r) {
    return r
        .and_then([](int x) -> R {
            if (!check(x).has_value()) {
                return Err(7);
            }
            return Ok(x);
        })
        .and_then([](int x) -> R {
            if (x == 0) {
                return Err(1);
            }
            return Ok(x);
        })
        .or_else([](int e) -> R {
            if (e == 1) {
                return Ok(42);
            }
            return Err(e);
        });
}

[[gnu::noinline]] R lazy_map(int a) {
    return result::lazy([a] { return step(a); }).map([](int x) { return x * 3; }).run();
}

[[gnu::noinline]] R eager_map(int a) {
    return step(a).transform([](int x) { return x * 3; });
}
}

namespace {

void BM_ValueOk(benchmark::State& state) {
    R r = Ok(static_cast<int>(state.range(0)));
    for (auto _ : state) {
        benchmark::DoNotOptimize(r);
        benchmark::DoNotOptimize(value_ok(r));
    }
}

void BM_Chain(benchmark::State& state) {
    int i = 0;
    for (auto _ : state) {
        benchmark::DoNotOptimize(chain(R(Ok(i++ & 127))));
    }
}

void BM_TryAssign(benchmark::State& state) {
    int i = 0;
    for (auto _ : state) {
        benchmark::DoNotOptimize(try_assign(i, (i & 7) - 1));
        ++i;
    }
}

void BM_TryByHand(benchmark::State& state) {
    int i = 0;
    for (auto _ : state) {
        benchmark::DoNotOptimize(try_by_hand(i, (i & 7) - 1));
        ++i;
    }
}

} // namespace

void BM_Combinators(benchmark::State& state) {
    int i = 0;
    for (auto _ : state) {
        benchmark::DoNotOptimize(combinators(R(Ok(i++ & 127))));
    }
}

void BM_CombinatorsByHand(benchmark::State& state) {
    int i = 0;
    for (auto _ : state) {
        benchmark::DoNotOptimize(combinators_by_hand(R(Ok(i++ & 127))));
    }
}

void BM_LazyMap(benchmark::State& state) {
    int i = 0;
    for (auto _ : state) {
        benchmark::DoNotOptimize(lazy_map((i++ & 127) - 8));
    }
}

void BM_EagerMap(benchmark::State& state) {
    int i = 0;
    for (auto _ : state) {
        benchmark::DoNotOptimize(eager_map((i++ & 127) - 8));
    }
}

BENCHMARK(BM_ValueOk)->Arg(1);
BENCHMARK(BM_Chain);
BENCHMARK(BM_TryAssign);
BENCHMARK(BM_TryByHand);
BENCHMARK(BM_Combinators);
BENCHMARK(BM_CombinatorsByHand);
BENCHMARK(BM_LazyMap);
BENCHMARK(BM_EagerMap);

BENCHMARK_MAIN();
