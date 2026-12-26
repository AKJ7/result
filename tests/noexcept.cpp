// noexcept: members that only copy, move or compare payloads are noexcept exactly when those
// operations are; members that can panic never are.

#include <gtest/gtest.h>

#include <compare>
#include <optional>
#if defined(__cpp_lib_expected)
#include <expected>
#endif
#include <string>
#include <utility>

#include <result/error.hpp>
#include <result/option.hpp>
#include <result/result.hpp>

using result::Err;
using result::ErrTag;
using result::Ok;
using result::OkTag;
using result::Option;
using result::Result;

// A named namespace: an anonymous one makes Clang warn about the operators used only in noexcept(...).
namespace noexcept_test {

/** @brief A payload whose copies may throw and whose moves don't, like most owning types. */
struct CopyThrows {
    CopyThrows() = default;
    CopyThrows(const CopyThrows&) noexcept(false) {}
    CopyThrows(CopyThrows&&) noexcept = default;
    CopyThrows& operator=(const CopyThrows&) noexcept(false) { return *this; }
    CopyThrows& operator=(CopyThrows&&) noexcept = default;
    friend bool operator==(const CopyThrows&, const CopyThrows&) noexcept; // only in noexcept(...)
};

/** @brief A payload whose comparisons may throw. */
struct CompareThrows {
    // Declared only: the tests use them in noexcept(...), never call them.
    friend bool operator==(const CompareThrows&, const CompareThrows&) noexcept(false);
    friend std::strong_ordering operator<=>(const CompareThrows&, const CompareThrows&) noexcept(false);
};

/** @brief An error that only `error_from` builds from a `short`, without throwing. */
struct Code {
    Code(int v, bool) noexcept : value(v) {}
    int value;
};
/** @brief An error that only `error_from` builds from a `short`, which may throw. */
struct LooseCode {
    LooseCode(int v, bool) noexcept : value(v) {}
    int value;
};

} // namespace noexcept_test

using noexcept_test::Code;
using noexcept_test::CompareThrows;
using noexcept_test::CopyThrows;
using noexcept_test::LooseCode;

template <>
struct result::error_from<Code, short> {
    static Code convert(short s) noexcept { return Code(s, true); }
};
template <>
struct result::error_from<LooseCode, short> {
    static LooseCode convert(short s) { return LooseCode(s, true); }
};

