// Lazy: deferred steps, their combinators, retry, memoize (also across threads), AnyLazy and
// first_ok over steps.

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <result/error.hpp>
#include <result/lazy.hpp>
#include <result/option.hpp>

#include "support/types.hpp"

using namespace test;
using namespace std::chrono_literals;
using result::None;
using result::Option;
using result::Some;

namespace {

using R = Result<int, std::string>;

R parse(const std::string& s) {
    if (s.empty() || s.find_first_not_of("0123456789") != std::string::npos) {
        return Err("not a number: " + s);
    }
    return Ok(std::stoi(s));
}

R half(int x) {
    if (x % 2 != 0) {
        return Err(std::to_string(x) + " is odd");
    }
    return Ok(x / 2);
}

/** @brief A step that counts its runs and returns the results it is given, then the last one again. */
struct Script {
    std::shared_ptr<int> runs = std::make_shared<int>(0);
    std::vector<R> results;

    R operator()() const {
        const auto i = static_cast<std::size_t>((*runs)++);
        return results[i < results.size() ? i : results.size() - 1];
    }
};

// --- run and the combinators --------------------------------------------------------------------

TEST(Lazy, RunsOnlyWhenAskedAndEveryTime) {
    int runs = 0;
    auto step = result::lazy([&] {
                    ++runs;
                    return R(Ok(4));
                }).map([](int x) { return x + 1; });
    EXPECT_EQ(runs, 0);
    EXPECT_EQ(step.run(), Ok(5));
    EXPECT_EQ(step(), Ok(5));
    EXPECT_EQ(runs, 2);
}

TEST(Lazy, LawsHoldAfterRun) {
    for (const std::string s : {"8", "6", "3", "x"}) {
        auto f = [s] { return parse(s); };
        auto to_string = [](int x) { return std::to_string(x); };
        auto fallback = [](const std::string&) { return R(Ok(0)); };
        EXPECT_EQ(result::lazy(f).map(to_string).run(), f().map(to_string));
        EXPECT_EQ(result::lazy(f).and_then(half).run(), f().and_then(half));
        EXPECT_EQ(result::lazy(f).or_else(fallback).run(), f().or_else(fallback));
        EXPECT_EQ(result::lazy(f).map_err([](std::string e) { return e.size(); }).run(),
                  f().map_err([](std::string e) { return e.size(); }));
    }
}

TEST(Lazy, AndThenRunsALazyCallback) {
    int inner_runs = 0;
    auto step = result::lazy([] { return R(Ok(3)); }).and_then([&](int x) {
        return result::lazy([x, &inner_runs] {
            ++inner_runs;
            return R(Ok(x * 10));
        });
    });
    EXPECT_EQ(inner_runs, 0);
    EXPECT_EQ(step.run(), Ok(30));
    EXPECT_EQ(inner_runs, 1);
    auto recovered = result::lazy([] { return R(Err(std::string("e"))); }).or_else([](const std::string&) {
        return result::lazy([] { return R(Ok(1)); });
    });
    EXPECT_EQ(recovered.run(), Ok(1));
}

TEST(Lazy, InspectRunsWithEachRun) {
    int seen = 0;
    int errors = 0;
    auto step = result::lazy([] { return R(Ok(2)); })
                    .inspect([&](int x) { seen += x; })
                    .inspect_err([&](const std::string&) { ++errors; });
    EXPECT_EQ(seen, 0);
    EXPECT_EQ(step.run(), Ok(2));
    EXPECT_EQ(step.run(), Ok(2));
    EXPECT_EQ(seen, 4);
    EXPECT_EQ(errors, 0);
}

TEST(Lazy, CopiesRunIndependently) {
    auto step = result::lazy([] { return R(Ok(1)); }).map([](int x) { return x + 1; });
    const auto copy = step;
    EXPECT_EQ(copy.run(), Ok(2));
    EXPECT_EQ(step.run(), Ok(2));
    EXPECT_EQ(result::lazy(step).run(), Ok(2));   // a Lazy isn't wrapped twice
    static_assert(std::is_same_v<decltype(result::lazy(step)), decltype(step)>);
}

TEST(Lazy, AnyResultType) {
    EXPECT_EQ(result::lazy([] { return Some(2); }).map([](int x) { return x * 2; }).run(), Some(4));
    EXPECT_EQ(result::lazy([] { return 7; }).run(), 7);
}

constexpr bool lazy_in_constexpr() {
    auto step = result::lazy([] { return Result<int, int>(Ok(2)); }).map([](int x) { return x * 3; });
    return step.run() == Ok(6);
}
static_assert(lazy_in_constexpr());

// --- retry --------------------------------------------------------------------------------------

TEST(Retry, SucceedsOnTheFirstSecondAndLastAttempt) {
    for (std::size_t failures = 0; failures < 3; ++failures) {
        Script script;
        for (std::size_t i = 0; i < failures; ++i) {
            script.results.emplace_back(Err(std::string("busy")));
        }
        script.results.emplace_back(Ok(1));
        auto step = result::lazy(script);
        EXPECT_EQ(step.retry({.attempts = 3}), Ok(1)) << failures;
        EXPECT_EQ(*script.runs, static_cast<int>(failures) + 1);
    }
}

TEST(Retry, GivesUpAfterTheAttempts) {
    Script script{.results = {Err(std::string("busy"))}};
    auto r = result::lazy(script).retry({.attempts = 4});
    EXPECT_EQ(r, Err(std::string("busy")));
    EXPECT_EQ(*script.runs, 4);
    Script once{.results = {Err(std::string("busy"))}};
    EXPECT_TRUE(result::lazy(once).retry({.attempts = 0}).is_err());
    EXPECT_EQ(*once.runs, 1);
}

TEST(Retry, WhenFalseStopsAtOnce) {
    Script script{.results = {Err(std::string("fatal")), Ok(1)}};
    auto r = result::lazy(script).retry({.attempts = 5, .when = [](const std::string& e) { return e == "busy"; }});
    EXPECT_EQ(r, Err(std::string("fatal")));
    EXPECT_EQ(*script.runs, 1);
}

TEST(Retry, CallsOnRetryAndBackoffWithTheRightCounts) {
    Script script{.results = {Err(std::string("a")), Err(std::string("b")), Err(std::string("c"))}};
    std::vector<std::pair<std::string, unsigned>> retries;
    std::vector<unsigned> waits;
    auto r = result::lazy(script).retry({
        .attempts = 3,
        .backoff = [&](unsigned retry) { waits.push_back(retry); },
        .on_retry = [&](const std::string& e, unsigned left) { retries.emplace_back(e, left); },
    });
    EXPECT_EQ(r, Err(std::string("c")));
    EXPECT_EQ(retries, (std::vector<std::pair<std::string, unsigned>>{{"a", 2U}, {"b", 1U}}));
    EXPECT_EQ(waits, (std::vector<unsigned>{1, 2}));
}

TEST(Retry, DefaultsAndBackoffs) {
    Script script{.results = {Err(std::string("a")), Err(std::string("b")), Ok(3)}};
    EXPECT_EQ(result::lazy(script).retry(), Ok(3));   // 3 attempts, every error

    const auto start = std::chrono::steady_clock::now();
    auto exponential = result::exponential(1ms, 4ms);
    exponential(1);   // 1 ms
    exponential(3);   // 4 ms
    exponential(9);   // capped at 4 ms
    result::fixed(1ms)(5);
    EXPECT_GE(std::chrono::steady_clock::now() - start, 10ms);
}

// --- memoize ------------------------------------------------------------------------------------

TEST(Memoize, KeepsTheFirstOk) {
    int runs = 0;
    auto config = result::lazy([&] {
                      ++runs;
                      return Result<std::string, int>(Ok(std::string("cfg")));
                  }).memoize();
    EXPECT_FALSE(config.has_value());
    Result<const std::string&, int> a = config.get();
    Result<const std::string&, int> b = config.get();
    EXPECT_EQ(runs, 1);
    EXPECT_EQ(&*a, &*b);   // both refer to the kept value
    EXPECT_EQ(*a, "cfg");
    EXPECT_TRUE(config.has_value());
}

TEST(Memoize, RunsAgainAfterEachErr) {
    Script script{.results = {Err(std::string("a")), Err(std::string("b")), Ok(9)}};
    auto memo = result::lazy(script).memoize();
    EXPECT_EQ(memo.get(), Err(std::string("a")));
    EXPECT_EQ(memo.get(), Err(std::string("b")));
    EXPECT_EQ(memo.get(), Ok(9));
    EXPECT_EQ(memo.get(), Ok(9));
    EXPECT_EQ(*script.runs, 3);
}

TEST(Memoize, ResetForgets) {
    Script script{.results = {Ok(1), Ok(2)}};
    auto memo = result::lazy(script).memoize();
    EXPECT_EQ(memo.get(), Ok(1));
    memo.reset();
    EXPECT_FALSE(memo.has_value());
    EXPECT_EQ(memo.get(), Ok(2));
}

TEST(Memoize, ErrorsWhenAsked) {
    Script script{.results = {Err(std::string("final")), Ok(1)}};
    auto memo = result::lazy(script).memoize_errors();
    const R& a = memo.get();
    const R& b = memo.get();
    EXPECT_EQ(a, Err(std::string("final")));
    EXPECT_EQ(&a, &b);
    EXPECT_EQ(*script.runs, 1);
}

TEST(Memoize, OptionsAndPlainValuesAndMoves) {
    int runs = 0;
    auto opt = result::lazy([&] { return ++runs == 1 ? Option<int>() : Some(5); }).memoize();
    EXPECT_EQ(opt.get(), None);
    EXPECT_EQ(opt.get(), Some(5));
    EXPECT_EQ(opt.get(), Some(5));
    EXPECT_EQ(runs, 2);

    auto plain = result::lazy([] { return std::string("x"); }).memoize();
    static_assert(std::is_same_v<decltype(plain.get()), const std::string&>);
    EXPECT_EQ(plain.get(), "x");
    auto moved = std::move(plain);
    EXPECT_TRUE(moved.has_value());

    auto void_result = result::lazy([] { return Result<void, int>(Ok()); }).memoize();
    static_assert(std::is_same_v<decltype(void_result.get()), Result<void, int>>);
    EXPECT_TRUE(void_result.get().is_ok());
}

TEST(MemoizeSync, OneRunAcrossThreads) {
    std::atomic<int> runs{0};
    auto memo = result::lazy([&] {
                    ++runs;
                    std::this_thread::sleep_for(2ms);
                    return Result<std::vector<int>, std::string>(Ok(std::vector<int>{1, 2, 3}));
                }).memoize_sync();
    std::vector<std::thread> threads;
    std::atomic<int> ok{0};
    for (int i = 0; i < 8; ++i) {
        threads.emplace_back([&] {
            for (int j = 0; j < 100; ++j) {
                auto r = memo.get();
                if (r.is_ok() && r->size() == 3) {
                    ++ok;
                }
            }
        });
    }
    for (auto& t : threads) {
        t.join();
    }
    EXPECT_EQ(runs, 1);
    EXPECT_EQ(ok, 800);
}

TEST(MemoizeSync, RetriesAfterAFailedRun) {
    std::atomic<int> runs{0};
    auto memo = result::lazy([&] {
                    const int n = ++runs;
                    return n == 1 ? R(Err(std::string("transient"))) : R(Ok(n));
                }).memoize_sync();
    EXPECT_EQ(memo.get(), Err(std::string("transient")));
    std::vector<std::thread> threads;
    for (int i = 0; i < 4; ++i) {
        threads.emplace_back([&] { EXPECT_EQ(memo.get(), Ok(2)); });
    }
    for (auto& t : threads) {
        t.join();
    }
    EXPECT_EQ(runs, 2);
    memo.reset();
    EXPECT_EQ(memo.get(), Ok(3));
    auto errors = result::lazy([] { return R(Err(std::string("final"))); }).memoize_errors_sync();
    EXPECT_EQ(&errors.get(), &errors.get());
}

// --- AnyLazy ------------------------------------------------------------------------------------

TEST(AnyLazy, InAVectorWithMoveOnlyAndLargeCallables) {
    std::vector<result::AnyLazy<R>> steps;
    steps.emplace_back(result::lazy([] { return R(Ok(1)); }));
    auto owned = std::make_unique<int>(2);
    steps.emplace_back([p = std::move(owned)] { return R(Ok(*p)); });   // move-only
    std::vector<int> big(50, 1);
    steps.emplace_back([big, pad = std::string(100, 'x')] { return R(Ok(static_cast<int>(big.size()))); });   // on the heap
    R (*fn)() = [] { return R(Err(std::string("fn"))); };
    steps.emplace_back(fn);   // a function pointer
    std::vector<R> results;
    for (auto& s : steps) {
        results.push_back(s.run());
    }
    EXPECT_EQ(results, (std::vector<R>{Ok(1), Ok(2), Ok(50), Err(std::string("fn"))}));
}

TEST(AnyLazy, MovesAndComposes) {
    result::AnyLazy<R> a = [] { return R(Ok(4)); };
    result::AnyLazy<R> b = std::move(a);
    EXPECT_FALSE(static_cast<bool>(a));   // NOLINT(bugprone-use-after-move)
    EXPECT_EQ(b.run(), Ok(4));
    a = std::move(b);
    EXPECT_EQ(a.run(), Ok(4));
    EXPECT_EQ(result::lazy(std::move(a)).and_then(half).run(), Ok(2));
}

#if RESULT_HAS_EXCEPTIONS
TEST(AnyLazy, RunAfterMovePanics) {
    result::AnyLazy<R> a = [] { return R(Ok(4)); };
    auto b = std::move(a);
    EXPECT_THROW(static_cast<void>(a.run()), result::BadResultAccess);   // NOLINT(bugprone-use-after-move)
}
#endif

// --- first_ok over steps ------------------------------------------------------------------------

TEST(FirstOkLazy, TheFirstWinsTheLastWinsAllFail) {
    int later = 0;
    auto counted = result::lazy([&] {
        ++later;
        return R(Ok(3));
    });
    EXPECT_EQ(result::first_ok(result::lazy([] { return R(Ok(1)); }), counted), Ok(1));
    EXPECT_EQ(later, 0);
    EXPECT_EQ(result::first_ok(result::lazy([] { return R(Err(std::string("env"))); }), counted), Ok(3));
    EXPECT_EQ(later, 1);
    auto none = result::first_ok(result::lazy([] { return R(Err(std::string("env"))); }),
                                 result::lazy([] { return R(Err(std::string("file"))); }));
    EXPECT_EQ(none, Err(std::vector<std::string>{"env", "file"}));
}

TEST(FirstOkLazy, AnyLazyAndOptions) {
    result::AnyLazy<R> fallback = [] { return R(Ok(8080)); };
    EXPECT_EQ(result::first_ok(result::lazy([] { return R(Err(std::string("unset"))); }), std::move(fallback)),
              Ok(8080));
    EXPECT_EQ(result::first_ok(result::lazy([] { return Option<int>(); }), result::lazy([] { return Some(2); })),
              Some(2));
}

} // namespace
