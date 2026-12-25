// Niche storage: Option<T&> is one pointer, and result::niche_traits makes Option<T> and
// Result<void, E> as small as T and E, like Rust's niche optimization.
//
//   cx run --example niche

#include <cstdio>
#include <optional>

#include <result/option.hpp>

using result::None;
using result::Option;
using result::Some;

/** @brief A file descriptor; -1 is never a real one. */
struct Fd {
    int value;
};

template <>
struct result::niche_traits<Fd> {
    static constexpr Fd invalid() noexcept { return Fd{-1}; }
    static constexpr bool is_invalid(const Fd& fd) noexcept { return fd.value == -1; }
};

/** @brief An error code whose zero value means "no error". */
enum class Status : unsigned char { ok = 0, not_found, denied };

template <>
struct result::niche_traits<Status> {
    static constexpr Status invalid() noexcept { return Status::ok; }
    static constexpr bool is_invalid(Status s) noexcept { return s == Status::ok; }
};

Option<Fd> open_file(bool exists) { return exists ? Some(Fd{3}) : Option<Fd>(None); }

result::Result<void, Status> check(bool allowed) {
    if (!allowed) {
        return result::Err(Status::denied);
    }
    return result::Ok();
}

int main() {
    std::printf("sizeof(Fd)                   = %zu\n", sizeof(Fd));
    std::printf("sizeof(Option<Fd>)           = %zu   (std::optional<Fd>: %zu)\n", sizeof(Option<Fd>),
                sizeof(std::optional<Fd>));
    std::printf("sizeof(Option<int&>)         = %zu   (a pointer)\n", sizeof(Option<int&>));
    std::printf("sizeof(Result<void, Status>) = %zu   (Status: %zu)\n", sizeof(result::Result<void, Status>),
                sizeof(Status));

    std::printf("open: %s, %s\n", open_file(true).has_value() ? "Some" : "None", open_file(false).has_value() ? "Some" : "None");
    std::printf("check: %s, %s\n", check(true).has_value() ? "Ok" : "Err", check(false).has_value() ? "Ok" : "Err");
}
