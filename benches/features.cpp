// What the newer features cost, each against what it replaces:
// - result::Option against std::optional, with hand-written checks and (C++23) with its methods;
// - niche storage (Option<Fd> is 4 bytes) against a flag (std::optional<Fd> is 8), over 1 Mi values;
// - the failure path of result::Error (heap, context) against std::string and enum errors;
// - RESULT_TRY_ASSIGN on std::expected against the hand-written early return (C++23);
// - collect_all against collect;
// - a Diagnosed chain that doesn't warn against the same chain on Result.
// Arguments are the percentage of failing inputs (0, 1, 50).
//
//   cx bench --release --bench features
//   cx bench --profile release-cxx23 --bench features     with the std::expected benchmarks

#include <benchmark/benchmark.h>

#include <cstdint>
#include <optional>
#include <random>
#include <ranges>
#include <string>
#include <vector>

#include <result/diagnosed.hpp>
#include <result/error.hpp>
#include <result/option.hpp>

#if defined(__cpp_lib_expected)
#include <expected>
#endif

using result::Err;
using result::Ok;
using result::Option;
using result::Result;

namespace {

/** @brief 1024 inputs with `fail_percent` percent invalid numbers, from a fixed seed. */
std::vector<std::string> inputs(std::int64_t fail_percent) {
    std::mt19937 rng(42);
    std::uniform_int_distribution<int> percent(0, 99);
    std::uniform_int_distribution<int> number(0, 99999);
    std::vector<std::string> out;
    out.reserve(1024);
    for (int i = 0; i < 1024; ++i) {
        out.push_back(percent(rng) < fail_percent ? std::string("12x4") : std::to_string(number(rng)));
    }
    return out;
}

/** @brief The digits of `s` as a number, or -1. */
int digits(const std::string& s) noexcept {
    if (s.empty()) {
        return -1;
    }
    int n = 0;
    for (char c : s) {
        if (c < '0' || c > '9') {
            return -1;
        }
        n = n * 10 + (c - '0');
    }
    return n;
}

void items(benchmark::State& state, std::size_t n) {
    state.SetItemsProcessed(state.iterations() * static_cast<std::int64_t>(n));
}

// --- Option against std::optional ---------------------------------------------------------------

Option<int> parse_option(const std::string& s) noexcept {
    const int n = digits(s);
    return n < 0 ? Option<int>() : Option<int>(n);
}

std::optional<int> parse_optional(const std::string& s) noexcept {
    const int n = digits(s);
    return n < 0 ? std::nullopt : std::optional<int>(n);
}

void BM_OptionChain(benchmark::State& state) {
    const auto data = inputs(state.range(0));
    for (auto _ : state) {
        std::int64_t sum = 0;
        for (const auto& s : data) {
            sum += parse_option(s).filter([](int n) { return n % 3 != 0; }).transform([](int n) { return n * 2; }).value_or(0);
        }
        benchmark::DoNotOptimize(sum);
    }
    items(state, data.size());
}

void BM_StdOptionalByHand(benchmark::State& state) {
    const auto data = inputs(state.range(0));
    for (auto _ : state) {
        std::int64_t sum = 0;
        for (const auto& s : data) {
            // Not `const std::optional<int> n`: for a `const` optional, GCC 15 stores it to the
            // stack in two parts and reads it back in one, a store-forwarding stall that makes
            // this loop twice as slow. Clang compiles both the same.
            std::optional<int> n = parse_optional(s);
            if (n && *n % 3 != 0) {
                sum += *n * 2;
            }
        }
        benchmark::DoNotOptimize(sum);
    }
    items(state, data.size());
}

#if defined(__cpp_lib_optional) && __cpp_lib_optional >= 202110L
void BM_StdOptionalChain(benchmark::State& state) {
    const auto data = inputs(state.range(0));
    for (auto _ : state) {
        std::int64_t sum = 0;
        for (const auto& s : data) {
            sum += parse_optional(s)
                       .and_then([](int n) { return n % 3 != 0 ? std::optional<int>(n) : std::nullopt; })
                       .transform([](int n) { return n * 2; })
                       .value_or(0);
        }
        benchmark::DoNotOptimize(sum);
    }
    items(state, data.size());
}
#endif

// --- niche storage ------------------------------------------------------------------------------

struct Fd {
    int value;
};

} // namespace

