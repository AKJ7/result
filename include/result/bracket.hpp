/**
 * @file bracket.hpp
 * @brief Releases that can fail: `result::bracket` (acquire, use, release), the scope guard
 * `result::Finally`, and `result::merge_errors`.
 *
 * RAII guarantees cleanup, but a destructor can't report anything. That is right for most
 * resources: freeing memory or closing a file you only read can't usefully fail, and a destructor
 * or a `std::unique_ptr` with a deleter is the simplest answer. This header is for the other
 * resources, whose release is part of the work: closing a file you wrote (the last bytes are
 * written then, so a full disk shows up there), `fsync`, committing a transaction, finishing a
 * compressed stream. Their release returns a `Result`, and its error must neither be lost nor hide
 * the error of the work itself. (Haskell calls this `bracket`; some libraries call it
 * `with_resource`.)
 *
 * @code
 * #include <result/bracket.hpp>
 *
 * Result<void, Error> write_file(const path& file, std::string_view content) {
 *     auto tmp = path(file) += ".tmp";
 *     return result::bracket([&] { return open_for_write(tmp); },              // Result<File, Error>
 *                            [&](File& f) { return f.write(content); },        // Result<void, Error>
 *                            [&](File& f) { return f.close(); })               // Result<void, Error>
 *         .and_then([&] { return rename(tmp, file); })
 *         .inspect_err([&](const Error&) { std::filesystem::remove(tmp); });
 * }
 * @endcode
 *
 * When both the work and the release fail, the work's error is returned: it happened first and
 * probably caused the other. For `result::Error` the release error is kept as a note on it
 * (`Error::with_note`), so `{}` and `{:#}` show both; for other error types, a `merge` function
 * chooses, and without one the release error is dropped.
 */
#pragma once

// The library's local names (`R`, `E`, ...) can't know the globals of the file that includes it, so
// MSVC's C4459 ("declaration hides global declaration") about them is noise.
#if defined(_MSC_VER) && !defined(__clang__)
#pragma warning(push)
#pragma warning(disable : 4459)
#endif

#include <atomic>
#include <concepts>
#include <functional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

#include "result.hpp"

namespace result {

/**
 * @brief A function called with the `Debug` text of an error that a `Finally` guard's release
 * returned from its destructor, where it can't be returned to anyone.
 *
 * It is called from a destructor, so it must not throw.
 */
using ReleaseErrorHandler = void (*)(std::string_view error);

namespace detail {

/** @brief The installed release error handler; `nullptr` drops the errors. */
inline std::atomic<ReleaseErrorHandler> release_error_handler{nullptr};

/** @brief The `merge` argument when none is given: `result::Error` keeps the release error as a note, other errors drop it. */
struct NoMerge {};

/** @brief Satisfied by errors that can carry a note and describe themselves: `result::Error` and `BasicError<Kind>`. */
template <class E>
concept notable_error = requires(E&& e, const E& c) {
    { std::move(e).with_note(std::string()) } -> std::convertible_to<E>;
    { c.to_string() } -> std::convertible_to<std::string>;
};

/** @brief Satisfied by what a release may return: nothing, or a `Result<void, G>`. */
template <class X>
concept release_result = std::is_void_v<X> || (result_type<X> && std::is_void_v<typename std::remove_cvref_t<X>::value_type>);

/** @brief The error both failing gives: `merge(use_error, release_error)`, the use error with a note, or the use error alone. */
template <class E, class G, class Merge>
[[nodiscard]] constexpr E combine_errors(E&& use_error, [[maybe_unused]] G&& release_error, [[maybe_unused]] Merge& merge) {
    if constexpr (!std::is_same_v<Merge, NoMerge>) {
        static_assert(std::is_invocable_r_v<E, Merge&, E&&, E&&>,
                      "merge_errors: merge must take the use error and the release error, and return the error");
        return std::invoke(merge, std::move(use_error), convert_error<E>(std::forward<G>(release_error)));
    } else if constexpr (notable_error<E>) {
        const E released = convert_error<E>(std::forward<G>(release_error));
        return std::move(use_error).with_note("while releasing: " + std::string(released.to_string()));
    } else {
        return std::move(use_error);
    }
}

/** @brief Calls the release error handler, if one is installed, with the `Debug` text of `error`. */
template <class G>
void report_release_error(const G& error) noexcept {
    if (ReleaseErrorHandler handler = release_error_handler.load()) {
#if RESULT_HAS_EXCEPTIONS
        try {
            handler(debug_string(error));
        } catch (...) {
            // The handler runs in a destructor: an exception from it (or from formatting) is dropped.
        }
#else
        handler(debug_string(error));
#endif
    }
}

/** @brief Runs a `bracket`'s release when `use` exits by an exception; its result is dropped. */
template <class Release, class Resource>
struct ReleaseOnUnwind {
    Release& release;
    Resource& resource;
    bool armed = true;

