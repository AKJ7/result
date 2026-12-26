// What error handling costs: the same parse-and-sum loop written with Result (RESULT_TRY_ASSIGN,
// and_then, co_await), std::expected (C++23), error codes and exceptions, with 0%, 1% and 50% of
// the inputs failing.
//
//   cx bench
//   cx bench --save-baseline main        then, on a branch:   cx bench --baseline main

#include <benchmark/benchmark.h>

#include <cstdint>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

#include <result/coro.hpp>
#include <result/result.hpp>

#if defined(__cpp_lib_expected)
#include <expected>
#endif

using result::Err;
using result::Ok;
using result::Result;

namespace {

enum class ParseError : std::uint8_t { Empty, NotANumber };

/** @brief Inputs with `fail_percent` percent invalid numbers, from a fixed seed. */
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

// --- the parsers, one per style -----------------------------------------------------------------

Result<int, ParseError> parse_result(const std::string& s) noexcept {
    if (s.empty()) {
        return Err(ParseError::Empty);
    }
    int n = 0;
    for (char c : s) {
        if (c < '0' || c > '9') {
            return Err(ParseError::NotANumber);
        }
        n = n * 10 + (c - '0');
    }
    return Ok(n);
}

ParseError parse_code(const std::string& s, int& out) noexcept {
    if (s.empty()) {
        return ParseError::Empty;
    }
    int n = 0;
    for (char c : s) {
        if (c < '0' || c > '9') {
            return ParseError::NotANumber;
        }
        n = n * 10 + (c - '0');
    }
    out = n;
    return static_cast<ParseError>(255);
}

int parse_throw(const std::string& s) {
    if (s.empty()) {
        throw std::invalid_argument("empty");
    }
    int n = 0;
    for (char c : s) {
        if (c < '0' || c > '9') {
            throw std::invalid_argument("not a number");
        }
        n = n * 10 + (c - '0');
    }
    return n;
}

// --- one step that adds two parsed numbers, per style --------------------------------------------

Result<int, ParseError> add_try(const std::string& a, const std::string& b) noexcept {
    RESULT_TRY_ASSIGN(int x, parse_result(a));
    RESULT_TRY_ASSIGN(int y, parse_result(b));
    return Ok(x + y);
}

Result<int, ParseError> add_chain(const std::string& a, const std::string& b) noexcept {
    return parse_result(a).and_then([&](int x) { return parse_result(b).transform([x](int y) { return x + y; }); });
}

Result<int, ParseError> add_coro(const std::string& a, const std::string& b) {
    int x = co_await parse_result(a);
    int y = co_await parse_result(b);
    co_return x + y;
}

#if defined(__cpp_lib_expected)
std::expected<int, ParseError> parse_expected(const std::string& s) noexcept {
    if (s.empty()) {
        return std::unexpected(ParseError::Empty);
    }
    int n = 0;
    for (char c : s) {
        if (c < '0' || c > '9') {
            return std::unexpected(ParseError::NotANumber);
        }
        n = n * 10 + (c - '0');
    }
    return n;
}

std::expected<int, ParseError> add_expected(const std::string& a, const std::string& b) noexcept {
    return parse_expected(a).and_then([&](int x) { return parse_expected(b).transform([x](int y) { return x + y; }); });
}
#endif

bool add_code(const std::string& a, const std::string& b, int& out) noexcept {
    int x = 0;
    int y = 0;
    if (parse_code(a, x) != static_cast<ParseError>(255) || parse_code(b, y) != static_cast<ParseError>(255)) {
        return false;
    }
    out = x + y;
    return true;
}

int add_throw(const std::string& a, const std::string& b) { return parse_throw(a) + parse_throw(b); }

// --- the benchmarks -----------------------------------------------------------------------------

// `Add` is a template argument, not a function pointer parameter: every benchmark gets its own
// loop with the step inlined, as in real code, instead of an indirect call shared by all of them.
template <auto Add>
void run_result(benchmark::State& state) {
    const auto data = inputs(state.range(0));
    for (auto _ : state) {
        std::int64_t sum = 0;
        for (std::size_t i = 0; i + 1 < data.size(); i += 2) {
            sum += Add(data[i], data[i + 1]).value_or(0);
        }
        benchmark::DoNotOptimize(sum);
    }
    state.SetItemsProcessed(state.iterations() * static_cast<std::int64_t>(data.size() / 2));
}

void BM_ResultTry(benchmark::State& state) { run_result<add_try>(state); }
void BM_ResultAndThen(benchmark::State& state) { run_result<add_chain>(state); }
void BM_ResultCoAwait(benchmark::State& state) { run_result<add_coro>(state); }

#if defined(__cpp_lib_expected)
void BM_Expected(benchmark::State& state) {
    const auto data = inputs(state.range(0));
    for (auto _ : state) {
        std::int64_t sum = 0;
        for (std::size_t i = 0; i + 1 < data.size(); i += 2) {
            sum += add_expected(data[i], data[i + 1]).value_or(0);
        }
        benchmark::DoNotOptimize(sum);
    }
    state.SetItemsProcessed(state.iterations() * static_cast<std::int64_t>(data.size() / 2));
}
BENCHMARK(BM_Expected)->Arg(0)->Arg(1)->Arg(50);
#endif

void BM_ErrorCode(benchmark::State& state) {
    const auto data = inputs(state.range(0));
    for (auto _ : state) {
        std::int64_t sum = 0;
        for (std::size_t i = 0; i + 1 < data.size(); i += 2) {
            int v = 0;
            sum += add_code(data[i], data[i + 1], v) ? v : 0;
        }
        benchmark::DoNotOptimize(sum);
    }
    state.SetItemsProcessed(state.iterations() * static_cast<std::int64_t>(data.size() / 2));
}

void BM_Exception(benchmark::State& state) {
    const auto data = inputs(state.range(0));
    for (auto _ : state) {
        std::int64_t sum = 0;
        for (std::size_t i = 0; i + 1 < data.size(); i += 2) {
            try {
                sum += add_throw(data[i], data[i + 1]);
            } catch (const std::invalid_argument&) {
            }
        }
        benchmark::DoNotOptimize(sum);
    }
    state.SetItemsProcessed(state.iterations() * static_cast<std::int64_t>(data.size() / 2));
}

} // namespace

BENCHMARK(BM_ResultTry)->Arg(0)->Arg(1)->Arg(50);
BENCHMARK(BM_ResultAndThen)->Arg(0)->Arg(1)->Arg(50);
BENCHMARK(BM_ResultCoAwait)->Arg(0)->Arg(1)->Arg(50);
BENCHMARK(BM_ErrorCode)->Arg(0)->Arg(1)->Arg(50);
BENCHMARK(BM_Exception)->Arg(0)->Arg(1)->Arg(50);

BENCHMARK_MAIN();