template <>
struct result::niche_traits<Fd> {
    static constexpr Fd invalid() noexcept { return Fd{-1}; }
    static constexpr bool is_invalid(const Fd& fd) noexcept { return fd.value == -1; }
};

namespace {

static_assert(sizeof(Option<Fd>) == 4 && sizeof(std::optional<Fd>) == 8);

constexpr std::size_t big = std::size_t{1} << 20;

template <class Opt>
std::vector<Opt> fds() {
    std::vector<Opt> out(big);
    for (std::size_t i = 0; i < big; ++i) {
        if (i % 4 != 0) {
            out[i] = Fd{static_cast<int>(i)};
        }
    }
    return out;
}

void BM_SumOptionNiche(benchmark::State& state) {
    const auto data = fds<Option<Fd>>();
    for (auto _ : state) {
        std::int64_t sum = 0;
        for (const auto& fd : data) {
            sum += fd.has_value() ? fd->value : 0;
        }
        benchmark::DoNotOptimize(sum);
    }
    items(state, big);
    state.SetBytesProcessed(state.iterations() * static_cast<std::int64_t>(big * sizeof(Option<Fd>)));
}

void BM_SumStdOptional(benchmark::State& state) {
    const auto data = fds<std::optional<Fd>>();
    for (auto _ : state) {
        std::int64_t sum = 0;
        for (const auto& fd : data) {
            sum += fd.has_value() ? fd->value : 0;
        }
        benchmark::DoNotOptimize(sum);
    }
    items(state, big);
    state.SetBytesProcessed(state.iterations() * static_cast<std::int64_t>(big * sizeof(std::optional<Fd>)));
}

// --- the failure path of result::Error ----------------------------------------------------------

enum class ParseError : std::uint8_t { NotANumber };

Result<int, ParseError> parse_enum(const std::string& s) noexcept {
    const int n = digits(s);
    return n < 0 ? Result<int, ParseError>(Err(ParseError::NotANumber)) : Result<int, ParseError>(Ok(n));
}

Result<int, std::string> parse_string(const std::string& s) {
    const int n = digits(s);
    return n < 0 ? Result<int, std::string>(Err("not a number: " + s)) : Result<int, std::string>(Ok(n));
}

Result<int, result::Error> parse_error(const std::string& s) {
    const int n = digits(s);
    RESULT_ENSURE(n >= 0, "not a number: {}", s);
    return Ok(n);
}

Result<int, result::Error> load_error(const std::string& s) { return parse_error(s).context("reading the port"); }

template <class Parse>
void run_parse(benchmark::State& state, Parse parse) {
    const auto data = inputs(state.range(0));
    for (auto _ : state) {
        std::int64_t sum = 0;
        for (const auto& s : data) {
            sum += parse(s).value_or(0);
        }
        benchmark::DoNotOptimize(sum);
    }
    items(state, data.size());
}

void BM_ErrorEnum(benchmark::State& state) { run_parse(state, parse_enum); }
void BM_ErrorString(benchmark::State& state) { run_parse(state, parse_string); }
void BM_ErrorWithContext(benchmark::State& state) { run_parse(state, load_error); }

// --- ? on std::expected -------------------------------------------------------------------------

#if defined(__cpp_lib_expected)
std::expected<int, ParseError> parse_expected(const std::string& s) noexcept {
    const int n = digits(s);
    if (n < 0) {
        return std::unexpected(ParseError::NotANumber);
    }
    return n;
}

std::expected<int, ParseError> add_try(const std::string& a, const std::string& b) noexcept {
    RESULT_TRY_ASSIGN(int x, parse_expected(a));
    RESULT_TRY_ASSIGN(int y, parse_expected(b));
    return x + y;
}

std::expected<int, ParseError> add_by_hand(const std::string& a, const std::string& b) noexcept {
    auto x = parse_expected(a);
    if (!x) {
        return std::unexpected(x.error());
    }
    auto y = parse_expected(b);
    if (!y) {
        return std::unexpected(y.error());
    }
    return *x + *y;
}

template <class Add>
void run_add(benchmark::State& state, Add add) {
    const auto data = inputs(state.range(0));
    for (auto _ : state) {
        std::int64_t sum = 0;
        for (std::size_t i = 0; i + 1 < data.size(); i += 2) {
            sum += add(data[i], data[i + 1]).value_or(0);
        }
        benchmark::DoNotOptimize(sum);
    }
    items(state, data.size() / 2);
}

void BM_ExpectedTryAssign(benchmark::State& state) { run_add(state, add_try); }
void BM_ExpectedByHand(benchmark::State& state) { run_add(state, add_by_hand); }
BENCHMARK(BM_ExpectedTryAssign)->Arg(0)->Arg(1)->Arg(50);
BENCHMARK(BM_ExpectedByHand)->Arg(0)->Arg(1)->Arg(50);
#endif

// --- collect_all against collect ----------------------------------------------------------------

void BM_Collect(benchmark::State& state) {
    const auto data = inputs(state.range(0));
    for (auto _ : state) {
        auto r = result::collect<std::vector<int>>(data | std::views::transform(parse_enum));
        benchmark::DoNotOptimize(r);
    }
    items(state, data.size());
}

void BM_CollectAll(benchmark::State& state) {
    const auto data = inputs(state.range(0));
    for (auto _ : state) {
        auto r = result::collect_all<std::vector<int>>(data | std::views::transform(parse_enum));
        benchmark::DoNotOptimize(r);
    }
    items(state, data.size());
}

// --- Diagnosed against Result -------------------------------------------------------------------

/** @brief Three steps: parse, halve if even (else fail), add one. */
template <class R>
R chain(const std::string& s) {
    return R(parse_enum(s))
        .and_then([](int n) { return n % 2 == 0 ? Result<int, ParseError>(Ok(n / 2)) : Result<int, ParseError>(Err(ParseError::NotANumber)); })
        .and_then([](int n) { return Result<int, ParseError>(Ok(n + 1)); })
        .and_then([](int n) { return Result<int, ParseError>(Ok(n * 3)); });
}

void BM_ResultChain(benchmark::State& state) { run_parse(state, chain<Result<int, ParseError>>); }
void BM_DiagnosedChain(benchmark::State& state) { run_parse(state, chain<result::Diagnosed<int, ParseError>>); }

} // namespace

BENCHMARK(BM_OptionChain)->Arg(0)->Arg(1)->Arg(50);
BENCHMARK(BM_StdOptionalByHand)->Arg(0)->Arg(1)->Arg(50);
#if defined(__cpp_lib_optional) && __cpp_lib_optional >= 202110L
BENCHMARK(BM_StdOptionalChain)->Arg(0)->Arg(1)->Arg(50);
#endif
BENCHMARK(BM_SumOptionNiche);
BENCHMARK(BM_SumStdOptional);
BENCHMARK(BM_ErrorEnum)->Arg(0)->Arg(1)->Arg(50);
BENCHMARK(BM_ErrorString)->Arg(0)->Arg(1)->Arg(50);
BENCHMARK(BM_ErrorWithContext)->Arg(0)->Arg(1)->Arg(50);
BENCHMARK(BM_Collect)->Arg(0)->Arg(1)->Arg(50);
BENCHMARK(BM_CollectAll)->Arg(0)->Arg(1)->Arg(50);
BENCHMARK(BM_ResultChain)->Arg(0)->Arg(1)->Arg(50);
BENCHMARK(BM_DiagnosedChain)->Arg(0)->Arg(1)->Arg(50);

BENCHMARK_MAIN();