namespace {

using RI = Result<int, int>;
using RC = Result<CopyThrows, int>;
using RE = Result<int, CopyThrows>;

// --- construction -------------------------------------------------------------------------------

static_assert(std::is_nothrow_constructible_v<RI, ErrTag<int>&&>);
static_assert(std::is_nothrow_constructible_v<RI, const ErrTag<int>&>);
static_assert(std::is_nothrow_constructible_v<RE, ErrTag<CopyThrows>&&>);
static_assert(!std::is_nothrow_constructible_v<RE, const ErrTag<CopyThrows>&>);
static_assert(std::is_nothrow_constructible_v<Result<int, Code>, ErrTag<short>&&>);       // error_from, noexcept
static_assert(!std::is_nothrow_constructible_v<Result<int, LooseCode>, ErrTag<short>&&>); // error_from, may throw
static_assert(std::is_nothrow_constructible_v<Result<long, long>, const Result<int, int>&>);
static_assert(std::is_nothrow_constructible_v<Result<CopyThrows, int>, Result<CopyThrows, short>&&>);
static_assert(!std::is_nothrow_constructible_v<Result<CopyThrows, int>, const Result<CopyThrows, short>&>);
static_assert(noexcept(std::declval<const RI&>().clone()));
static_assert(!noexcept(std::declval<const RC&>().clone()));

// --- extracting ---------------------------------------------------------------------------------

static_assert(noexcept(std::declval<const RI&>().unwrap_or(0)));
static_assert(noexcept(std::declval<RC&&>().unwrap_or(CopyThrows())));
static_assert(!noexcept(std::declval<const RC&>().unwrap_or(CopyThrows())));
static_assert(noexcept(std::declval<const RI&>().unwrap_or_default()));
static_assert(noexcept(std::declval<RC&&>().unwrap_or_default()));
static_assert(!noexcept(std::declval<const RC&>().unwrap_or_default()));
static_assert(noexcept(std::declval<Result<CopyThrows, result::Infallible>&&>().into_ok()));
static_assert(!noexcept(std::declval<const Result<CopyThrows, result::Infallible>&&>().into_ok()));
// ok() and err() are as noexcept as building the std::optional in place: libstdc++ marks that
// constructor noexcept when the value's is, libc++ doesn't (the standard doesn't say).
template <class T, class Arg>
constexpr bool optional_nothrow = std::is_nothrow_constructible_v<std::optional<T>, std::in_place_t, Arg>;
static_assert(noexcept(std::declval<const RI&>().ok()) == optional_nothrow<int, const int&>);
static_assert(noexcept(std::declval<const RI&>().err()) == optional_nothrow<int, const int&>);
static_assert(noexcept(std::declval<RC&&>().ok()) == optional_nothrow<CopyThrows, CopyThrows&&>);
static_assert(!noexcept(std::declval<const RC&>().ok()));
static_assert(noexcept(std::declval<RE&&>().err()) == optional_nothrow<CopyThrows, CopyThrows&&>);
static_assert(!noexcept(std::declval<const RE&>().err()));
static_assert(noexcept(std::declval<const RI&>().into_iter()) && !noexcept(std::declval<const RC&>().into_iter()));

// Members that can panic (or check in debug builds) are never noexcept: a panic throws.
static_assert(!noexcept(std::declval<const RI&>().unwrap()));
static_assert(!noexcept(std::declval<const RI&>().expect("")));
static_assert(!noexcept(std::declval<const RI&>().unwrap_err()));
static_assert(!noexcept(std::declval<const RI&>().unwrap_unchecked()));
static_assert(!noexcept(*std::declval<const RI&>()));

// --- combining and converting -------------------------------------------------------------------

static_assert(noexcept(std::declval<const RI&>().and_(std::declval<Result<long, int>>())));
static_assert(!noexcept(std::declval<const RE&>().and_(std::declval<Result<long, CopyThrows>>())));
static_assert(noexcept(std::declval<const RI&>().or_(std::declval<Result<int, long>>())));
static_assert(!noexcept(std::declval<const RC&>().or_(std::declval<Result<CopyThrows, long>>())));
static_assert(noexcept(std::declval<const Result<RI, int>&>().flatten()));
static_assert(noexcept(std::declval<Result<RC, int>&&>().flatten()));
static_assert(!noexcept(std::declval<const Result<RC, int>&>().flatten()));
static_assert(noexcept(std::declval<const Result<int&, int>&>().cloned()));
static_assert(!noexcept(std::declval<const Result<CopyThrows&, int>&>().cloned()));
#if defined(__cpp_lib_expected)
static_assert(noexcept(std::declval<const RI&>().to_expected()));
static_assert(noexcept(std::declval<RC&&>().to_expected()) && !noexcept(std::declval<const RC&>().to_expected()));
#endif

// --- comparing ----------------------------------------------------------------------------------

static_assert(noexcept(std::declval<const RI&>() == std::declval<const RI&>()));
static_assert(noexcept(std::declval<const RI&>() == Ok(1)) && noexcept(std::declval<const RI&>() == Err(1)));
static_assert(noexcept(std::declval<const RI&>() <=> std::declval<const RI&>()));
static_assert(noexcept(std::declval<const RI&>().contains(1)) && noexcept(std::declval<const RI&>().contains_err(1)));
static_assert(noexcept(std::declval<const Result<void, int>&>() == std::declval<const Result<void, int>&>()));
using RT = Result<CompareThrows, int>;
static_assert(!noexcept(std::declval<const RT&>() == std::declval<const RT&>()));
static_assert(!noexcept(std::declval<const RT&>() <=> std::declval<const RT&>()));
static_assert(!noexcept(std::declval<const RT&>().contains(CompareThrows())));

// The std::expected spellings.
static_assert(noexcept(std::declval<RI&>().emplace(1)) && noexcept(std::declval<Result<void, int>&>().emplace()));
static_assert(noexcept(std::declval<const RI&>().error_or(0)));
static_assert(noexcept(std::declval<RE&&>().error_or(CopyThrows())) && !noexcept(std::declval<const RE&>().error_or(CopyThrows())));
static_assert(std::is_nothrow_constructible_v<RI, std::in_place_t, int>);
static_assert(!std::is_nothrow_constructible_v<RC, std::in_place_t, const CopyThrows&>);
#if defined(__cpp_lib_expected)
static_assert(std::is_nothrow_constructible_v<RI, std::unexpected<int>&&>);
static_assert(std::is_nothrow_constructible_v<RE, std::unexpected<CopyThrows>&&>);
static_assert(!std::is_nothrow_constructible_v<RE, const std::unexpected<CopyThrows>&>);
static_assert(std::is_nothrow_constructible_v<RI, std::unexpect_t, int>);
static_assert(noexcept(std::declval<const RI&>() == std::unexpected(1)));
#endif

// A reference payload is only pointed to, never copied.
static_assert(noexcept(std::declval<const Result<CopyThrows&, int>&>().into_iter()));

// --- Option -------------------------------------------------------------------------------------

using OI = Option<int>;
using OC = Option<CopyThrows>;

static_assert(std::is_nothrow_constructible_v<Option<long>, const OI&>);
static_assert(std::is_nothrow_constructible_v<OC, Option<CopyThrows>&&>);
static_assert(std::is_nothrow_constructible_v<Option<long>, const std::optional<int>&>);
static_assert(!std::is_nothrow_constructible_v<OC, const std::optional<CopyThrows>&>);
static_assert(std::is_nothrow_assignable_v<OI&, const OI&> && !std::is_nothrow_assignable_v<OC&, const OC&>);
static_assert(std::is_nothrow_assignable_v<OI&, int> && std::is_nothrow_assignable_v<OC&, CopyThrows&&>);
static_assert(!std::is_nothrow_assignable_v<OC&, const CopyThrows&>);
static_assert(noexcept(result::Some(1)) && noexcept(result::Some(CopyThrows())));
static_assert(!noexcept(result::Some(std::declval<const CopyThrows&>())));
static_assert(noexcept(std::declval<const OI&>().clone()) && !noexcept(std::declval<const OC&>().clone()));

static_assert(noexcept(std::declval<const OI&>().unwrap_or(0)) && noexcept(std::declval<const OI&>().value_or(0)));
static_assert(noexcept(std::declval<OC&&>().unwrap_or(CopyThrows())));
static_assert(!noexcept(std::declval<const OC&>().unwrap_or(CopyThrows())));
static_assert(!noexcept(std::declval<const OC&>().value_or(CopyThrows())));
static_assert(noexcept(std::declval<OC&&>().unwrap_or_default()) && !noexcept(std::declval<const OC&>().unwrap_or_default()));
static_assert(noexcept(std::declval<const OI&>().ok_or(1)) && !noexcept(std::declval<const OC&>().ok_or(1)));
static_assert(!noexcept(std::declval<const OI&>().ok_or(std::declval<const CopyThrows&>())));
static_assert(!noexcept(std::declval<const OI&>().unwrap()) && !noexcept(std::declval<const OI&>().expect("")));
static_assert(!noexcept(*std::declval<const OI&>()));

static_assert(noexcept(std::declval<const OI&>().and_(Option<long>())));
static_assert(noexcept(std::declval<const OI&>().or_(OI())) && !noexcept(std::declval<const OC&>().or_(OC())));
static_assert(noexcept(std::declval<OC&&>().or_(OC())) && noexcept(std::declval<OC&&>().xor_(OC())));
static_assert(!noexcept(std::declval<const OC&>().xor_(OC())));
static_assert(noexcept(std::declval<const OI&>().zip(Option<long>())) && !noexcept(std::declval<const OC&>().zip(OI())));
static_assert(noexcept(std::declval<const Option<int&>&>().cloned()));
static_assert(!noexcept(std::declval<const Option<CopyThrows&>&>().cloned()));
static_assert(noexcept(std::declval<Option<OC>&&>().flatten()) && !noexcept(std::declval<const Option<OC>&>().flatten()));

static_assert(noexcept(std::declval<OI&>().insert(1)) && noexcept(std::declval<OC&>().insert(CopyThrows())));
static_assert(!noexcept(std::declval<OC&>().insert(std::declval<const CopyThrows&>())));
static_assert(noexcept(std::declval<OI&>().get_or_insert(1)) && noexcept(std::declval<OI&>().get_or_insert_default()));
static_assert(noexcept(std::declval<OI&>().emplace(1)) && !noexcept(std::declval<OC&>().emplace(std::declval<const CopyThrows&>())));
static_assert(noexcept(std::declval<OC&>().take()) && noexcept(std::declval<OC&>().replace(CopyThrows())));

static_assert(noexcept(std::declval<const OI&>().into_iter()) && !noexcept(std::declval<const OC&>().into_iter()));
static_assert(noexcept(std::declval<const Option<CopyThrows&>&>().into_iter()));
static_assert(noexcept(static_cast<std::optional<long>>(std::declval<const OI&>())));
static_assert(!noexcept(static_cast<std::optional<CopyThrows>>(std::declval<const OC&>())));

static_assert(noexcept(std::declval<const OI&>() == std::declval<const OI&>()) && noexcept(std::declval<const OI&>() == 1));
static_assert(noexcept(std::declval<const OI&>() == std::optional<int>()));
static_assert(noexcept(std::declval<const OI&>() <=> std::declval<const OI&>()));
using OT = Option<CompareThrows>;
static_assert(!noexcept(std::declval<const OT&>() == std::declval<const OT&>()));
static_assert(!noexcept(std::declval<const OT&>() <=> std::declval<const OT&>()));

// --- ? and interop ------------------------------------------------------------------------------

using result::detail::try_continue;
using result::detail::try_residual;

static_assert(noexcept(try_continue(std::declval<RI&&>())) && noexcept(try_residual(std::declval<RI&&>())));
static_assert(noexcept(try_continue(std::declval<RC&&>())) && !noexcept(try_continue(std::declval<const RC&&>())));
static_assert(noexcept(try_residual(std::declval<RE&&>())) && !noexcept(try_residual(std::declval<const RE&&>())));
static_assert(noexcept(try_continue(std::declval<std::optional<int>&&>())));
static_assert(!noexcept(try_continue(std::declval<const std::optional<CopyThrows>&&>())));
static_assert(noexcept(try_continue(std::declval<OC&&>())) && !noexcept(try_continue(std::declval<const OC&&>())));
static_assert(noexcept(result::from_errno(0)) && noexcept(result::from_errno_void(0)));
static_assert(noexcept(result::ok_or(std::optional<int>(), 1)));
static_assert(!noexcept(result::ok_or(std::declval<const std::optional<CopyThrows>&>(), 1)));
#if defined(__cpp_lib_expected)
static_assert(noexcept(try_continue(std::declval<std::expected<int, int>&&>())));
static_assert(noexcept(result::from_expected(std::declval<std::expected<int, int>&&>())));
static_assert(noexcept(result::from_expected(std::declval<std::expected<void, int>&&>())));
static_assert(!noexcept(result::from_expected(std::declval<const std::expected<CopyThrows, int>&>())));
#endif

// Converting an error without a kind into one with a kind allocates, so it may throw.
enum class Kind : unsigned char { Io };
static_assert(!std::is_nothrow_constructible_v<result::BasicError<Kind>, result::BasicError<void>&&>);
static_assert(std::is_nothrow_move_constructible_v<result::Error>);

} // namespace

TEST(Noexcept, CheckedAtCompileTime) { SUCCEED(); }
