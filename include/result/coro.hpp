/**
 * @file coro.hpp
 * @brief `co_await` as Rust's `?` operator, in coroutines that return a `Result` or an `Option`.
 *
 * @code
 * #include <result/coro.hpp>
 *
 * Result<Config, ConfigError> load(const std::filesystem::path& p) {
 *     auto text = co_await read_file(p);    // the value, or returns the error early
 *     auto toml = co_await parse_toml(text);
 *     co_await validate(toml);              // a Result<void, ConfigError>
 *     co_return Ok(Config::from(toml));
 * }
 * @endcode
 *
 * A function returning `Result<T, E>` (or `Option<T>`) becomes such a coroutine as soon as it uses
 * `co_await` or `co_return`; other functions are unaffected. Anything `RESULT_TRY` accepts can be
 * awaited (a `Result`, a `std::expected`, a `std::optional`, an `Option`, or a type with a
 * `try_traits` specialization), and errors convert to `E` like `RESULT_TRY`'s do (constructors or
 * `error_from`). End the coroutine with `co_return` and a value
 * that converts to `Result<T, E>` (`Ok(x)`, `Err(e)`, another `Result`, or a bare value of type
 * `T`); `co_return Ok();` for `Result<void, E>`.
 *
 * The coroutine frame is allocated on the heap unless the compiler elides it, so this is
 * convenient rather than free; `RESULT_TRY_ASSIGN` costs nothing.
 *
 * This is a separate header because it changes what `co_await` means in functions returning
 * `Result`, and it needs `<coroutine>`.
 */
#pragma once

#include <coroutine>
#include <cstddef>
#include <cstdlib>
#include <exception>
#include <new>
#include <optional>
#include <type_traits>
#include <utility>

#include "option.hpp"
#include "result.hpp"

namespace result {

namespace detail {

#if defined(__GNUC__) && !defined(__clang__)
/**
 * @brief Frees coroutine frames one step late, on GCC.
 *
 * A `Result` coroutine that `co_await`s an `Err` is destroyed from `await_suspend`, which the
 * standard allows. GCC's ramp function (the part of the coroutine that runs before the first
 * suspension) still reads the frame after that, so the frame's memory must outlive the
 * destruction a little: each freed frame is released when the next one is, or when the thread
 * ends.
 */
class DeferredFrameFree {
public:
    DeferredFrameFree() = default;
    DeferredFrameFree(const DeferredFrameFree&) = delete;
    DeferredFrameFree& operator=(const DeferredFrameFree&) = delete;
    ~DeferredFrameFree() { release(); }

    /** @brief Frees the previously deferred frame and defers this one. */
    void defer(void* frame, std::size_t size) noexcept {
        release();
        frame_ = frame;
        size_ = size;
    }

private:
    void release() noexcept {
        if (frame_ != nullptr) {
            ::operator delete(frame_, size_);
            frame_ = nullptr;
        }
    }

    void* frame_ = nullptr;
    std::size_t size_ = 0;
};

inline thread_local DeferredFrameFree deferred_frame_free;
#endif

template <class Ret>
class TryPromise;

/**
 * @brief What a `Result` (or `Option`) coroutine returns to its caller before converting to
 * `Ret`.
 *
 * It owns the storage the promise writes the result into, and tells the promise when it moves.
 * The coroutine has finished by the time it converts.
 */
template <class Ret>
class TryReturn {
public:
    explicit TryReturn(TryPromise<Ret>& promise) noexcept : promise_(&promise) { promise.connect(*this); }

    TryReturn(TryReturn&& other) noexcept
        : value_(std::move(other.value_)), exception_(std::move(other.exception_)), promise_(other.promise_) {
        if (promise_ != nullptr && !value_.has_value() && !exception_) {
            promise_->connect(*this);
        }
        other.promise_ = nullptr;
    }
    TryReturn(const TryReturn&) = delete;
    TryReturn& operator=(const TryReturn&) = delete;
    TryReturn& operator=(TryReturn&&) = delete;
    ~TryReturn() = default;

    /** @brief The coroutine's result; rethrows an exception that left the coroutine. */
    operator Ret() && { // NOLINT(google-explicit-constructor)
        if (exception_) {
            std::rethrow_exception(exception_);
        }
        if (!value_.has_value()) {
            panic("a Result coroutine finished without co_return");
        }
        return std::move(*value_);
    }

private:
    friend class TryPromise<Ret>;
    std::optional<Ret> value_;
    std::exception_ptr exception_;
    TryPromise<Ret>* promise_;
};

/** @brief The payload type a bare `co_return x;` constructs in place, `void` when there is none. */
template <class Ret>
struct bare_value {
    using type = void;
};
template <class T, class E>
struct bare_value<Result<T, E>> {
    using type = T;
};

template <class R>
class TryAwaiter;

/** @brief The promise of a coroutine returning `Ret`, a `Result` or an `Option`. */
template <class Ret>
class TryPromise {
public:
    TryReturn<Ret> get_return_object() noexcept { return TryReturn<Ret>(*this); }

    /** @brief The body runs right away, like a function's. */
    std::suspend_never initial_suspend() const noexcept { return {}; }
    /** @brief The frame frees itself when the body ends. */
    std::suspend_never final_suspend() const noexcept { return {}; }

