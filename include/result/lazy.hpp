/**
 * @file lazy.hpp
 * @brief Deferred work: `result::Lazy`, a step that runs when asked, with `Result`'s combinators,
 * retries and memoisation; `result::AnyLazy`, its type-erased form; and `first_ok` over a list of
 * fallbacks.
 *
 * @code
 * #include <result/lazy.hpp>
 *
 * // A description of the work: nothing runs yet.
 * auto fetch = result::lazy([&] { return perform_once(request); })   // returns Result<Response, Error>
 *                  .and_then(check_status)
 *                  .map(parse_body);
 *
 * Result<Body, Error> a = fetch.run();                                 // runs it, every time
 *
 * Result<Body, Error> b = fetch.retry({.attempts = 3,                  // runs again on errors
 *                                      .when = is_spurious,
 *                                      .backoff = result::exponential(250ms),
 *                                      .on_retry = [](const Error& e, unsigned left) { warn(e, left); }});
 *
 * static auto config = result::lazy(load_config).memoize_sync();       // loads once; again after an Err
 * Result<const Config&, Error> c = config.get();
 * @endcode
 *
 * A `Lazy` that captures by reference must not outlive what it captures. That is the rule for
 * every lambda, but it is easier to forget when the work runs later.
 *
 * This header includes `<chrono>`, `<mutex>` and `<thread>`, which `<result/result.hpp>` doesn't.
 */
#pragma once

// The library's local names (`R`, `E`, ...) can't know the globals of the file that includes it, so
// MSVC's C4459 ("declaration hides global declaration") about them is noise.
#if defined(_MSC_VER) && !defined(__clang__)
#pragma warning(push)
#pragma warning(disable : 4459)
#endif

#include <atomic>
#include <chrono>
#include <cstddef>
#include <functional>
#include <memory>
#include <mutex>
#include <new>
#include <optional>
#include <thread>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

#include "result.hpp"

namespace result {

template <class F>
class Lazy;
template <class R>
class AnyLazy;

namespace detail {

template <class T>
inline constexpr bool is_lazy_class_v = false;
template <class F>
inline constexpr bool is_lazy_class_v<Lazy<F>> = true;

template <class T>
inline constexpr bool is_lazy_v = is_lazy_class_v<T>;
template <class R>
inline constexpr bool is_lazy_v<AnyLazy<R>> = true;

/** @brief Satisfied by `Lazy` and `AnyLazy`, ignoring references and cv-qualifiers. */
template <class T>
concept lazy_type = is_lazy_v<std::remove_cvref_t<T>>;

/** @brief A callback for `Lazy::and_then`: calls `g`, and runs what it returns if that is a `Lazy`. */
template <class G>
struct RunIfLazy {
    G& g;

    template <class... A>
        requires std::is_invocable_v<G&, A&&...>
    constexpr decltype(auto) operator()(A&&... a) const {
        if constexpr (lazy_type<std::invoke_result_t<G&, A&&...>>) {
            return std::invoke(g, std::forward<A>(a)...).run();
        } else {
            return std::invoke(g, std::forward<A>(a)...);
        }
    }
};

/** @brief The step `Lazy::map` and its siblings compose: runs `f`, then applies `Op` with `g`. */
template <class F, class G, class Op>
struct Step {
    F f;
    G g;

