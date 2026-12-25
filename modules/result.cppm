// The result library as a C++20 module: `import result;`.
//
// Add this file to your own build as a module interface unit (with cx, copy or link it into your
// package's src/; it isn't in this package's src/, so code that only includes the headers never
// needs module support). Macros can't be exported, so include <result/macros.hpp> after the
// import for RESULT_TRY, RESULT_MAIN, RESULT_ENSURE and RESULT_BAIL:
//
//     import result;
//     #include <result/macros.hpp>
//
// Include <coroutine> (or import std) before the import to use co_await with Result and Option:
// the compiler looks for std::coroutine_traits where the coroutine is.
//
// Every translation unit must agree on RESULT_NO_EXCEPTIONS and RESULT_NO_FORMAT, as with the
// headers.

module;

#include <result/bracket.hpp>
#include <result/coro.hpp>
#include <result/diagnosed.hpp>
#include <result/lazy.hpp>
#include <result/option.hpp>
#include <result/result.hpp>
#if RESULT_HAS_FORMAT
#include <result/error.hpp>
#endif

export module result;

export namespace result {

// result.hpp and its parts
using result::BadResultAccess;
using result::catch_all;
using result::catching;
using result::collect;
using result::collect_all;
using result::collect_all_to;
using result::collect_to;
using result::deref_traits;
using result::Err;
using result::err_into;
using result::ErrorException;
using result::error_from;
using result::ErrTag;
using result::exit_code;
using result::ExitCode;
using result::first_ok;
using result::from_errc;
using result::from_errno;
using result::from_errno_void;
using result::get_panic_handler;
using result::in_place_err;
using result::in_place_ok;
using result::Infallible;
using result::InPlaceErr;
using result::InPlaceOk;
using result::IntoIter;
using result::Iter;
using result::IterMut;
using result::niche_traits;
using result::Ok;
using result::ok_or;
using result::ok_or_else;
using result::OkTag;
using result::panic;
using result::PanicHandler;
using result::PanicInfo;
using result::partition;
using result::product;
using result::RefIter;
using result::Result;
using result::set_panic_handler;
using result::sum;
using result::termination;
using result::transpose;
using result::try_call;
using result::try_map;
using result::try_traits;
using result::try_transform;
using result::try_transform_all;
using result::Unit;
using result::with_ec;
using result::zip;
using result::zip_all;
using result::zip_with;
#if defined(__cpp_lib_expected)
using result::from_expected;
#endif

// option.hpp
using result::None;
using result::Option;
using result::Some;
using result::then;
using result::then_some;

// bracket.hpp
using result::bracket;
using result::finally;
using result::Finally;
using result::get_release_error_handler;
using result::merge_errors;
using result::ReleaseErrorHandler;
using result::set_release_error_handler;

// lazy.hpp
using result::AnyLazy;
using result::exponential;
using result::fixed;
using result::Lazy;
using result::lazy;
using result::Memo;
using result::RetryPolicy;

// diagnosed.hpp
using result::Absorbed;
using result::collect_diagnosed;
using result::Diagnosed;
using result::warning;
using result::Warnings;

// error.hpp
#if RESULT_HAS_FORMAT
using result::BasicError;
using result::context;
using result::Error;
using result::fail;
using result::with_kind;
#endif

// operators, found by argument-dependent lookup
using result::operator==;
using result::operator<=>;
using result::operator<<;
using result::operator|;
using result::operator co_await;

} // namespace result

// What the macros of <result/macros.hpp> name.
export namespace result::detail {
using result::detail::run_main;
using result::detail::try_continue;
using result::detail::try_is_break;
using result::detail::try_residual;
using result::detail::tryable;
} // namespace result::detail

// The headers specialize std::hash, std::formatter and std::coroutine_traits in the global module
// fragment above. A compiler may drop declarations there that the module itself never names, so
// these aliases name each one, which keeps them reachable from the importers.
namespace result::detail::module_anchors {
using CoroResult = std::coroutine_traits<Result<int, int>>::promise_type;
using CoroOption = std::coroutine_traits<Option<int>>::promise_type;
using CoroDiagnosed = std::coroutine_traits<Diagnosed<int, int>>::promise_type;
using TryAbsorbed = try_traits<Absorbed<int, int, int>>;
using TryDiagnosed = try_traits<Diagnosed<int, int>>;
using HashResult = std::hash<Result<int, int>>;
using HashOption = std::hash<Option<int>>;
using TryResult = try_traits<Result<int, int>>;
using TryOption = try_traits<Option<int>>;
using TryOptional = try_traits<std::optional<int>>;
#if defined(__cpp_lib_expected)
using TryExpected = try_traits<std::expected<int, int>>;
#endif
#if RESULT_HAS_FORMAT
using FormatResult = std::formatter<Result<int, int>, char>;
using FormatOption = std::formatter<Option<int>, char>;
using WideFormatResult = std::formatter<Result<int, int>, wchar_t>;
using WideFormatOption = std::formatter<Option<int>, wchar_t>;
using FormatDiagnosed = std::formatter<Diagnosed<int, int>, char>;
using WideFormatDiagnosed = std::formatter<Diagnosed<int, int>, wchar_t>;
using FormatError = std::formatter<Error, char>;
using ErrorFrom = error_from<Error, std::error_code>;
using ContextOfError = context_traits<Error>;
using ContextOfString = context_traits<std::string>;
using TerminationOfError = termination<Error>;
#endif
} // namespace result::detail::module_anchors
