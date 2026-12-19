// Niche storage (result::niche_traits) and Result::propagate.

#include <gtest/gtest.h>

#include <string>
#include <system_error>
#include <type_traits>

#include <result/option.hpp>

#include "support/types.hpp"

using namespace test;
using result::None;
using result::Option;
using result::Some;

namespace {

/** @brief A file handle, where -1 is never a real one. */
struct Handle {
    int fd;
    friend constexpr bool operator==(Handle, Handle) = default;
};

/** @brief An error code whose zero value means "no error". */
enum class Errc : unsigned char { ok = 0, not_found = 1, denied = 2 };

} // namespace

template <>
struct result::niche_traits<Handle> {
    static constexpr Handle invalid() noexcept { return Handle{-1}; }
    static constexpr bool is_invalid(const Handle& h) noexcept { return h.fd == -1; }
};

template <>
struct result::niche_traits<Errc> {
    static constexpr Errc invalid() noexcept { return Errc::ok; }
    static constexpr bool is_invalid(Errc e) noexcept { return e == Errc::ok; }
};

TEST(Niche, Sizes) {
    static_assert(sizeof(Option<Handle>) == sizeof(Handle));
    static_assert(sizeof(Option<int&>) == sizeof(int*));
    static_assert(sizeof(Option<const std::string&>) == sizeof(void*));
    static_assert(sizeof(Result<void, Errc>) == sizeof(Errc));
    static_assert(sizeof(Option<int>) > sizeof(int)); // no niche declared
    static_assert(sizeof(Result<int, Errc>) > sizeof(int)); // only Result<void, E> uses one
    static_assert(std::is_trivially_copyable_v<Option<Handle>>);
    static_assert(std::is_trivially_copyable_v<Result<void, Errc>>);
}

TEST(Niche, OptionOfHandle) {
    Option<Handle> none;
    EXPECT_TRUE(none.is_none());
    Option<Handle> h = Some(Handle{3});
    EXPECT_EQ(h.unwrap().fd, 3);
    EXPECT_EQ(h.take(), Some(Handle{3}));
    EXPECT_TRUE(h.is_none());
    h.insert(Handle{4});
    EXPECT_EQ(h, Some(Handle{4}));
    h = None;
    EXPECT_EQ(h, None);
    h.emplace(Handle{5});
    Option<Handle> copy = h;
    EXPECT_EQ(copy, Some(Handle{5}));
    EXPECT_EQ(Option<Handle>(std::optional<Handle>()), None);
    EXPECT_EQ(Option<Handle>(std::optional<Handle>(Handle{6})), Some(Handle{6}));
}

TEST(Niche, Constexpr) {
    static_assert(Option<Handle>().is_none());
    static_assert(Some(Handle{1}).map([](Handle x) { return x.fd; }) == Some(1));
    static_assert(Result<void, Errc>(result::Ok()).is_ok());
    static_assert(Result<void, Errc>(result::Err(Errc::denied)).is_err());
}

TEST(Niche, OptionOfReference) {
    int x = 1;
    Option<int&> r;
    EXPECT_TRUE(r.is_none());
    r = x;
    *r = 2;
    EXPECT_EQ(x, 2);
    r.reset();
    EXPECT_TRUE(r.is_none());
    Option<int&> from_some = Some(std::ref(x));
    EXPECT_EQ(from_some.copied(), Some(2));
}

TEST(Niche, ResultOfErrorCode) {
    Result<void, Errc> ok = result::Ok();
    EXPECT_TRUE(ok.is_ok());
    Result<void, Errc> err = result::Err(Errc::not_found);
    EXPECT_TRUE(err.is_err());
    EXPECT_EQ(err.unwrap_err(), Errc::not_found);
    err = ok;
    EXPECT_TRUE(err.is_ok());
    EXPECT_EQ((Result<void, Errc>(result::Err(Errc::denied)).err()), Errc::denied);
    auto mapped = Result<void, Errc>(result::Err(Errc::denied)).map([] { return 1; });
    EXPECT_EQ(mapped, result::Err(Errc::denied));
    auto as_int = Result<void, Errc>(result::Ok()).map([] { return 1; });
    EXPECT_EQ(as_int, result::Ok(1));
    // Converting from a niche-stored Result.
    Result<void, int> wide = Result<void, Errc>(result::Err(Errc::denied)).map_err([](Errc e) { return static_cast<int>(e); });
    EXPECT_EQ(wide, result::Err(2));
}

namespace {

Result<int, std::string> parse(const std::string& s) {
    if (s.empty()) {
        return Err(std::string("empty"));
    }
    return Ok(static_cast<int>(s.size()));
}

Result<std::string, std::string> describe(const std::string& s) {
    auto n = parse(s);
    if (n.is_err()) {
        return std::move(n).propagate();
    }
    return Ok(std::to_string(n.unwrap()));
}

} // namespace

TEST(Propagate, ReturnsTheError) {
    EXPECT_EQ(describe("abc"), Ok(std::string("3")));
    EXPECT_EQ(describe(""), Err(std::string("empty")));
}

TEST(Propagate, PanicsOnOk) {
    try {
        (void)Result<int, int>(Ok(5)).propagate();
        ADD_FAILURE();
    } catch (const result::BadResultAccess& e) {
        EXPECT_EQ(e.message(), "called `Result::propagate()` on an `Ok` value: 5");
    }
}