    constexpr decltype(auto) operator()() & { return Op::apply(std::invoke(f), g); }
    constexpr decltype(auto) operator()() const& { return Op::apply(std::invoke(f), g); }
    constexpr decltype(auto) operator()() && { return Op::apply(std::invoke(std::move(f)), g); }
};

struct MapOp {
    template <class R, class G>
    static constexpr auto apply(R&& r, G& g) {
        return std::forward<R>(r).map(g);
    }
};
struct MapErrOp {
    template <class R, class G>
    static constexpr auto apply(R&& r, G& g) {
        return std::forward<R>(r).map_err(g);
    }
};
struct AndThenOp {
    template <class R, class G>
    static constexpr auto apply(R&& r, G& g) {
        return std::forward<R>(r).and_then(RunIfLazy<G>{g});
    }
};
struct OrElseOp {
    template <class R, class G>
    static constexpr auto apply(R&& r, G& g) {
        return std::forward<R>(r).or_else(RunIfLazy<G>{g});
    }
};
struct InspectOp {
    template <class R, class G>
    static constexpr auto apply(R&& r, G& g) {
        return std::remove_cvref_t<R>(std::forward<R>(r).inspect(g));
    }
};
struct InspectErrOp {
    template <class R, class G>
    static constexpr auto apply(R&& r, G& g) {
        return std::remove_cvref_t<R>(std::forward<R>(r).inspect_err(g));
    }
};

/** @brief Whether a memoised value of type `R` is kept: an `Ok` or a `Some`, or any value of another type. */
template <class R>
[[nodiscard]] constexpr bool memo_keeps([[maybe_unused]] const R& r) noexcept {
    if constexpr (result_type<R>) {
        return r.is_ok();
    } else if constexpr (option_type<R>) {
        return r.is_some();
    } else {
        return true;
    }
}

/**
 * @brief What `Memo::get` returns for a value of type `R`: a reference to the kept value
 * (`Result<const T&, E>`, `Option<const T&>`, or `const R&`), with an error by value.
 */
template <class R, bool KeepErrors>
struct memo_view {
    using type = const R&;
};
template <class T, class E>
struct memo_view<Result<T, E>, false> {
    using type = Result<as_ref_t<T>, E>;
};
template <class T>
struct memo_view<Option<T>, false> {
    using type = Option<const std::remove_reference_t<T>&>;
};

} // namespace detail

/**
 * @brief How `Lazy::retry` retries.
 *
 * @code
 * fetch.retry({.attempts = 5, .when = is_spurious, .backoff = result::exponential(100ms)});
 * @endcode
 *
 * @tparam E the error type of the step's `Result`.
 */
template <class E>
struct RetryPolicy {
    /** @brief How many times the step runs at most, the first run included; 0 counts as 1. */
    unsigned attempts = 3;
    /** @brief Whether an error is worth retrying; empty retries every error. */
    std::function<bool(const E&)> when{};
    /**
     * @brief Called before each retry, with its number (1 for the first retry): waits, or not.
     * Empty means no wait. See `exponential` and `fixed`.
     */
    std::function<void(unsigned retry)> backoff{};
    /** @brief Called before each retry, with the error and how many runs are left, this one included. */
    std::function<void(const E& error, unsigned left)> on_retry{};
};

/**
 * @brief A backoff for `RetryPolicy` that sleeps `base`, then twice as long before each later
 * retry, up to `max`.
 *
 * @param base the first wait.
 * @param max the longest wait; no limit by default.
 * @return a function for `RetryPolicy::backoff`.
 */
template <class Rep, class Period>
[[nodiscard]] auto exponential(std::chrono::duration<Rep, Period> base,
                               std::chrono::duration<Rep, Period> max = std::chrono::duration<Rep, Period>::max()) {
    return [base, max](unsigned retry) {
        auto wait = base < max ? base : max;
        for (unsigned i = 1; i < retry && wait < max; ++i) {
            wait = wait > max / 2 ? max : wait * 2;
        }
        std::this_thread::sleep_for(wait);
    };
}

/**
 * @brief A backoff for `RetryPolicy` that sleeps `wait` before every retry.
 *
 * @param wait how long.
 * @return a function for `RetryPolicy::backoff`.
 */
template <class Rep, class Period>
[[nodiscard]] auto fixed(std::chrono::duration<Rep, Period> wait) {
    return [wait](unsigned) { std::this_thread::sleep_for(wait); };
}

/**
 * @brief The cache `Lazy::memoize` and its siblings return: `get()` runs the step the first time
 * and keeps what it returns.
 *
 * Without `KeepErrors`, only an `Ok` (or a `Some`, or any value that is neither a `Result` nor an
 * `Option`) is kept. An `Err` is returned to the caller and forgotten, so the next `get()` runs
 * the step again: a failed load is usually transient (a missing file, the network), and keeping
 * it would make the program keep failing after the cause is gone.
 *
 * With `Sync`, `get()` can be called from several threads: one runs the step while the others
 * wait, and once a value is kept, `get()` costs one atomic load.
 *
 * A `Memo` can't be copied. Without `Sync` it can be moved; with `Sync` (it holds a mutex) it
 * can't, but `static auto m = lazy(f).memoize_sync();` still works.
 *
 * @tparam F the step.
 * @tparam Sync whether `get()` takes a lock.
 * @tparam KeepErrors whether an `Err` (or a `None`) is kept too.
 */
template <class F, bool Sync, bool KeepErrors>
class Memo {
    using R = std::remove_cvref_t<std::invoke_result_t<F&>>;
    static_assert(!std::is_void_v<R>, "memoize: the step must return a value");

public:
    /**
     * @brief What `get()` returns: `Result<const T&, E>` for a step returning `Result<T, E>`,
     * `Option<const T&>` for one returning `Option<T>` (both refer to the kept value, and hold an
     * error by value), and `const R&` for any other type or with `KeepErrors`.
     */
    using view_type = typename detail::memo_view<R, KeepErrors>::type;

