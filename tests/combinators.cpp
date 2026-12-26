// Combinators beyond Rust's: and_also, ensure, recover, recover_if, recover<X>, err_into, merge,
// and_then_some, then, then_some, try_transform, try_map, first_ok and with_ec.

#include <gtest/gtest.h>

#include <filesystem>
#include <optional>
#include <ranges>
#include <string>
#include <system_error>
#include <type_traits>
#include <vector>

#include <result/error.hpp>
#include <result/option.hpp>

#include "support/types.hpp"

using namespace test;
using result::Error;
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

Option<int> parse_option(const std::string& s) { return parse(s).ok(); }

/** @brief A check that counts its calls and fails for negative numbers. */
struct NonNegative {
    int* calls;
    Result<void, std::string> operator()(const int& x) const {
        ++*calls;
        if (x < 0) {
            return Err(std::string("negative"));
        }
        return Ok();
    }
};

struct NotFound {
    std::string path;
};

} // namespace

template <>
struct std::formatter<NotFound> : std::formatter<std::string> {
    auto format(const NotFound& n, std::format_context& ctx) const {
        return std::formatter<std::string>::format("not found: " + n.path, ctx);
    }
};

namespace {

// --- and_also -----------------------------------------------------------------------------------

TEST(AndAlso, KeepsTheValueWhenTheCheckPasses) {
    int calls = 0;
    const R r = Ok(3);
    EXPECT_EQ(r.and_also(NonNegative{&calls}), Ok(3));
    EXPECT_EQ(calls, 1);
}

TEST(AndAlso, ReturnsTheCheckError) {
    int calls = 0;
    EXPECT_EQ(R(Ok(-1)).and_also(NonNegative{&calls}), Err(std::string("negative")));
}

TEST(AndAlso, SkipsTheCheckOnAnErr) {
    int calls = 0;
    EXPECT_EQ(R(Err(std::string("e"))).and_also(NonNegative{&calls}), Err(std::string("e")));
    EXPECT_EQ(calls, 0);
}

TEST(AndAlso, DropsTheCheckValueAndConvertsItsError) {
    // Result<U, E2> with E2 -> E: an int code becomes an AppError through error_from, as with ?.
    Result<int, AppError> r = Ok(5);
    auto bad = r.and_also([](int) { return Result<double, int>(Err(7)); });
    EXPECT_EQ(bad, Err(AppError{"code 7"}));
    auto good = r.and_also([](int x) { return Result<double, int>(Ok(x * 0.5)); });
    EXPECT_EQ(good, Ok(5));
}

TEST(AndAlso, LvalueSeesAMutableValueAndIsUnchanged) {
    R r = Ok(1);
    auto out = r.and_also([]([[maybe_unused]] int& x) {
        static_assert(std::is_same_v<decltype(x), int&>);
        return Result<void, std::string>(Ok());
    });
    EXPECT_EQ(out, Ok(1));
    EXPECT_EQ(r, Ok(1));
}

TEST(AndAlso, MovesFromAnRvalue) {
    Result<MoveOnly, std::string> r = Ok(MoveOnly(4));
    auto out = std::move(r).and_also([](const MoveOnly& m) {
        return m.value() > 0 ? Result<void, std::string>(Ok()) : Result<void, std::string>(Err(std::string("no")));
    });
    ASSERT_TRUE(out.is_ok());
    EXPECT_EQ(out->value(), 4);
}

TEST(AndAlso, VoidResult) {
    Result<void, std::string> r = Ok();
    EXPECT_EQ(r.and_also([] { return Result<int, std::string>(Err(std::string("x"))); }), Err(std::string("x")));
}

TEST(AndAlso, OnOption) {
    EXPECT_EQ(Some(4).and_also([](int x) { return x > 3; }), Some(4));
    EXPECT_EQ(Some(2).and_also([](int x) { return x > 3; }), None);
    EXPECT_EQ(Some(2).and_also([](int) { return Option<std::string>(Some(std::string("a"))); }), Some(2));
    EXPECT_EQ(Some(2).and_also([](int) { return std::optional<int>(); }), None);
    int calls = 0;
    EXPECT_EQ(Option<int>().and_also([&](int) { return ++calls > 0; }), None);
    EXPECT_EQ(calls, 0);
}

// --- ensure -------------------------------------------------------------------------------------

TEST(Ensure, PassesAndFails) {
    const R r = Ok(3);
    EXPECT_EQ(r.ensure([](int x) { return x > 0; }, "never"), Ok(3));
    EXPECT_EQ(r.ensure([](int x) { return x > 5; }, "too small"), Err(std::string("too small")));
}

TEST(Ensure, MakesTheErrorOnlyWhenTheCheckFails) {
    int made = 0;
    auto make = [&](int x) {
        ++made;
        return std::to_string(x) + " is too small";
    };
    EXPECT_EQ(R(Ok(9)).ensure([](int x) { return x > 5; }, make), Ok(9));
    EXPECT_EQ(made, 0);
    EXPECT_EQ(R(Ok(3)).ensure([](int x) { return x > 5; }, make), Err(std::string("3 is too small")));
    EXPECT_EQ(made, 1);
    EXPECT_EQ(R(Err(std::string("e"))).ensure([](int) { return false; }, make), Err(std::string("e")));
    EXPECT_EQ(made, 1);
}

TEST(Ensure, ErrorFunctionWithoutArguments) {
    EXPECT_EQ(R(Ok(3)).ensure([](int x) { return x > 5; }, [] { return std::string("small"); }),
              Err(std::string("small")));
}

TEST(Ensure, AcceptsFailAndEnums) {
    Result<int, Error> r = Ok(0);
    auto e = r.ensure([](int port) { return port != 0; }, [] { return result::fail("port must be set"); });
    ASSERT_TRUE(e.is_err());
    EXPECT_EQ(e.unwrap_err().message(), "port must be set");

    Result<int, std::errc> n = Ok(-1);
    EXPECT_EQ(n.ensure([](int x) { return x >= 0; }, std::errc::invalid_argument), Err(std::errc::invalid_argument));
}

TEST(Ensure, VoidResult) {
    using V = Result<void, std::string>;
    EXPECT_EQ(V(Ok()).ensure([] { return false; }, "no"), Err(std::string("no")));
}

constexpr bool ensure_in_constexpr() {
    Result<int, int> r = Ok(3);
    return r.ensure([](int x) { return x > 5; }, 7) == Err(7) && r.ensure([](int x) { return x > 1; }, 7) == Ok(3);
}
static_assert(ensure_in_constexpr());

// --- recover ------------------------------------------------------------------------------------

TEST(Recover, EveryErrorWithAPlainValue) {
    EXPECT_EQ(R(Err(std::string("abc"))).recover([](const std::string& e) { return static_cast<int>(e.size()); }), Ok(3));
    EXPECT_EQ(R(Err(std::string("abc"))).recover([] { return 0; }), Ok(0));
    int calls = 0;
    EXPECT_EQ(R(Ok(1)).recover([&] { return ++calls; }), Ok(1));
    EXPECT_EQ(calls, 0);
}

TEST(Recover, MayFailAgainAndTheChainGoesOn) {
    auto r = R(Err(std::string("x"))).recover([](std::string e) { return R(Err(e + "!")); });
    EXPECT_EQ(r, Err(std::string("x!")));
    auto chained = R(Err(std::string("x"))).recover([] { return 2; }).and_then([](int v) { return R(Ok(v * 10)); });
    EXPECT_EQ(chained, Ok(20));
}

TEST(Recover, VoidResult) {
    int calls = 0;
    using V = Result<void, std::string>;
    EXPECT_EQ(V(Err(std::string("x"))).recover([&] { ++calls; }), Ok());
    EXPECT_EQ(calls, 1);
}

TEST(RecoverIf, MatchingAndNot) {
    auto is_y = [](const std::string& e) { return e == "y"; };
    EXPECT_EQ(R(Err(std::string("y"))).recover_if(is_y, [] { return 1; }), Ok(1));
    EXPECT_EQ(R(Err(std::string("z"))).recover_if(is_y, [] { return 1; }), Err(std::string("z")));
}

TEST(RecoverIf, UnmatchedErrorIsMovedNotCopied) {
    Counts counts;
    Result<int, Counted> r = Err(Counted(counts, 1));
    counts = {};
    auto out = std::move(r).recover_if([](const Counted& c) { return c.value() == 2; }, [] { return 0; });
    EXPECT_TRUE(out.is_err());
    EXPECT_EQ(counts.copies, 0);
}

TEST(RecoverType, MatchesTheOriginalError) {
    Result<int, Error> missing = Err(Error::from(NotFound{"a.toml"}));
    EXPECT_EQ(missing.recover<NotFound>([](const NotFound& n) { return static_cast<int>(n.path.size()); }), Ok(6));
    EXPECT_EQ(missing.recover<NotFound>([] { return 1; }), Ok(1));
}

TEST(RecoverType, PassesOtherErrorsOnUntouched) {
    Result<int, Error> other = Err(Error("boom"));
    const auto line = other.unwrap_err().location().line();
    auto out = std::move(other).context("outer").recover<NotFound>([] { return 1; });
    ASSERT_TRUE(out.is_err());
    ASSERT_EQ(out.unwrap_err().chain().size(), 2U);
    EXPECT_EQ(out.unwrap_err().chain()[1], "boom");
    EXPECT_EQ(out.unwrap_err().location().line(), line);
}

// --- err_into -----------------------------------------------------------------------------------

TEST(ErrInto, ConvertsLikeTry) {
    Result<int, std::errc> r = Err(std::errc::invalid_argument);
    Result<int, std::error_code> c = r.err_into<std::error_code>();
    EXPECT_EQ(c.unwrap_err(), std::make_error_code(std::errc::invalid_argument));

    Result<int, int> code = Err(3);
    EXPECT_EQ(code.err_into<AppError>(), Err(AppError{"code 3"}));

    Result<int, std::string> s = Err(std::string("bad"));
    EXPECT_EQ(std::move(s).err_into<Error>().unwrap_err().message(), "bad");
    EXPECT_EQ(R(Ok(1)).err_into<WrappedError>(), Ok(1));
}

TEST(ErrInto, FunctionObjectAndNoexcept) {
    Result<int, std::errc> r = Err(std::errc::io_error);
    auto c = r.map_err(result::err_into<std::error_code>);
    static_assert(std::is_same_v<decltype(c), Result<int, std::error_code>>);
    static_assert(noexcept(r.err_into<std::error_code>()));
    static_assert(!noexcept(std::declval<R>().err_into<Error>()));
#if defined(__cpp_lib_expected)
    std::expected<int, std::errc> e = std::unexpected(std::errc::io_error);
    auto t = e.transform_error(result::err_into<std::error_code>);
    EXPECT_EQ(t.error(), std::make_error_code(std::errc::io_error));
#endif
}

// --- merge --------------------------------------------------------------------------------------

TEST(Merge, BothSides) {
    Result<std::size_t, std::size_t> found = Ok(std::size_t{2});
    Result<std::size_t, std::size_t> insert = Err(std::size_t{5});
    EXPECT_EQ(found.merge(), 2U);
    EXPECT_EQ(std::move(insert).merge(), 5U);
    Result<MoveOnly, MoveOnly> m = Err(MoveOnly(7));
    EXPECT_EQ(std::move(m).merge().value(), 7);
    static_assert(std::is_same_v<decltype(found.merge()), std::size_t&>);
    static_assert(noexcept(std::move(found).merge()));
}

constexpr bool merge_in_constexpr() { return Result<int, int>(Err(4)).merge() == 4; }
static_assert(merge_in_constexpr());

// --- and_then_some ------------------------------------------------------------------------------

TEST(AndThenSome, SomeNoneAndErr) {
    auto lookup = [](int id) -> Option<std::string> {
        if (id == 1) {
            return Some(std::string("ann"));
        }
        return None;
    };
    int made = 0;
    auto make = [&](int id) {
        ++made;
        return "no user " + std::to_string(id);
    };
    EXPECT_EQ(R(Ok(1)).and_then_some(lookup, make), Ok(std::string("ann")));
    EXPECT_EQ(made, 0);
    EXPECT_EQ(R(Ok(2)).and_then_some(lookup, make), Err(std::string("no user 2")));
    EXPECT_EQ(made, 1);
    int calls = 0;
    EXPECT_EQ(R(Err(std::string("e"))).and_then_some([&](int) { return lookup(++calls); }, make),
              Err(std::string("e")));
    EXPECT_EQ(calls, 0);
    EXPECT_EQ(R(Ok(2)).and_then_some(lookup, [] { return std::string("none"); }), Err(std::string("none")));
    EXPECT_EQ(R(Ok(2)).and_then_some(lookup, "ready"), Err(std::string("ready")));
}

TEST(AndThenSome, StdOptionalAndReferences) {
    auto r = R(Ok(3)).and_then_some([](int x) { return std::optional<long>(x * 2L); }, "none");
    static_assert(std::is_same_v<decltype(r), Result<long, std::string>>);
    EXPECT_EQ(r, Ok(6L));

    std::string stored = "kept";
    auto ref = R(Ok(1)).and_then_some([&](int) { return Some(std::ref(stored)); }, "none");
    static_assert(std::is_same_v<decltype(ref), Result<std::string, std::string>>);
    EXPECT_EQ(ref, Ok(std::string("kept")));
}

// --- then and then_some -------------------------------------------------------------------------

TEST(Then, FromBool) {
    int calls = 0;
    EXPECT_EQ(result::then(true, [&] { return ++calls; }), Some(1));
    EXPECT_EQ(result::then(false, [&] { return ++calls; }), None);
    EXPECT_EQ(calls, 1);
    EXPECT_EQ(result::then_some(true, 3), Some(3));
    EXPECT_EQ(result::then_some(false, 3), None);
    static_assert(result::then(true, [] { return 2; }) == Some(2));
    static_assert(result::then_some(false, 2).is_none());
}

// --- try_transform, try_map ---------------------------------------------------------------------

TEST(TryTransform, FirstErrStopsEarly) {
    const std::vector<std::string> args{"1", "x", "3"};
    int calls = 0;
    auto counted = [&](const std::string& s) {
        ++calls;
        return parse(s);
    };
    EXPECT_EQ(result::try_transform<std::vector<int>>(args, counted), Err(std::string("not a number: x")));
    EXPECT_EQ(calls, 2);
    EXPECT_EQ(result::try_transform<std::vector<int>>(std::vector<std::string>{"1", "2"}, parse),
              Ok(std::vector<int>{1, 2}));
    EXPECT_EQ(result::try_transform<std::vector<int>>(std::vector<std::string>{}, parse), Ok(std::vector<int>{}));
}

TEST(TryTransform, EveryErrorAndOptions) {
    const std::vector<std::string> args{"a", "2", "b", "c"};
    auto all = result::try_transform_all<std::vector<int>>(args, parse);
    ASSERT_TRUE(all.is_err());
    EXPECT_EQ(all.unwrap_err().size(), 3U);
    EXPECT_EQ(result::try_transform_all<std::vector<int>>(args, parse, 2).unwrap_err().size(), 2U);
    EXPECT_EQ(result::try_transform<std::vector<int>>(std::vector<std::string>{"4"}, parse_option),
              Some(std::vector<int>{4}));
    EXPECT_EQ(result::try_transform<std::vector<int>>(args, parse_option), None);
}

TEST(TryMap, InPipes) {
    const std::vector<std::string> args{"1", "2"};
    EXPECT_EQ(args | result::try_map(parse) | result::collect_to<std::vector>(), Ok(std::vector<int>{1, 2}));
    auto all = std::vector<std::string>{"x", "y"} | result::try_map(parse) | result::collect_all_to<std::vector>();
    EXPECT_EQ(all.unwrap_err().size(), 2U);
}

// --- first_ok -----------------------------------------------------------------------------------

TEST(FirstOk, StopsAtTheFirstOk) {
    int calls = 0;
    auto counted = [&](const std::string& s) {
        ++calls;
        return parse(s);
    };
    const std::vector<std::string> candidates{"x", "7", "8"};
    EXPECT_EQ(result::first_ok(candidates | std::views::transform(counted)), Ok(7));
    EXPECT_EQ(calls, 2);
    EXPECT_EQ(result::first_ok(std::vector<std::string>{"9"} | std::views::transform(parse)), Ok(9));
}

TEST(FirstOk, EveryErrorInOrderOrNone) {
    auto none = result::first_ok(std::vector<std::string>{"a", "b"} | std::views::transform(parse));
    static_assert(std::is_same_v<decltype(none), Result<int, std::vector<std::string>>>);
    EXPECT_EQ(none, Err(std::vector<std::string>{"not a number: a", "not a number: b"}));
    EXPECT_EQ(result::first_ok(std::vector<R>{}), Err(std::vector<std::string>{}));
    auto joined = result::first_ok(std::vector<Result<int, Error>>{Err(Error("a")), Err(Error("b"))})
                      .map_err(Error::join);
    EXPECT_EQ(joined.unwrap_err().message(), "a\nb");
}

TEST(FirstOk, Options) {
    EXPECT_EQ(result::first_ok(std::vector<std::string>{"x", "5"} | std::views::transform(parse_option)), Some(5));
    EXPECT_EQ(result::first_ok(std::vector<Option<int>>{None, None}), None);
}

// --- with_ec ------------------------------------------------------------------------------------

TEST(WithEc, SetAndNotSet) {
    auto fails = result::with_ec([](std::error_code& ec) {
        ec = std::make_error_code(std::errc::io_error);
        return 42;
    });
    static_assert(std::is_same_v<decltype(fails), Result<int, std::error_code>>);
    EXPECT_EQ(fails, Err(std::make_error_code(std::errc::io_error)));   // 42 is dropped
    EXPECT_EQ(result::with_ec([](std::error_code&) { return 1; }), Ok(1));
    auto void_ok = result::with_ec([](std::error_code&) {});
    static_assert(std::is_same_v<decltype(void_ok), Result<void, std::error_code>>);
    EXPECT_TRUE(void_ok.is_ok());
}

TEST(WithEc, Noexcept) {
    static_assert(noexcept(result::with_ec([](std::error_code&) noexcept { return 1; })));
    static_assert(!noexcept(result::with_ec([](std::error_code&) { return 1; })));
}

TEST(WithEc, RealFilesystemCalls) {
    const auto missing = std::filesystem::temp_directory_path() / "result-with-ec-missing" / "file";
    auto size = result::with_ec([&](auto& ec) { return std::filesystem::file_size(missing, ec); });
    EXPECT_TRUE(size.is_err());
    auto renamed = result::with_ec([&](auto& ec) { std::filesystem::rename(missing, missing.string() + ".2", ec); });
    EXPECT_TRUE(renamed.is_err());
    auto removed = result::with_ec([&](auto& ec) { return std::filesystem::remove(missing, ec); });
    EXPECT_EQ(removed, Ok(false));   // a missing file isn't an error for remove
}

TEST(WithEc, IntoErrorWithContext) {
    auto f = []() -> Result<void, Error> {
        RESULT_TRY_VOID(result::with_ec([](std::error_code& ec) { ec = std::make_error_code(std::errc::io_error); })
                            .context("could not rename"));
        return result::Ok();
    };
    auto e = f();
    ASSERT_TRUE(e.is_err());
    EXPECT_EQ(e.unwrap_err().message(), "could not rename");
    EXPECT_TRUE(e.unwrap_err().is<std::error_code>());
}

} // namespace