    constexpr ReleaseOnUnwind(Release& r, Resource& res) noexcept : release(r), resource(res) {}
    ReleaseOnUnwind(const ReleaseOnUnwind&) = delete;
    ReleaseOnUnwind& operator=(const ReleaseOnUnwind&) = delete;
    constexpr ~ReleaseOnUnwind() {
        if (armed) {
            static_cast<void>(std::invoke(release, resource));
        }
    }
};

/** @brief The value type of the `Result` that `bracket` returns, for a `use` returning `U`. */
template <class U>
struct used_value {
    using type = std::remove_cvref_t<U>;
};
template <class U>
    requires result_type<U>
struct used_value<U> {
    using type = typename std::remove_cvref_t<U>::value_type;
};

} // namespace detail

/**
 * @brief Installs the handler for errors that a `Finally` guard's release returns in its
 * destructor, for the whole program; by default they are dropped.
 *
 * @code
 * result::set_release_error_handler([](std::string_view e) { std::fprintf(stderr, "cleanup failed: %.*s\n", ...); });
 * @endcode
 *
 * @param handler the new handler, or `nullptr` to drop the errors.
 * @return the previous handler.
 */
inline ReleaseErrorHandler set_release_error_handler(ReleaseErrorHandler handler) noexcept {
    return detail::release_error_handler.exchange(handler);
}

/** @brief The installed release error handler, or `nullptr` when errors are dropped. */
[[nodiscard]] inline ReleaseErrorHandler get_release_error_handler() noexcept {
    return detail::release_error_handler.load();
}

/**
 * @brief Combines the result of some work with the result of releasing what it used.
 *
 * | `main` | `released` | returns |
 * | --- | --- | --- |
 * | `Ok(t)` | `Ok` | `Ok(t)` |
 * | `Ok(t)` | `Err(r)` | `Err(r)`: the work isn't done if the release failed |
 * | `Err(u)` | `Ok` | `Err(u)` |
 * | `Err(u)` | `Err(r)` | `Err(u)`, with `r` merged in (see below) |
 *
 * When both fail, `merge(u, r)` gives the error. Without `merge`, a `result::Error` keeps `r` as a
 * note ("while releasing: ..."), and any other error type drops it.
 *
 * @code
 * auto written = write_all(f, data);
 * return result::merge_errors(std::move(written), f.close());
 * @endcode
 *
 * @param main the result of the work.
 * @param released the result of the release; its error converts to `E` as `RESULT_TRY` converts it.
 * @param merge optional: `merge(E use_error, E release_error) -> E`.
 * @return the combined result.
 */
template <class T, class E, class G, class Merge = detail::NoMerge>
[[nodiscard]] constexpr Result<T, E> merge_errors(Result<T, E> main, Result<void, G> released, Merge merge = {}) {
    static_assert(!std::is_reference_v<E>, "merge_errors: the error type must be a value type");
    static_assert(detail::error_convertible<E, G&&>,
                  "merge_errors: the release error must convert to the main error type, as RESULT_TRY converts it");
    if (released.is_ok()) [[likely]] {
        return main;
    }
    if (main.is_ok()) {
        return Result<T, E>(detail::err_ref(std::move(released).unwrap_err_unchecked()));
    }
    return Result<T, E>(in_place_err, detail::combine_errors(std::move(main).unwrap_err_unchecked(),
                                                             std::move(released).unwrap_err_unchecked(), merge));
}

/**
 * @brief Acquires a resource, uses it, and always releases it, with a release that can fail:
 * Haskell's `bracket`.
 *
 * - `acquire()` returns `Result<R, E>`. If it fails, its error is returned, and neither `use` nor
 *   `release` runs.
 * - `use(R&)` returns a `Result<T, G>` or a plain `T` (`void` included).
 * - `release(R&)` returns a `Result<void, G>`, or `void` for a release that can't fail. It runs
 *   exactly once whenever `acquire` succeeded: after `use` returns, and while an exception from
 *   `use` propagates (then its result is dropped, since nothing can be thrown during unwinding;
 *   a release that throws there ends the program).
 *
 * The result follows `merge_errors`: `use`'s error wins over `release`'s, which a `result::Error`
 * keeps as a note, and `merge` combines for other error types. `use` and `release` errors convert
 * to `E` as `RESULT_TRY` converts them.
 *
 * `use` gets the resource by reference, so `release` sees the same object afterwards. Code that
 * consumes the resource, or juggles several, can release by hand with `finally` and
 * `merge_errors`.
 *
 * @param acquire returns `Result<R, E>`.
 * @param use called with `R&` once acquired.
 * @param release called with `R&` once acquired.
 * @param merge optional: `merge(E use_error, E release_error) -> E`, for when both fail.
 * @return `Result<T, E>`.
 */
template <class Acquire, class Use, class Release, class Merge = detail::NoMerge>
[[nodiscard]] constexpr auto bracket(Acquire&& acquire, Use&& use, Release&& release, Merge merge = {}) {
    using A = std::remove_cvref_t<std::invoke_result_t<Acquire>>;
    static_assert(detail::result_type<A>, "bracket: acquire must return a Result holding the resource");
    using Resource = typename A::value_type;
    static_assert(!std::is_void_v<Resource>, "bracket: acquire must return a Result holding the resource, not void");
    using E = std::remove_cvref_t<typename A::error_type>;
    using Ref = std::remove_reference_t<Resource>&;
    static_assert(std::is_invocable_v<Use, Ref>, "bracket: use must accept the resource as R&");
    static_assert(std::is_invocable_v<Release, Ref>, "bracket: release must accept the resource as R&");
    using U = std::invoke_result_t<Use, Ref>;
    using X = std::invoke_result_t<Release, Ref>;
    static_assert(detail::release_result<X>, "bracket: release must return void or a Result<void, E>");
    using R = Result<typename detail::used_value<U>::type, E>;

    A acquired = std::invoke(std::forward<Acquire>(acquire));
    if (acquired.is_err()) {
        return R(in_place_err, std::move(acquired).unwrap_err_unchecked());
    }
    Ref resource = acquired.unwrap_unchecked();
    detail::ReleaseOnUnwind<std::remove_reference_t<Release>, std::remove_reference_t<Resource>> guard{release,
                                                                                                       resource};
    R used = [&] {
        if constexpr (detail::result_type<U>) {
            static_assert(detail::error_convertible<E, typename std::remove_cvref_t<U>::error_type&&>,
                          "bracket: use's error must convert to acquire's error type, as RESULT_TRY converts it");
            return R(std::invoke(std::forward<Use>(use), resource));
        } else if constexpr (std::is_void_v<U>) {
            std::invoke(std::forward<Use>(use), resource);
            return R(in_place_ok);
        } else {
            return R(in_place_ok, std::invoke(std::forward<Use>(use), resource));
        }
    }();
    guard.armed = false;
    if constexpr (std::is_void_v<X>) {
        std::invoke(release, resource);
        return used;
    } else {
        return merge_errors(std::move(used), std::invoke(release, resource), std::move(merge));
    }
}

/**
 * @brief A scope guard whose release can fail: runs `f` when it goes out of scope, unless
 * dismissed, and lets you run it early to get its `Result`.
 *
 * For code that doesn't fit `bracket`'s three callbacks: several resources, or early returns
 * through `RESULT_TRY`.
 *
 * @code
 * Result<void, Error> export_db(Db& db, const path& out) {
 *     RESULT_TRY_ASSIGN(auto tx, db.begin());
 *     auto guard = result::finally([&] { return tx.rollback(); });   // on every exit, unless dismissed
 *     RESULT_TRY_VOID(write_rows(tx, out));                            // early return: rollback runs
 *     guard.dismiss();
 *     return tx.commit();
 * }
 * @endcode
 *
 * In the destructor, an error `f` returns can't go anywhere: it is passed to the release error
 * handler (`set_release_error_handler`), which drops it by default. To see it, call
 * `std::move(guard).release()`, which runs `f` now and returns its result, and combine that with
 * the main result (`merge_errors`). `f` must not throw from the destructor.
 *
 * Moving a guard moves the duty to run `f`; it can't be copied.
 *
 * @tparam F the release: called with no arguments, returns `void` or a `Result<void, E>`.
 */
template <class F>
class [[nodiscard]] Finally {
    static_assert(detail::release_result<std::invoke_result_t<F&>>,
                  "finally: the function must return void or a Result<void, E>");

