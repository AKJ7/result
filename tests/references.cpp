// Reference adapters: as_ref, as_mut, as_deref, as_deref_mut, copied, cloned.

#include <gtest/gtest.h>

#include <array>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

#include "support/types.hpp"

using namespace test;

using S = Result<std::string, int>;

static_assert(std::is_same_v<decltype(std::declval<const S&>().as_ref()), Result<const std::string&, const int&>>);
static_assert(std::is_same_v<decltype(std::declval<S&>().as_mut()), Result<std::string&, int&>>);
static_assert(std::is_same_v<decltype(std::declval<Result<void, int>&>().as_ref()), Result<void, const int&>>);
static_assert(std::is_same_v<decltype(std::declval<const S&>().as_deref()), Result<std::string_view, const int&>>);
static_assert(std::is_same_v<decltype(std::declval<S&>().as_deref_mut()), Result<std::span<char>, int&>>);

// References into a temporary would dangle, so these don't exist for rvalues.
template <class X>
concept has_as_ref = requires(X&& x) { std::forward<X>(x).as_ref(); };
template <class X>
concept has_as_mut = requires(X&& x) { std::forward<X>(x).as_mut(); };
static_assert(has_as_ref<S&>);
static_assert(!has_as_ref<S>);
static_assert(has_as_mut<S&>);
static_assert(!has_as_mut<const S&>);
static_assert(!has_as_mut<S>);

// copied needs a trivially copyable value (Rust's Copy); cloned any copyable value.
template <class X>
concept has_copied = requires(X x) { x.copied(); };
static_assert(has_copied<Result<const int&, int>>);
static_assert(!has_copied<Result<const std::string&, int>>);
static_assert(!has_copied<Result<int, int>>);

TEST(References, AsRefDoesNotCopy) {
    Counts counts;
    Result<Counted, int> r = Ok(Counted(counts, 7));
    const int copies = counts.copies;
    int v = r.as_ref().map([](const Counted& c) { return c.value(); }).unwrap();
    EXPECT_EQ(v, 7);
    EXPECT_EQ(counts.copies, copies);
    EXPECT_EQ(&r.as_ref().unwrap(), &r.unwrap());
}

TEST(References, AsMutChangesThePayload) {
    S r = Ok(std::string("a"));
    r.as_mut().unwrap() += "b";
    EXPECT_EQ(r.unwrap(), "ab");
    S e = Err(1);
    e.as_mut().unwrap_err() = 2;
    EXPECT_EQ(e.unwrap_err(), 2);
}

TEST(References, AsDerefPointers) {
    Result<std::unique_ptr<int>, int> p = Ok(std::make_unique<int>(4));
    Result<const int&, const int&> d = p.as_deref();
    EXPECT_EQ(d.unwrap(), 4);
    p.as_deref_mut().unwrap() = 5;
    EXPECT_EQ(*p.unwrap(), 5);

    int x = 1;
    Result<int*, int> raw = Ok(&x);
    EXPECT_EQ(&raw.as_deref().unwrap(), &x);

    Result<std::optional<int>, int> opt = Ok(std::optional<int>(3));
    EXPECT_EQ(opt.as_deref().unwrap(), 3);

    Result<std::shared_ptr<int>, int> err = Err(9);
    EXPECT_EQ(err.as_deref().unwrap_err(), 9);
}

TEST(References, AsDerefStringsAndContainers) {
    S s = Ok(std::string("text"));
    EXPECT_EQ(s.as_deref().unwrap(), "text");
    s.as_deref_mut().unwrap()[0] = 'n';
    EXPECT_EQ(s.unwrap(), "next");

    Result<std::vector<int>, int> v = Ok(std::vector<int>{1, 2, 3});
    std::span<const int> span = v.as_deref().unwrap();
    EXPECT_EQ(span.size(), 3U);

    Result<std::array<int, 2>, int> a = Ok(std::array<int, 2>{5, 6});
    a.as_deref_mut().unwrap()[1] = 7;
    EXPECT_EQ(a.unwrap()[1], 7);
}

namespace handle {
struct Widget {
    int id;
};
struct Handle {
    Widget* w;
};
} // namespace handle

template <>
struct result::deref_traits<handle::Handle> {
    static const handle::Widget& deref(const handle::Handle& h) { return *h.w; }
    static handle::Widget& deref(handle::Handle& h) { return *h.w; }
};

TEST(References, AsDerefUserSpecialization) {
    handle::Widget w{12};
    Result<handle::Handle, int> r = Ok(handle::Handle{&w});
    EXPECT_EQ(r.as_deref().unwrap().id, 12);
}

TEST(References, CopiedAndCloned) {
    int x = 3;
    Result<int&, std::string> r = Ok(std::ref(x));
    Result<int, std::string> c = r.copied();
    x = 4;
    EXPECT_EQ(c.unwrap(), 3);

    std::string s = "owned";
    Result<const std::string&, int> ref = Ok(std::cref(s));
    Result<std::string, int> owned = ref.cloned();
    s = "changed";
    EXPECT_EQ(owned.unwrap(), "owned");

    Result<const std::string&, int> err = Err(2);
    EXPECT_EQ(err.cloned().unwrap_err(), 2);
}