    /** @brief A cache for `f`, empty. */
    explicit Memo(F f) noexcept(std::is_nothrow_move_constructible_v<F>) : f_(std::move(f)) {}

    Memo(const Memo&) = delete;
    Memo& operator=(const Memo&) = delete;
    Memo(Memo&& other) noexcept(std::is_nothrow_move_constructible_v<F> && std::is_nothrow_move_constructible_v<R>)
        requires(!Sync)
        : f_(std::move(other.f_)), slot_(std::move(other.slot_)) {}
    Memo& operator=(Memo&&) = delete;
    ~Memo() = default;

    /**
     * @brief The kept value, running the step first if there is none.
     *
     * @return see `view_type`. The reference stays valid until `reset()` or the `Memo`'s end.
     */
    [[nodiscard]] view_type get() {
        if constexpr (Sync) {
            if (ready_.load(std::memory_order_acquire)) [[likely]] {
                return view(*slot_);
            }
            const std::lock_guard<std::mutex> lock(mutex_);
            return fill();
        } else {
            return fill();
        }
    }

    /** @brief Whether a value is kept, so `get()` won't run the step. */
    [[nodiscard]] bool has_value() const noexcept {
        if constexpr (Sync) {
            return ready_.load(std::memory_order_acquire);
        } else {
            return slot_.has_value();
        }
    }

    /**
     * @brief Forgets the kept value, so the next `get()` runs the step again. References from
     * earlier `get()` calls dangle afterwards.
     */
    void reset() noexcept {
        if constexpr (Sync) {
            const std::lock_guard<std::mutex> lock(mutex_);
            ready_.store(false, std::memory_order_relaxed);
            slot_.reset();
        } else {
            slot_.reset();
        }
    }

private:
    view_type fill() {
        if (slot_) {
            return view(*slot_);
        }
        R r = std::invoke(f_);
        if (KeepErrors || detail::memo_keeps(r)) {
            slot_.emplace(std::move(r));
            if constexpr (Sync) {
                ready_.store(true, std::memory_order_release);
            }
            return view(*slot_);
        }
        if constexpr (std::is_same_v<view_type, const R&>) {
            // Not reached: only Results and Options are ever forgotten, and their views are by value.
            detail::unreachable();
        } else if constexpr (detail::result_type<R>) {
            return view_type(in_place_err, std::move(r).unwrap_err_unchecked());
        } else {
            return view_type();
        }
    }

    static view_type view([[maybe_unused]] const R& r) noexcept {
        if constexpr (std::is_same_v<view_type, const R&>) {
            return r;
        } else if constexpr (detail::result_type<R>) {
            if constexpr (std::is_void_v<typename R::value_type>) {
                return view_type(in_place_ok);
            } else {
                return view_type(in_place_ok, r.unwrap_unchecked());
            }
        } else {
            return view_type(std::in_place, r.unwrap_unchecked());
        }
    }

    struct NoLock {};

