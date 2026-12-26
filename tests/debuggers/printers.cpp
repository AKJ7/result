// A program for the debugger printer checks (scripts/check-debuggers.sh): it stops in `inspect`
// with one value of each kind in scope.

#include <string>

#include <result/diagnosed.hpp>
#include <result/error.hpp>
#include <result/option.hpp>

namespace {

enum class Errc : unsigned char { ok = 0, denied = 2 };

} // namespace

template <>
struct result::niche_traits<Errc> {
    static constexpr Errc invalid() noexcept { return Errc::ok; }
    static constexpr bool is_invalid(Errc e) noexcept { return e == Errc::ok; }
};

[[gnu::noinline]] void inspect() { asm volatile(""); }

int main() {
    int target = 7;
    result::Result<int, std::string> ok = result::Ok(3);
    result::Result<int, std::string> err = result::Err(std::string("boom"));
    result::Result<void, int> unit = result::Ok();
    result::Result<int&, int> ref = result::Ok(std::ref(target));
    result::Result<result::Option<int>, int> nested = result::Ok(result::Some(5));
    result::Result<void, Errc> niche = result::Err(Errc::denied);
    result::Option<int> some = result::Some(4);
    result::Option<int> none;
    result::Option<int&> some_ref = result::Some(std::ref(target));
    result::Option<int&> none_ref;
    result::Error error = result::Error("inner").context("outer");
    result::Diagnosed<int, std::string> clean = result::Ok(1);
    result::Diagnosed<int, std::string> warned = result::Ok(2);
    warned.warn(std::string("unknown key")).warn(std::string("deprecated"));
    result::Diagnosed<int, std::string> failed = result::Err(std::string("bad"));
    failed.warn(std::string("first")).warn(std::string("second")).warn(std::string("third")).truncate_warnings(1);
    result::Warnings<std::string> collected;
    collected.warn(std::string("pending"));
    inspect();
    return ok.is_ok() + err.is_ok() + unit.is_ok() + ref.is_ok() + nested.is_ok() + niche.is_ok() + some.is_some() +
           none.is_some() + some_ref.is_some() + none_ref.is_some() + static_cast<int>(error.message().size()) + clean.is_ok() + warned.is_ok() + failed.is_ok() +
           static_cast<int>(collected.warning_count());
}
