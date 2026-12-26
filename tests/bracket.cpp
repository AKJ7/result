// bracket, Finally, merge_errors and the release error handler.

#include <gtest/gtest.h>

#include <format>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

#include <result/bracket.hpp>
#include <result/error.hpp>

#include "support/types.hpp"

using namespace test;
using result::Error;

namespace {

/** @brief What the fake resource's callbacks did. */
struct Log {
    int acquired = 0;
    int used = 0;
    int released = 0;
};

struct Handle {
    int id;
};

using HR = Result<Handle, std::string>;
using VR = Result<void, std::string>;

auto acquire_ok(Log& log) {
    return [&log] {
        ++log.acquired;
        return HR(Ok(Handle{1}));
    };
}

auto use_returning(Log& log, Result<int, std::string> r) {
    return [&log, r](Handle&) {
        ++log.used;
        return r;
    };
}

auto release_returning(Log& log, VR r) {
    return [&log, r](Handle&) {
        ++log.released;
        return r;
    };
}

const std::string kUse = "use failed";
const std::string kRelease = "release failed";

// --- bracket: every row of the table ------------------------------------------------------------

TEST(Bracket, BothSucceed) {
    Log log;
    auto r = result::bracket(acquire_ok(log), use_returning(log, Ok(5)), release_returning(log, Ok()));
    EXPECT_EQ(r, Ok(5));
    EXPECT_EQ(log.released, 1);
}

TEST(Bracket, ReleaseFails) {
    Log log;
    auto r = result::bracket(acquire_ok(log), use_returning(log, Ok(5)), release_returning(log, Err(kRelease)));
    EXPECT_EQ(r, Err(kRelease));
    EXPECT_EQ(log.released, 1);
}

TEST(Bracket, UseFails) {
    Log log;
    auto r = result::bracket(acquire_ok(log), use_returning(log, Err(kUse)), release_returning(log, Ok()));
    EXPECT_EQ(r, Err(kUse));
    EXPECT_EQ(log.released, 1);
}

TEST(Bracket, BothFailUseErrorWins) {
    Log log;
    auto r = result::bracket(acquire_ok(log), use_returning(log, Err(kUse)), release_returning(log, Err(kRelease)));
    EXPECT_EQ(r, Err(kUse));
    EXPECT_EQ(log.released, 1);
}

TEST(Bracket, AcquireFailsNothingElseRuns) {
    Log log;
    auto r = result::bracket([] { return HR(Err(std::string("no handle"))); }, use_returning(log, Ok(5)),
                             release_returning(log, Ok()));
    EXPECT_EQ(r, Err(std::string("no handle")));
    EXPECT_EQ(log.used, 0);
    EXPECT_EQ(log.released, 0);
}

#if RESULT_HAS_EXCEPTIONS
TEST(Bracket, ExceptionFromUseReleasesAndPropagates) {
    Log log;
    auto run = [&] {
        return result::bracket(
            acquire_ok(log), [](Handle&) -> Result<int, std::string> { throw std::runtime_error("thrown"); },
            release_returning(log, Err(kRelease)));   // a failing release must not terminate
    };
    EXPECT_THROW(static_cast<void>(run()), std::runtime_error);
    EXPECT_EQ(log.released, 1);
}
#endif

TEST(Bracket, PlainValueAndVoidRelease) {
    int released = 0;
    auto r = result::bracket([] { return HR(Ok(Handle{7})); }, [](Handle& h) { return h.id * 2; },
                             [&](Handle&) { ++released; });
    static_assert(std::is_same_v<decltype(r), Result<int, std::string>>);
    EXPECT_EQ(r, Ok(14));
    EXPECT_EQ(released, 1);
    auto v = result::bracket([] { return HR(Ok(Handle{7})); }, [](Handle&) {}, [](Handle&) { return VR(Ok()); });
    static_assert(std::is_same_v<decltype(v), Result<void, std::string>>);
    EXPECT_TRUE(v.is_ok());
}

TEST(Bracket, ReleaseSeesWhatUseDid) {
    auto r = result::bracket([] { return HR(Ok(Handle{1})); },
                             [](Handle& h) {
                                 h.id = 9;
                                 return VR(Ok());
                             },
                             [](Handle& h) { return h.id == 9 ? VR(Ok()) : VR(Err(std::string("lost"))); });
    EXPECT_TRUE(r.is_ok());
}

TEST(Bracket, ErrorsConvertLikeTry) {
    // use and release return int codes; acquire's error type, AppError, is built through error_from.
    auto r = result::bracket([] { return Result<Handle, AppError>(Ok(Handle{1})); },
                             [](Handle&) { return Result<int, int>(Err(4)); }, [](Handle&) { return Result<void, int>(Ok()); });
    EXPECT_EQ(r, Err(AppError{"code 4"}));
}

TEST(Bracket, BothFailWithError) {
    auto r = result::bracket([] { return Result<Handle, Error>(Ok(Handle{1})); },
                             [](Handle&) { return Result<int, Error>(Err(Error::from(std::errc::no_space_on_device))); },
                             [](Handle&) { return Result<void, Error>(result::fail("close failed")); });
    ASSERT_TRUE(r.is_err());
    const Error& e = r.unwrap_err();
    EXPECT_TRUE(e.is<std::errc>());   // the use error's original is still there
    ASSERT_EQ(e.notes().size(), 1U);
    EXPECT_EQ(e.notes()[0], "while releasing: close failed");
    EXPECT_EQ(std::format("{}", e), std::string(e.message()) + " (while releasing: close failed)");
    const std::string pretty = std::format("{:#}", e);
    EXPECT_LT(pretty.find(std::string(e.message())), pretty.find("Notes:\n    while releasing: close failed"));
}

TEST(Bracket, BothFailWithCustomError) {
    auto merge = [](std::string u, std::string r) { return u + " + " + r; };
    auto merged = result::bracket([] { return HR(Ok(Handle{1})); }, [](Handle&) { return VR(Err(kUse)); },
                                  [](Handle&) { return VR(Err(kRelease)); }, merge);
    EXPECT_EQ(merged, Err(kUse + " + " + kRelease));
    auto dropped = result::bracket([] { return HR(Ok(Handle{1})); }, [](Handle&) { return VR(Err(kUse)); },
                                   [](Handle&) { return VR(Err(kRelease)); });
    EXPECT_EQ(dropped, Err(kUse));
}

constexpr bool bracket_in_constexpr() {
    int released = 0;
    auto ok = result::bracket([] { return Result<int, int>(Ok(1)); }, [](int& x) { return x + 1; },
                              [&](int&) {
                                  ++released;
                                  return Result<void, int>(Ok());
                              });
    auto failed = result::bracket([] { return Result<int, int>(Ok(1)); }, [](int& x) { return x + 1; },
                                  [&](int&) {
                                      ++released;
                                      return Result<void, int>(Err(3));
                                  });
    return ok == Ok(2) && failed == Err(3) && released == 2;
}
static_assert(bracket_in_constexpr());

// --- merge_errors -------------------------------------------------------------------------------

TEST(MergeErrors, FourCombinations) {
    using IR = Result<int, std::string>;
    EXPECT_EQ(result::merge_errors(IR(Ok(1)), VR(Ok())), Ok(1));
    EXPECT_EQ(result::merge_errors(IR(Ok(1)), VR(Err(kRelease))), Err(kRelease));
    EXPECT_EQ(result::merge_errors(IR(Err(kUse)), VR(Ok())), Err(kUse));
    EXPECT_EQ(result::merge_errors(IR(Err(kUse)), VR(Err(kRelease))), Err(kUse));
}

static_assert(result::merge_errors(Result<int, int>(Ok(1)), Result<void, int>(Err(2))) == Err(2));
static_assert(result::merge_errors(Result<int, int>(Err(1)), Result<void, int>(Err(2)),
                                   [](int a, int b) { return a + b; }) == Err(3));

// --- Finally ------------------------------------------------------------------------------------

TEST(Finally, RunsOnScopeExitUnlessDismissed) {
    int runs = 0;
    {
        auto guard = result::finally([&] { ++runs; });
        EXPECT_TRUE(guard.active());
    }
    EXPECT_EQ(runs, 1);
    {
        auto guard = result::finally([&] { ++runs; });
        guard.dismiss();
        EXPECT_FALSE(guard.active());
    }
    EXPECT_EQ(runs, 1);
}

TEST(Finally, RunsOnEarlyReturn) {
    int rollbacks = 0;
    auto work = [&](bool fail) -> VR {
        auto guard = result::finally([&] {
            ++rollbacks;
            return VR(Ok());
        });
        RESULT_TRY_VOID(fail ? VR(Err(std::string("write failed"))) : VR(Ok()));
        guard.dismiss();
        return Ok();
    };
    EXPECT_TRUE(work(true).is_err());
    EXPECT_EQ(rollbacks, 1);
    EXPECT_TRUE(work(false).is_ok());
    EXPECT_EQ(rollbacks, 1);
}

TEST(Finally, ReleaseReturnsTheErrorAndDoesntRunAgain) {
    int runs = 0;
    {
        auto guard = result::finally([&] {
            ++runs;
            return VR(Err(kRelease));
        });
        EXPECT_EQ(std::move(guard).release(), Err(kRelease));
        EXPECT_EQ(std::move(guard).release(), Ok());   // already run: not again
    }
    EXPECT_EQ(runs, 1);
}

TEST(Finally, MoveTransfersTheDuty) {
    int runs = 0;
    {
        auto a = result::finally([&] { ++runs; });
        auto b = std::move(a);
        EXPECT_FALSE(a.active());   // NOLINT(bugprone-use-after-move)
        EXPECT_TRUE(b.active());
    }
    EXPECT_EQ(runs, 1);
}

std::string last_release_error;
int release_errors = 0;

TEST(Finally, DestructorErrorsGoToTheHandler) {
    EXPECT_EQ(result::get_release_error_handler(), nullptr);
    { auto guard = result::finally([] { return Result<void, int>(Err(1)); }); }   // dropped by default
    const auto previous = result::set_release_error_handler([](std::string_view e) {
        last_release_error = e;
        ++release_errors;
    });
    EXPECT_EQ(previous, nullptr);
    { auto guard = result::finally([] { return VR(Err(std::string("rollback failed"))); }); }
    EXPECT_EQ(release_errors, 1);
    EXPECT_EQ(last_release_error, "\"rollback failed\"");
    { auto guard = result::finally([] { return VR(Ok()); }); }
    EXPECT_EQ(release_errors, 1);
    result::set_release_error_handler(nullptr);
}

constexpr bool finally_in_constexpr() {
    int runs = 0;
    {
        auto guard = result::finally([&] { ++runs; });
    }
    {
        auto guard = result::finally([&] {
            ++runs;
            return Result<void, int>(Err(1));
        });
    }
    return runs == 2;
}
static_assert(finally_in_constexpr());

// --- the atomic-write example: a full disk shows up at close ------------------------------------

/** @brief A fake file system: a file whose close fails when the disk is full, and a set of names. */
struct FakeFs {
    bool disk_full = false;
    std::vector<std::string> files;