    F f_;
    std::optional<R> slot_;
    RESULT_DETAIL_NO_UNIQUE_ADDRESS std::conditional_t<Sync, std::mutex, NoLock> mutex_;
    RESULT_DETAIL_NO_UNIQUE_ADDRESS std::conditional_t<Sync, std::atomic<bool>, NoLock> ready_{};
};

/**
 * @brief A step that runs when asked: a callable taking no arguments, with `Result`'s combinators,
 * retries and memoisation.
 *
 * Make one with `result::lazy(f)`. Its type holds the callable's type, so there is no
 * `std::function` and the calls are inlined; `AnyLazy` erases the type. The combinators return a
 * new `Lazy` and run nothing: `lazy(f).map(g).run()` is `f().map(g)`. A `Lazy` is copyable when
 * the callable is, and is itself a callable, so it can be handed to a thread pool.
 *
 * @tparam F the callable; `run()` returns what it returns (usually a `Result` or an `Option`,
 * but any type works).
 */
template <class F>
class Lazy {
    static_assert(std::is_object_v<F> && !std::is_const_v<F> && !std::is_volatile_v<F>,
                  "Lazy holds a callable object by value");

    template <class>
    friend class Lazy;

public:
    /** @brief What `run()` returns. */
    using result_type = std::invoke_result_t<F&>;

    /** @brief A step that calls `f`. */
    constexpr explicit Lazy(F f) noexcept(std::is_nothrow_move_constructible_v<F>) : f_(std::move(f)) {}

    /** @brief Runs the step, every time it is called. */
    ///@{
    constexpr decltype(auto) run() & { return std::invoke(f_); }
    constexpr decltype(auto) run() const& { return std::invoke(f_); }
    constexpr decltype(auto) run() && { return std::invoke(std::move(f_)); }
    ///@}

    /** @brief Runs the step: a `Lazy` is a callable. */
    ///@{
    constexpr decltype(auto) operator()() & { return std::invoke(f_); }
    constexpr decltype(auto) operator()() const& { return std::invoke(f_); }
    constexpr decltype(auto) operator()() && { return std::invoke(std::move(f_)); }
    ///@}

    /** @brief A step that runs this one, then `map(g)` on its result. */
    ///@{
    template <class G>
    [[nodiscard]] constexpr auto map(G&& g) const& {
        return compose<detail::MapOp>(f_, std::forward<G>(g));
    }
    template <class G>
    [[nodiscard]] constexpr auto map(G&& g) && {
        return compose<detail::MapOp>(std::move(f_), std::forward<G>(g));
    }
    ///@}

    /** @brief A step that runs this one, then `map_err(g)` on its result. */
    ///@{
    template <class G>
    [[nodiscard]] constexpr auto map_err(G&& g) const& {
        return compose<detail::MapErrOp>(f_, std::forward<G>(g));
    }
    template <class G>
    [[nodiscard]] constexpr auto map_err(G&& g) && {
        return compose<detail::MapErrOp>(std::move(f_), std::forward<G>(g));
    }
    ///@}

    /**
     * @brief A step that runs this one, then `and_then(g)` on its result. `g` may return a
     * `Result` or a `Lazy`, which then runs too.
     */
    ///@{
    template <class G>
    [[nodiscard]] constexpr auto and_then(G&& g) const& {
        return compose<detail::AndThenOp>(f_, std::forward<G>(g));
    }
    template <class G>
    [[nodiscard]] constexpr auto and_then(G&& g) && {
        return compose<detail::AndThenOp>(std::move(f_), std::forward<G>(g));
    }
    ///@}

    /** @brief A step that runs this one, then `or_else(g)` on its result; `g` may return a `Lazy`. */
    ///@{
    template <class G>
    [[nodiscard]] constexpr auto or_else(G&& g) const& {
        return compose<detail::OrElseOp>(f_, std::forward<G>(g));
    }
    template <class G>
    [[nodiscard]] constexpr auto or_else(G&& g) && {
        return compose<detail::OrElseOp>(std::move(f_), std::forward<G>(g));
    }
    ///@}

    /** @brief A step that runs this one, then `inspect(g)` on its result. */
    ///@{
    template <class G>
    [[nodiscard]] constexpr auto inspect(G&& g) const& {
        return compose<detail::InspectOp>(f_, std::forward<G>(g));
    }
    template <class G>
    [[nodiscard]] constexpr auto inspect(G&& g) && {
        return compose<detail::InspectOp>(std::move(f_), std::forward<G>(g));
    }
    ///@}

