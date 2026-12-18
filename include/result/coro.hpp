/**
 * @file coro.hpp
 * @brief `co_await` as Rust's `?` operator, in coroutines that return a `Result`.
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
 * A function returning `Result<T, E>` becomes such a coroutine as soon as it uses `co_await` or
 * `co_return`; other functions are unaffected. The awaited `Result`s' errors convert to `E` like
 * `RESULT_TRY`'s do (constructors or `error_from`). End the coroutine with `co_return` and a value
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

template <class T, class E>
class ResultPromise;

/**
 * @brief What a `Result` coroutine returns to its caller before converting to the `Result`.
 *
 * It owns the storage the promise writes the result into, and tells the promise when it moves.
 * The coroutine has finished by the time it converts.
 */
template <class T, class E>
class ResultReturn {
public:
    explicit ResultReturn(ResultPromise<T, E>& promise) noexcept : promise_(&promise) { promise.connect(*this); }

    ResultReturn(ResultReturn&& other) noexcept
        : value_(std::move(other.value_)), exception_(std::move(other.exception_)), promise_(other.promise_) {
        if (promise_ != nullptr && !value_.has_value() && !exception_) {
            promise_->connect(*this);
        }
        other.promise_ = nullptr;
    }
    ResultReturn(const ResultReturn&) = delete;
    ResultReturn& operator=(const ResultReturn&) = delete;
    ResultReturn& operator=(ResultReturn&&) = delete;
    ~ResultReturn() = default;

    /** @brief The coroutine's result; rethrows an exception that left the coroutine. */
    operator Result<T, E>() && { // NOLINT(google-explicit-constructor)
        if (exception_) {
            std::rethrow_exception(exception_);
        }
        if (!value_.has_value()) {
            panic("a Result coroutine finished without co_return");
        }
        return std::move(*value_);
    }

private:
    friend class ResultPromise<T, E>;
    std::optional<Result<T, E>> value_;
    std::exception_ptr exception_;
    ResultPromise<T, E>* promise_;
};

/** @brief The promise of a coroutine returning `Result<T, E>`. */
template <class T, class E>
class ResultPromise {
public:
    ResultReturn<T, E> get_return_object() noexcept { return ResultReturn<T, E>(*this); }

    /** @brief The body runs right away, like a function's. */
    std::suspend_never initial_suspend() const noexcept { return {}; }
    /** @brief The frame frees itself when the body ends. */
    std::suspend_never final_suspend() const noexcept { return {}; }

    /** @brief `co_return x;` for anything that converts to the `Result`. */
    template <class U>
        requires std::is_constructible_v<Result<T, E>, U&&>
    void return_value(U&& value) {
        out_->emplace(std::forward<U>(value));
    }

    /** @brief `co_return x;` with a bare value of type `T`. */
    template <class U>
        requires(!std::is_constructible_v<Result<T, E>, U &&> && !std::is_void_v<T> &&
                 payload_constructible<T, U &&>)
    void return_value(U&& value) {
        out_->emplace(in_place_ok, std::forward<U>(value));
    }

    /**
     * @brief Keeps an exception that left the body, to rethrow it from the conversion to `Result`
     * once the frame is gone. (Rethrowing here would leave the frame suspended for someone to
     * destroy, which GCC doesn't do.)
     */
    void unhandled_exception() noexcept { *exception_out_ = std::current_exception(); }

    /** @brief Writes the results into `r`'s storage from now on. */
    void connect(ResultReturn<T, E>& r) noexcept {
        out_ = &r.value_;
        exception_out_ = &r.exception_;
    }

    /** @brief Stores an error that a `co_await` returned early with. */
    template <class G>
    void set_error(G&& error) {
        out_->emplace(Err(std::forward<G>(error)));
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
    friend class ResultReturn<T, E>;
    std::optional<Result<T, E>>* out_ = nullptr;
    std::exception_ptr* exception_out_ = nullptr;
};

/** @brief Satisfied by the promises of `Result` coroutines. */
template <class P>
inline constexpr bool is_result_promise_v = false;
template <class T, class E>
inline constexpr bool is_result_promise_v<ResultPromise<T, E>> = true;

/**
 * @brief Awaits a `Result`: resumes with its value, or ends the coroutine with its error.
 *
 * @tparam R the awaited `Result`, possibly a reference to one.
 */
template <class R>
class ResultAwaiter {
public:
    explicit ResultAwaiter(R&& r) noexcept : result_(std::forward<R>(r)) {}

    /** @brief An `Ok` resumes at once. */
    [[nodiscard]] bool await_ready() const noexcept { return result_.is_ok(); }

    /** @brief An `Err` is stored in the promise, and the coroutine is destroyed. */
    template <class P>
    void await_suspend(std::coroutine_handle<P> handle) {
        static_assert(is_result_promise_v<P>, "co_await on a Result needs a coroutine that returns a Result");
        handle.promise().set_error(std::forward<R>(result_).unwrap_err_unchecked());
        handle.destroy();
    }

    /** @brief The value, moved out of an rvalue `Result`. */
    decltype(auto) await_resume() { return std::forward<R>(result_).unwrap_unchecked(); }

private:
    R&& result_;
};

} // namespace detail

/**
 * @brief Makes a `Result` awaitable inside a coroutine that returns a `Result`.
 *
 * @param r the `Result`; its value is moved out when it is an rvalue.
 * @return the awaiter.
 */
template <class R>
    requires detail::result_type<R>
[[nodiscard]] detail::ResultAwaiter<R> operator co_await(R&& r) noexcept {
    return detail::ResultAwaiter<R>(std::forward<R>(r));
}

} // namespace result

/// @cond RESULT_STD_SPECIALIZATIONS
// Functions returning `Result<T, E>` that use `co_await` or `co_return` are `Result` coroutines.
template <class T, class E, class... Args>
struct std::coroutine_traits<result::Result<T, E>, Args...> {
    using promise_type = result::detail::ResultPromise<T, E>;
};
/// @endcond
