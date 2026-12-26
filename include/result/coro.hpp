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
 * Each call needs a coroutine frame. Frames are recycled per thread (see `detail::FramePool`), so
 * a call doesn't reach the heap once the first frame of its size is cached; still, a call costs
 * more than `RESULT_TRY_ASSIGN`, which costs nothing.
 *
 * This is a separate header because it changes what `co_await` means in functions returning
 * `Result`, and it needs `<coroutine>`.
 */
#pragma once

// The library's local names (`R`, `E`, ...) can't know the globals of the file that includes it, so
// MSVC's C4459 ("declaration hides global declaration") about them is noise.
#if defined(_MSC_VER) && !defined(__clang__)
#pragma warning(push)
#pragma warning(disable : 4459)
#endif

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

/** @cond RESULT_INTERNAL */
#if defined(__SANITIZE_ADDRESS__)
#define RESULT_DETAIL_ASAN 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define RESULT_DETAIL_ASAN 1
#endif
#endif
#if !defined(RESULT_DETAIL_ASAN)
#define RESULT_DETAIL_ASAN 0
#endif
/** @endcond */

/**
 * @brief Frees memory from `::operator new(size)`, with the sized `operator delete` where the
 * compiler enables it (not Clang 18 and older, by default).
 */
inline void free_frame_memory(void* memory, [[maybe_unused]] std::size_t size) noexcept {
#if defined(__cpp_sized_deallocation)
    ::operator delete(memory, size);
#else
    ::operator delete(memory);
#endif
}

/**
 * @brief Recycles the frames of `Result` and `Option` coroutines, per thread.
 *
 * Every call to such a coroutine needs a frame, and compilers rarely elide its allocation (GCC
 * never does). A freed frame goes into a small per-thread cache, sorted by size class, and the
 * next frame of the same class reuses it instead of calling `::operator new`. The cache holds at
 * most `per_class` frames in each of `classes` size classes (up to 1 KiB), so at most 64 KiB per
 * thread; bigger frames go straight to the global allocator. These coroutines never suspend, so a
 * frame is always freed on the thread that allocated it.
 *
 * On GCC, the most recently freed frame is kept aside for one more step before it can be reused
 * or released. A `Result` coroutine that `co_await`s an `Err` is destroyed from `await_suspend`,
 * which the standard allows, but GCC's ramp function (the part of the coroutine that runs before
 * the first suspension) still reads the frame after that, so the memory must outlive the
 * destruction a little.
 *
 * Built with AddressSanitizer, frames go back to the global allocator (still one step late on
 * GCC), so the sanitizer keeps catching uses after free.
 *
 * The pool is constant-initialized and trivially destructible, so reaching it needs no TLS
 * guard. The frames it holds are freed at thread exit by a `FramePoolCleanup`, set up by the
 * first allocation that misses the cache.
 */
class FramePool {
public:
    /** @brief The width of a size class in bytes. */
    static constexpr std::size_t granule = 64;
    /** @brief The number of size classes: frames up to `granule * classes` bytes are cached. */
    static constexpr std::size_t classes = 16;
    /** @brief The most frames cached in each size class. */
    static constexpr unsigned char per_class = 4;

    /**
     * @brief Allocates a frame of `size` bytes, reusing a cached one of its size class.
     *
     * @param size the frame size the compiler asks for.
     * @return memory aligned like `::operator new`'s.
     */
    void* allocate(std::size_t size) {
        const std::size_t c = class_of(size);
        if (c < classes && heads_[c] != nullptr) {
            Node* node = heads_[c];
            heads_[c] = node->next;
            --counts_[c];
            return node;
        }
        if (!cleanup_registered_) {
            register_cleanup();
        }
        return ::operator new(rounded(size));
    }

    /**
     * @brief Takes back a frame from `allocate(size)`: caches it, or frees it.
     *
     * @param frame the frame.
     * @param size the size it was allocated with.
     */
    void deallocate(void* frame, std::size_t size) noexcept {
#if defined(__GNUC__) && !defined(__clang__)
        // GCC 13 and 14 free the frame twice when an exception leaves the coroutine's body. The
        // second call names the frame that is still held back, which no other frame can share
        // (it isn't cached or released yet), so it is ignored.
        if (frame == deferred_) {
            return;
        }
        std::swap(frame, deferred_);
        std::swap(size, deferred_size_);
        if (frame == nullptr) {
            return;
        }
#endif
        const std::size_t c = class_of(size);
        if (pooled && c < classes && counts_[c] < per_class) {
            heads_[c] = ::new (frame) Node{heads_[c]};
            ++counts_[c];
            return;
        }
        free_frame_memory(frame, rounded(size));
    }

