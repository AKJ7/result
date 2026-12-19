// A program for the debugger printer checks (scripts/check-debuggers.sh): it stops in `inspect`
// with one value of each kind in scope.

#include <string>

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
    inspect();
    return ok.is_ok() + err.is_ok() + unit.is_ok() + ref.is_ok() + nested.is_ok() + niche.is_ok() + some.is_some() +
           none.is_some() + some_ref.is_some() + none_ref.is_some() + static_cast<int>(error.message().size());
}