    using Ret = std::invoke_result_t<F&>;

public:
    /** @brief A guard that runs `f` on destruction. */
    constexpr explicit Finally(F f) noexcept(std::is_nothrow_move_constructible_v<F>) : f_(std::move(f)) {}

    /** @brief Takes over `other`'s duty to run its function; `other` no longer runs it. */
    constexpr Finally(Finally&& other) noexcept(std::is_nothrow_move_constructible_v<F>)
        : f_(std::move(other.f_)), armed_(std::exchange(other.armed_, false)) {}

    Finally(const Finally&) = delete;
    Finally& operator=(const Finally&) = delete;
    Finally& operator=(Finally&&) = delete;

    /** @brief Runs the function, unless it was dismissed or already run; an error goes to the release error handler. */
    constexpr ~Finally() {
        if (armed_) {
            if constexpr (std::is_void_v<Ret>) {
                std::invoke(f_);
            } else {
                const Ret released = std::invoke(f_);
                if (released.is_err() && !std::is_constant_evaluated()) {
                    detail::report_release_error(released.as_ref().unwrap_err_unchecked());
                }
            }
        }
    }

    /** @brief Don't run the function: the work it would undo succeeded. */
    constexpr void dismiss() noexcept { armed_ = false; }

    /** @brief Whether the function will still run. */
    [[nodiscard]] constexpr bool active() const noexcept { return armed_; }

    /**
     * @brief Runs the function now, and returns its result; the destructor won't run it again.
     *
     * @return what the function returns; for a guard that was dismissed or already run, `Ok()`
     * (or nothing), without running it.
     */
    constexpr Ret release() && {
        if (!std::exchange(armed_, false)) {
            if constexpr (!std::is_void_v<Ret>) {
                return Ret(in_place_ok);
            } else {
                return;
            }
        }
        return std::invoke(f_);
    }

private:
    F f_;
    bool armed_ = true;
};

/**
 * @brief Makes a `Finally` guard that runs `f` when it goes out of scope.
 *
 * @param f returns `void` or a `Result<void, E>`; copied or moved into the guard.
 * @return the guard.
 */
template <class F>
[[nodiscard]] constexpr Finally<std::decay_t<F>> finally(F&& f) noexcept(
    std::is_nothrow_constructible_v<std::decay_t<F>, F&&>) {
    return Finally<std::decay_t<F>>(std::forward<F>(f));
}

} // namespace result

#if defined(_MSC_VER) && !defined(__clang__)
#pragma warning(pop)
#endif