    struct File {
        std::string name;
        std::string buffered;
    };

    Result<File, Error> open_for_write(const std::string& name) {
        files.push_back(name);
        return Ok(File{name, {}});
    }
    static Result<void, Error> write(File& f, std::string_view data) {
        f.buffered += data;   // buffered: nothing can fail yet
        return result::Ok();
    }
    Result<void, Error> close(File&) const {
        if (disk_full) {
            return result::fail("no space left on device");
        }
        return result::Ok();
    }
    Result<void, Error> rename(const std::string& from, const std::string& to) {
        std::erase(files, from);
        files.push_back(to);
        return result::Ok();
    }
    void remove(const std::string& name) { std::erase(files, name); }

    Result<void, Error> write_file(const std::string& file, std::string_view content) {
        const std::string tmp = file + ".tmp";
        return result::bracket([&] { return open_for_write(tmp); }, [&](File& f) { return write(f, content); },
                               [&](File& f) { return close(f); })
            .and_then([&] { return rename(tmp, file); })
            .inspect_err([&](const Error&) { remove(tmp); });
    }
};

TEST(Bracket, AtomicWriteReportsAFullDiskAndCleansUp) {
    FakeFs fs;
    EXPECT_TRUE(fs.write_file("cx.toml", "x").is_ok());
    EXPECT_EQ(fs.files, std::vector<std::string>{"cx.toml"});

    fs.disk_full = true;
    auto r = fs.write_file("cx.lock", "y");
    ASSERT_TRUE(r.is_err());
    EXPECT_EQ(r.unwrap_err().message(), "no space left on device");
    EXPECT_EQ(fs.files, std::vector<std::string>{"cx.toml"});   // no cx.lock.tmp left behind
}

} // namespace
