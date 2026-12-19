// Small functions to read the generated code of, and benchmarks that keep them honest.
//
//   cx asm benches/codegen.cpp unwrap_ok --release
//   cx asm benches/codegen.cpp chain --release
//
// What to expect at -O2/-O3:
// - unwrap_ok: a test of the flag and a load; the panic is a call to a cold function.
// - chain: no calls at all; the three steps are inlined into branches.
// - try_assign: the same code as the early returns written by hand, try_by_hand, with Clang. GCC
//   adds a few instructions, as `?` builds a new `Err` from the error instead of returning the
//   operand; both take the same time.
// - size_of_*: the sizes in the comments.

#include <benchmark/benchmark.h>

#include <cstdint>

#include <result/result.hpp>

using result::Err;
using result::Ok;
using result::Result;

using R = Result<int, int>;

static_assert(sizeof(R) == 8);                          // size_of_int_int: two ints
static_assert(sizeof(Result<void, int>) == 8);          // size_of_void_int: the error and the flag
static_assert(sizeof(Result<std::int64_t, char>) == 16); // the flag rounds up to the alignment

extern "C" {

[[gnu::noinline]] int unwrap_ok(const R& r) { return r.unwrap(); }

[[gnu::noinline]] int unwrap_or_zero(const R& r) { return r.unwrap_or(0); }

[[gnu::noinline]] R chain(R r) {
    return r.map([](int x) { return x + 1; }).and_then([](int x) { return x > 100 ? R(Err(x)) : R(Ok(x * 2)); }).map_err([](int e) {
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
    if (x.is_err()) {
        return x;
    }
    const R y = step(b);
    if (y.is_err()) {
        return y;
    }
    return Ok(x.unwrap_unchecked() + y.unwrap_unchecked());
}
}

namespace {

void BM_UnwrapOk(benchmark::State& state) {
    R r = Ok(static_cast<int>(state.range(0)));
    for (auto _ : state) {
        benchmark::DoNotOptimize(r);
        benchmark::DoNotOptimize(unwrap_ok(r));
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

BENCHMARK(BM_UnwrapOk)->Arg(1);
BENCHMARK(BM_Chain);
BENCHMARK(BM_TryAssign);
BENCHMARK(BM_TryByHand);

BENCHMARK_MAIN();