    /** @brief A step that runs this one, then `inspect_err(g)` on its result. */
    ///@{
    template <class G>
    [[nodiscard]] constexpr auto inspect_err(G&& g) const& {
        return compose<detail::InspectErrOp>(f_, std::forward<G>(g));
    }
    template <class G>
    [[nodiscard]] constexpr auto inspect_err(G&& g) && {
        return compose<detail::InspectErrOp>(std::move(f_), std::forward<G>(g));
    }
    ///@}

    /**
     * @brief Runs the step, and runs it again while it fails with an error worth retrying, up to
     * `policy.attempts` runs in all.
     *
     * Before each retry it calls `policy.on_retry(error, runs left)`, then `policy.backoff(retry
     * number)`, which may sleep. The library never sleeps on its own.
     *
     * @code
     * auto body = fetch.retry({.attempts = 3, .when = is_spurious, .backoff = result::exponential(250ms)});
     * @endcode
     *
     * @param policy how to retry; by default up to 3 runs, on every error, without waiting.
     * @return the result of the last run.
     */
    ///@{
    template <class R = std::remove_cvref_t<result_type>>
        requires detail::result_type<R>
    [[nodiscard]] R retry(RetryPolicy<std::remove_cvref_t<typename R::error_type>> policy = {}) & {
        return retry_impl<R>(f_, policy);
    }
    template <class R = std::remove_cvref_t<result_type>>
        requires detail::result_type<R>
    [[nodiscard]] R retry(RetryPolicy<std::remove_cvref_t<typename R::error_type>> policy = {}) const& {
        return retry_impl<R>(f_, policy);
    }
    ///@}

    /**
     * @brief A cache for this step that keeps the first `Ok` (or `Some`) and runs the step again
     * after an `Err` (see `Memo`). For one thread at a time; see `memoize_sync`.
     */
    ///@{
    [[nodiscard]] Memo<F, false, false> memoize() const& { return Memo<F, false, false>(f_); }
    [[nodiscard]] Memo<F, false, false> memoize() && { return Memo<F, false, false>(std::move(f_)); }
    ///@}

    /** @brief Like `memoize`, for several threads: one of them runs the step while the others wait. */
    ///@{
    [[nodiscard]] Memo<F, true, false> memoize_sync() const& { return Memo<F, true, false>(f_); }
    [[nodiscard]] Memo<F, true, false> memoize_sync() && { return Memo<F, true, false>(std::move(f_)); }
    ///@}

    /**
     * @brief A cache that keeps the first result, `Err` included: for a check whose failure is
     * final, where running it again would be wrong. `get()` returns `const R&`.
     */
    ///@{
    [[nodiscard]] Memo<F, false, true> memoize_errors() const& { return Memo<F, false, true>(f_); }
    [[nodiscard]] Memo<F, false, true> memoize_errors() && { return Memo<F, false, true>(std::move(f_)); }
    ///@}

    /** @brief Like `memoize_errors`, for several threads. */
    ///@{
    [[nodiscard]] Memo<F, true, true> memoize_errors_sync() const& { return Memo<F, true, true>(f_); }
    [[nodiscard]] Memo<F, true, true> memoize_errors_sync() && { return Memo<F, true, true>(std::move(f_)); }
    ///@}

private:
    template <class Op, class Self, class G>
    static constexpr auto compose(Self&& f, G&& g) {
        using S = detail::Step<F, std::decay_t<G>, Op>;
        return Lazy<S>(S{std::forward<Self>(f), std::forward<G>(g)});
    }

    template <class R, class Fn, class E>
    static R retry_impl(Fn& f, const RetryPolicy<E>& policy) {
        const unsigned attempts = policy.attempts == 0 ? 1U : policy.attempts;
        R r = std::invoke(f);
        for (unsigned attempt = 1; attempt < attempts && r.is_err(); ++attempt) {
            const auto& error = std::as_const(r).unwrap_err_unchecked();
            if (policy.when && !policy.when(error)) {
                break;
            }
            if (policy.on_retry) {
                policy.on_retry(error, attempts - attempt);
            }
            if (policy.backoff) {
                policy.backoff(attempt);
            }
            r = std::invoke(f);
        }
        return r;
    }