    /** @brief `co_return x;` for anything that converts to `Ret`. */
    template <class U>
        requires std::is_constructible_v<Ret, U&&>
    void return_value(U&& value) {
        out_->emplace(std::forward<U>(value));
    }

    /** @brief `co_return x;` with a bare value of a `Result`'s type `T`. */
    template <class U, class T = typename bare_value<Ret>::type>
        requires(!std::is_constructible_v<Ret, U &&> && !std::is_void_v<T> && payload_constructible<T, U &&>)
    void return_value(U&& value) {
        out_->emplace(in_place_ok, std::forward<U>(value));
    }

    /**
     * @brief `co_await x` for anything `?` accepts (see `try_traits`): resumes with its value, or
     * ends the coroutine with its residual.
     */
    template <class R>
        requires tryable<R>
    TryAwaiter<R> await_transform(R&& r) noexcept {
        static_assert(std::is_constructible_v<Ret, decltype(try_residual(std::declval<R&&>()))>,
                      "co_await: the awaited value's error (its try_traits residual) doesn't convert to the "
                      "coroutine's return type");
        return TryAwaiter<R>(std::forward<R>(r));
    }

    /**
     * @brief Keeps an exception that left the body, to rethrow it from the conversion to `Ret` once
     * the frame is gone. (Rethrowing here would leave the frame suspended for someone to destroy,
     * which GCC doesn't do.)
     */
    void unhandled_exception() noexcept { *exception_out_ = std::current_exception(); }

    /** @brief Writes the results into `r`'s storage from now on. */
    void connect(TryReturn<Ret>& r) noexcept {
        out_ = &r.value_;
        exception_out_ = &r.exception_;
    }

    /** @brief Stores the residual (`Err(e)`, `std::nullopt`) that a `co_await` returned early with. */
    template <class Residual>
    void set_residual(Residual&& residual) {
        out_->emplace(std::forward<Residual>(residual));
    }

#if defined(__GNUC__) && !defined(__clang__)
    /**
     * @brief Allocates the frame. Not inlined, so GCC pairs it with the `operator delete` below
     * instead of with the global one (`-Wmismatched-new-delete`).
     */
    [[gnu::noinline]] static void* operator new(std::size_t size) { return ::operator new(size); }
    /** @brief Frees the frame one step late; see `DeferredFrameFree`. */
    static void operator delete(void* frame, std::size_t size) noexcept { deferred_frame_free.defer(frame, size); }
#endif

private:
    friend class TryReturn<Ret>;
    std::optional<Ret>* out_ = nullptr;
    std::exception_ptr* exception_out_ = nullptr;
};

/** @brief Satisfied by the promises of `Result` and `Option` coroutines. */
template <class P>
inline constexpr bool is_try_promise_v = false;
template <class Ret>
inline constexpr bool is_try_promise_v<TryPromise<Ret>> = true;

/**
 * @brief Awaits anything `?` accepts: resumes with its value, or ends the coroutine with its
 * residual.
 *
 * @tparam R the awaited type, possibly a reference to it.
 */
template <class R>
class TryAwaiter {
public:
    explicit TryAwaiter(R&& r) noexcept : operand_(std::forward<R>(r)) {}

    /** @brief A value resumes at once. */
    [[nodiscard]] bool await_ready() const { return !try_is_break(operand_); }

    /** @brief The residual is stored in the promise, and the coroutine is destroyed. */
    template <class P>
    void await_suspend(std::coroutine_handle<P> handle) {
        static_assert(is_try_promise_v<P>, "co_await on a Result needs a coroutine that returns a Result or an Option");
        handle.promise().set_residual(try_residual(std::forward<R>(operand_)));
        handle.destroy();
    }

    /** @brief The value, moved out of an rvalue operand. */
    decltype(auto) await_resume() { return try_continue(std::forward<R>(operand_)); }

private:
    R&& operand_;
};

} // namespace detail

/**
 * @brief Makes a `Result` awaitable inside a coroutine that returns a `Result`.
 *
 * Coroutines that return a `Result` or an `Option` accept any operand of `?` through their
 * promise's `await_transform`; this operator remains for code that names it.
 *
 * @param r the `Result`; its value is moved out when it is an rvalue.
 * @return the awaiter.
 */
template <class R>
    requires detail::result_type<R>
[[nodiscard]] detail::TryAwaiter<R> operator co_await(R&& r) noexcept {
    return detail::TryAwaiter<R>(std::forward<R>(r));
}

} // namespace result

/// @cond RESULT_STD_SPECIALIZATIONS
// Functions returning `Result<T, E>` that use `co_await` or `co_return` are `Result` coroutines.
template <class T, class E, class... Args>
struct std::coroutine_traits<result::Result<T, E>, Args...> {
    using promise_type = result::detail::TryPromise<result::Result<T, E>>;
};

// Functions returning `Option<T>` that use `co_await` or `co_return` are `Option` coroutines.
template <class T, class... Args>
struct std::coroutine_traits<result::Option<T>, Args...> {
    using promise_type = result::detail::TryPromise<result::Option<T>>;
};
/// @endcond
