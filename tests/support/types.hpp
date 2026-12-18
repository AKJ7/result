/**
 * @file types.hpp
 * @brief Payload types for the tests: counting, move-only, throwing and non-default-constructible.
 */
#pragma once

#include <stdexcept>
#include <string>
#include <utility>

#include <result/result.hpp>

namespace test {

using result::Err;
using result::Ok;
using result::Result;

/** @brief How often `Counted` objects sharing these counters were copied, moved and destroyed. */
struct Counts {
    int copies = 0;
    int moves = 0;
    int live = 0;
};

/** @brief A value that records its copies, moves and lifetime in a `Counts`. */
class Counted {
public:
    Counted(Counts& counts, int value) : counts_(&counts), value_(value) { ++counts_->live; }
    Counted(const Counted& other) : counts_(other.counts_), value_(other.value_) {
        ++counts_->copies;
        ++counts_->live;
    }
    Counted(Counted&& other) noexcept : counts_(other.counts_), value_(other.value_) {
        ++counts_->moves;
        ++counts_->live;
    }
    Counted& operator=(const Counted& other) {
        counts_ = other.counts_;
        value_ = other.value_;
        ++counts_->copies;
        return *this;
    }
    Counted& operator=(Counted&& other) noexcept {
        counts_ = other.counts_;
        value_ = other.value_;
        ++counts_->moves;
        return *this;
    }
    ~Counted() { --counts_->live; }

    [[nodiscard]] int value() const { return value_; }
    friend bool operator==(const Counted& a, const Counted& b) { return a.value_ == b.value_; }

private:
    Counts* counts_;
    int value_;
};

/** @brief A value that can be moved but not copied. */
class MoveOnly {
public:
    explicit MoveOnly(int value) : value_(value) {}
    MoveOnly(const MoveOnly&) = delete;
    MoveOnly& operator=(const MoveOnly&) = delete;
    MoveOnly(MoveOnly&&) noexcept = default;
    MoveOnly& operator=(MoveOnly&&) noexcept = default;
    ~MoveOnly() = default;

    [[nodiscard]] int value() const { return value_; }
    friend bool operator==(const MoveOnly& a, const MoveOnly& b) { return a.value_ == b.value_; }

private:
    int value_;
};

/** @brief A value whose copy constructor throws when `fail` is set, and whose move may throw. */
class Throwing {
public:
    explicit Throwing(int value) : value_(value) {}
    Throwing(const Throwing& other) : value_(other.value_) {
        if (fail) {
            throw std::runtime_error("copy failed");
        }
    }
    Throwing(Throwing&& other) noexcept(false) : value_(other.value_) {
        if (fail) {
            throw std::runtime_error("move failed");
        }
    }
    Throwing& operator=(const Throwing&) = default;
    Throwing& operator=(Throwing&&) = default;
    ~Throwing() = default;

    [[nodiscard]] int value() const { return value_; }

    static inline bool fail = false;

private:
    int value_;
};

/** @brief A value with no default constructor. */
struct NoDefault {
    explicit NoDefault(int v) : value(v) {}
    int value;
    friend bool operator==(const NoDefault&, const NoDefault&) = default;
};

/** @brief An error type of its own, convertible from `int` codes only through `error_from`. */
struct AppError {
    std::string what;
    friend bool operator==(const AppError&, const AppError&) = default;
};

/** @brief An error type that builds implicitly from a `std::string`. */
struct WrappedError {
    WrappedError(std::string m) : message(std::move(m)) {} // NOLINT(google-explicit-constructor)
    std::string message;
    friend bool operator==(const WrappedError&, const WrappedError&) = default;
};

} // namespace test

/** @brief Lets `int` error codes become `AppError`s, like Rust's `impl From<i32> for AppError`. */
template <>
struct result::error_from<test::AppError, int> {
    static test::AppError convert(int code) { return test::AppError{"code " + std::to_string(code)}; }
};