    F f_;
};

/**
 * @brief Makes a `Lazy` step from a callable that takes no arguments; nothing runs yet.
 *
 * @code
 * auto load = result::lazy([&] { return read_file(path); }).and_then(parse);
 * @endcode
 *
 * @param f the callable, copied or moved in. A `Lazy` is returned as it is; an `AnyLazy` is
 * wrapped, which gives it the combinators.
 * @return the step.
 */
template <class F>
    requires std::is_invocable_v<std::decay_t<F>&>
[[nodiscard]] constexpr auto lazy(F&& f) noexcept(std::is_nothrow_constructible_v<std::decay_t<F>, F&&>) {
    if constexpr (detail::is_lazy_class_v<std::decay_t<F>>) {
        return std::decay_t<F>(std::forward<F>(f));
    } else {
        return Lazy<std::decay_t<F>>(std::forward<F>(f));
    }
}

/**
 * @brief A step that returns `R`, with its callable's type erased: for a container of steps, or
 * an interface that can't be a template.
 *
 * Callables up to three pointers in size that move without throwing are stored inline; larger ones
 * on the heap. Move-only callables work; an `AnyLazy` can be moved but not copied. Wrap it in
 * `result::lazy(std::move(any))` to compose it.
 *
 * @code
 * std::vector<result::AnyLazy<Result<Port, Error>>> sources{result::lazy(from_env), result::lazy(from_file)};
 * @endcode
 *
 * @tparam R what the step returns.
 */
template <class R>
class AnyLazy {
public:
    /** @brief What `run()` returns. */
    using result_type = R;

    /** @brief A step that calls `f` (or runs it, for a `Lazy`). */
    template <class F>
        requires(!std::is_same_v<std::remove_cvref_t<F>, AnyLazy> && std::is_invocable_r_v<R, std::decay_t<F>&>)
    AnyLazy(F&& f) { // NOLINT(google-explicit-constructor)
        using D = std::decay_t<F>;
        if constexpr (fits<D>) {
            ::new (static_cast<void*>(buffer_)) D(std::forward<F>(f));
            vtable_ = vtable_for<Inline<D>>();
        } else {
            ::new (static_cast<void*>(buffer_)) D*(new D(std::forward<F>(f)));
            vtable_ = vtable_for<Heap<D>>();
        }
    }

    /** @brief Takes over `other`'s step; `other` is left empty. */
    AnyLazy(AnyLazy&& other) noexcept : vtable_(std::exchange(other.vtable_, nullptr)) {
        if (vtable_ != nullptr) {
            vtable_->move(other.buffer_, buffer_);
        }
    }

    /** @brief Replaces the step with `other`'s; `other` is left empty. */
    AnyLazy& operator=(AnyLazy&& other) noexcept {
        if (this != &other) {
            destroy();
            vtable_ = std::exchange(other.vtable_, nullptr);
            if (vtable_ != nullptr) {
                vtable_->move(other.buffer_, buffer_);
            }
        }
        return *this;
    }

    AnyLazy(const AnyLazy&) = delete;
    AnyLazy& operator=(const AnyLazy&) = delete;
    ~AnyLazy() { destroy(); }

    /** @brief Runs the step. Panics on a moved-from `AnyLazy`. */
    R run() {
        if (vtable_ == nullptr) [[unlikely]] {
            panic("called `AnyLazy::run()` on a moved-from AnyLazy");
        }
        return vtable_->call(buffer_);
    }

    /** @brief Runs the step: an `AnyLazy` is a callable. */
    R operator()() { return run(); }

    /** @brief Whether it holds a step (it doesn't after being moved from). */
    [[nodiscard]] explicit operator bool() const noexcept { return vtable_ != nullptr; }

private:
    static constexpr std::size_t buffer_size = 3 * sizeof(void*);

    template <class D>
    static constexpr bool fits = sizeof(D) <= buffer_size && alignof(D) <= alignof(std::max_align_t) &&
                                 std::is_nothrow_move_constructible_v<D>;

