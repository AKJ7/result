// Panics: messages, locations, the default handler and custom handlers.

#include <gtest/gtest.h>

#include <source_location>
#include <string>

#include "support/types.hpp"

using namespace test;

namespace {

/** @brief Runs `f`, which must panic, and returns the `BadResultAccess` it threw. */
template <class F>
result::BadResultAccess catch_panic(F&& f) {
    try {
        f();
    } catch (const result::BadResultAccess& e) {
        return e;
    }
    ADD_FAILURE() << "no panic";
    return result::BadResultAccess("", std::source_location::current());
}

} // namespace

TEST(Panic, UnwrapOnErr) {
    Result<int, std::string> r = Err(std::string("not a number"));
    const auto line = std::source_location::current().line() + 1;
    auto e = catch_panic([&] { (void)r.unwrap(); });
    EXPECT_EQ(e.message(), "called `Result::unwrap()` on an `Err` value: \"not a number\"");
    EXPECT_EQ(e.location().line(), line);
    EXPECT_NE(std::string(e.what()).find("panic.cpp:" + std::to_string(line)), std::string::npos);
}

TEST(Panic, ExpectOnErr) {
    Result<int, int> r = Err(4);
    auto e = catch_panic([&] { (void)r.expect("config must parse"); });
    EXPECT_EQ(e.message(), "config must parse: 4");
}

TEST(Panic, UnwrapErrOnOk) {
    Result<std::string, int> r = Ok(std::string("fine"));
    auto e = catch_panic([&] { (void)r.unwrap_err(); });
    EXPECT_EQ(e.message(), "called `Result::unwrap_err()` on an `Ok` value: \"fine\"");
    auto e2 = catch_panic([&] { (void)r.expect_err("should fail"); });
    EXPECT_EQ(e2.message(), "should fail: \"fine\"");
}

TEST(Panic, VoidValueIsPrintedAsUnit) {
    Result<void, int> r = Ok();
    auto e = catch_panic([&] { (void)r.unwrap_err(); });
    EXPECT_EQ(e.message(), "called `Result::unwrap_err()` on an `Ok` value: ()");
}

TEST(Panic, UnprintableErrorNamesItsType) {
    struct Opaque {};
    Result<int, Opaque> r = Err(Opaque{});
    auto e = catch_panic([&] { (void)r.unwrap(); });
    EXPECT_NE(std::string(e.message()).find("<unprintable "), std::string::npos);
    EXPECT_NE(std::string(e.message()).find("Opaque>"), std::string::npos);
}

#ifndef NDEBUG
TEST(Panic, UncheckedIsCheckedInDebugBuilds) {
    Result<int, int> r = Err(1);
    auto e = catch_panic([&] { (void)r.unwrap_unchecked(); });
    EXPECT_EQ(e.message(), "called `Result::unwrap_unchecked()` on an `Err` value: 1");
}
#endif

namespace {

struct CustomPanic {
    std::string message;
    unsigned line;
};

void throwing_handler(const result::PanicInfo& info) {
    throw CustomPanic{std::string(info.message), static_cast<unsigned>(info.location.line())};
}

} // namespace

TEST(Panic, CustomHandler) {
    const result::PanicHandler previous = result::set_panic_handler(&throwing_handler);
    EXPECT_EQ(previous, nullptr);
    EXPECT_EQ(result::get_panic_handler(), &throwing_handler);
    Result<int, int> r = Err(2);
    try {
        (void)r.unwrap();
        ADD_FAILURE() << "no panic";
    } catch (const CustomPanic& p) {
        EXPECT_EQ(p.message, "called `Result::unwrap()` on an `Err` value: 2");
    }
    result::set_panic_handler(previous);
    EXPECT_EQ(result::get_panic_handler(), nullptr);
}

TEST(Panic, PanicFunction) {
    auto e = catch_panic([] { result::panic("by hand"); });
    EXPECT_EQ(e.message(), "by hand");
}