    /**
     * @brief Frees every cached frame, and from now on frees frames instead of caching them: every
     * size class is marked full.
     */
    void close() noexcept {
        for (std::size_t c = 0; c < classes; ++c) {
            while (heads_[c] != nullptr) {
                Node* node = heads_[c];
                heads_[c] = node->next;
                free_frame_memory(static_cast<void*>(node), (c + 1) * granule);
            }
            counts_[c] = per_class;
        }
#if defined(__GNUC__) && !defined(__clang__)
        if (deferred_ != nullptr) {
            free_frame_memory(deferred_, rounded(deferred_size_));
            deferred_ = nullptr;
        }
#endif
    }

private:
    /** @brief A cached frame: the next one of its class. */
    struct Node {
        Node* next;
    };

    /** @brief Whether frames are cached at all: not under AddressSanitizer. */
    static constexpr bool pooled = !RESULT_DETAIL_ASAN;

    /** @brief The size class of a frame of `size` bytes; `classes` or more when it isn't cached. */
    static constexpr std::size_t class_of(std::size_t size) noexcept { return (size - 1) / granule; }

    /** @brief The bytes allocated for a frame of `size` bytes: its class's full width, when cached. */
    static constexpr std::size_t rounded(std::size_t size) noexcept {
        if constexpr (pooled) {
            return class_of(size) < classes ? (class_of(size) + 1) * granule : size;
        } else {
            return size;
        }
    }

    /**
     * @brief Makes sure `close()` runs at thread exit. Called on the first allocation that misses
     * the cache, which comes before any frame is cached. Defined after `FramePoolCleanup`.
     */
    void register_cleanup() noexcept;

    Node* heads_[classes] = {};
    unsigned char counts_[classes] = {};
    bool cleanup_registered_ = false;
#if defined(__GNUC__) && !defined(__clang__)
    void* deferred_ = nullptr;
    std::size_t deferred_size_ = 0;
#endif
};

/** @brief This thread's frame pool. */
inline constinit thread_local FramePool frame_pool;

/** @brief Closes this thread's frame pool when the thread ends. */
struct FramePoolCleanup {
    FramePoolCleanup() = default;
    FramePoolCleanup(const FramePoolCleanup&) = delete;
    FramePoolCleanup& operator=(const FramePoolCleanup&) = delete;
    ~FramePoolCleanup() { frame_pool.close(); }
};

#if defined(__GNUC__) || defined(__clang__)
[[gnu::cold, gnu::noinline]]
#endif
inline void FramePool::register_cleanup() noexcept {
    cleanup_registered_ = true;
    static thread_local FramePoolCleanup cleanup;
    static_cast<void>(cleanup);
}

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

    /**
     * @brief The coroutine's result, moved out; rethrows an exception that left the coroutine.
     *
     * Not `&&`-qualified: MSVC converts the return object as an lvalue.
     */
    operator Ret() { // NOLINT(google-explicit-constructor)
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
    void return_value(U&& value) noexcept(std::is_nothrow_constructible_v<Ret, U&&>) {
        out_->emplace(std::forward<U>(value));
    }

    /** @brief `co_return x;` with a bare value of a `Result`'s type `T`. */
    template <class U, class T = typename bare_value<Ret>::type>
        requires(!std::is_constructible_v<Ret, U &&> && !std::is_void_v<T> && payload_constructible<T, U &&>)
    void return_value(U&& value) noexcept(std::is_nothrow_constructible_v<Ret, const InPlaceOk&, U&&>) {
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
    void set_residual(Residual&& residual) noexcept(std::is_nothrow_constructible_v<Ret, Residual&&>) {
        out_->emplace(std::forward<Residual>(residual));
    }

    /** @brief Allocates the frame, reusing a recycled one; see `FramePool`. */
    static void* operator new(std::size_t size) { return frame_pool.allocate(size); }
    /** @brief Gives the frame back to this thread's `FramePool`. */
    static void operator delete(void* frame, std::size_t size) noexcept { frame_pool.deallocate(frame, size); }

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
    [[nodiscard]] bool await_ready() const noexcept(noexcept(try_is_break(operand_))) { return !try_is_break(operand_); }

    /** @brief The residual is stored in the promise, and the coroutine is destroyed. */
    template <class P>
    void await_suspend(std::coroutine_handle<P> handle) noexcept(
        noexcept(handle.promise().set_residual(try_residual(std::forward<R>(operand_))))) {
        static_assert(is_try_promise_v<P>, "co_await on a Result needs a coroutine that returns a Result or an Option");
        handle.promise().set_residual(try_residual(std::forward<R>(operand_)));
        handle.destroy();
    }

    /** @brief The value, moved out of an rvalue operand. */
    decltype(auto) await_resume() noexcept(noexcept(try_continue(std::forward<R>(operand_)))) {
        return try_continue(std::forward<R>(operand_));
    }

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

#if defined(_MSC_VER) && !defined(__clang__)
#pragma warning(pop)
#endif