    struct VTable {
        R (*call)(void*);
        void (*move)(void* from, void* to) noexcept;
        void (*destroy)(void*) noexcept;
    };

    // The operations on a callable stored in the buffer. Named functions and a function-local table,
    // rather than a variable template holding lambdas: MSVC zero-initializes that one (C4268).
    template <class D>
    struct Inline {
        static D* get(void* p) noexcept { return std::launder(static_cast<D*>(p)); }
        static R call(void* p) { return std::invoke(*get(p)); }
        static void move(void* from, void* to) noexcept {
            D* src = get(from);
            ::new (to) D(std::move(*src));
            destroy(src);
        }
        // std::destroy_at rather than `p->~D()`, which MSVC rejects (C2300) when D is a captureless lambda.
        static void destroy(void* p) noexcept { std::destroy_at(get(p)); }
    };

    // The same on a callable on the heap, whose pointer is in the buffer.
    template <class D>
    struct Heap {
        static D* get(void* p) noexcept { return *std::launder(static_cast<D**>(p)); }
        static R call(void* p) { return std::invoke(*get(p)); }
        static void move(void* from, void* to) noexcept { ::new (to) D*(get(from)); }
        static void destroy(void* p) noexcept { delete get(p); }
    };

    template <class Ops>
    static const VTable* vtable_for() noexcept {
        static constexpr VTable table{&Ops::call, &Ops::move, &Ops::destroy};
        return &table;
    }

    void destroy() noexcept {
        if (vtable_ != nullptr) {
            vtable_->destroy(buffer_);
            vtable_ = nullptr;
        }
    }

    alignas(std::max_align_t) unsigned char buffer_[buffer_size];
    const VTable* vtable_ = nullptr;
};

/**
 * @brief Runs fallback steps in turn until one succeeds: the first `Ok`, or every error when all
 * fail. The same as `first_ok(range)`, for a fixed list of steps.
 *
 * @code
 * auto port = result::first_ok(result::lazy(from_env), result::lazy(from_file), result::lazy(default_port));
 * // Result<int, std::vector<Error>>
 * @endcode
 *
 * @tparam Errors the container for the errors; `std::vector` of the error type by default.
 * @param steps `Lazy` or `AnyLazy` steps that all return the same `Result<T, E>` (or the same
 * `Option<T>`, then the result is the first `Some`, or `None`).
 * @return the first `Ok`, or `Err` with every error in order.
 */
template <class Errors = void, class... L>
    requires(sizeof...(L) > 0 && (detail::lazy_type<L> && ...))
[[nodiscard]] auto first_ok(L&&... steps) {
    using First = std::remove_cvref_t<typename std::remove_cvref_t<std::tuple_element_t<0, std::tuple<L...>>>::result_type>;
    static_assert((std::is_same_v<First, std::remove_cvref_t<typename std::remove_cvref_t<L>::result_type>> && ...),
                  "first_ok: every step must return the same type");
    static_assert(detail::result_type<First> || detail::option_type<First>,
                  "first_ok: the steps must return a Result or an Option");
    if constexpr (detail::option_type<First>) {
        First out;
        static_cast<void>(((out = std::forward<L>(steps).run()).is_some() || ...));
        return out;
    } else {
        using T = typename First::value_type;
        using E = std::remove_cvref_t<typename First::error_type>;
        using Errs = std::conditional_t<std::is_void_v<Errors>, std::vector<E>, Errors>;
        using R = Result<T, Errs>;
        Errs errors;
        std::optional<R> found;
        auto attempt = [&](auto&& step) {
            First r = std::forward<decltype(step)>(step).run();
            if (r.is_ok()) {
                if constexpr (std::is_void_v<T>) {
                    found.emplace(in_place_ok);
                } else {
                    found.emplace(in_place_ok, std::move(r).unwrap_unchecked());
                }
                return true;
            }
            detail::append(errors, std::move(r).unwrap_err_unchecked());
            return false;
        };
        if ((attempt(std::forward<L>(steps)) || ...)) {
            return std::move(*found);
        }
        return R(in_place_err, std::move(errors));
    }
}

} // namespace result

#if defined(_MSC_VER) && !defined(__clang__)
#pragma warning(pop)
#endif
