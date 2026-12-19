// Result and Option in wide strings and streams: std::format(L"{}", r) and std::wcout << r.
//
//   cx run --example wide_format

#include <format>
#include <iostream>
#include <string>

#include <result/option.hpp>

using result::Err;
using result::Ok;
using result::Result;

int main() {
    Result<int, std::wstring> ok = Ok(3);
    Result<int, std::wstring> err = Err(std::wstring(L"bad \"input\""));
    std::wcout << ok << L' ' << err << L'\n';                          // Ok(3) Err("bad \"input\"")
    std::wcout << std::format(L"{:>5}", ok) << L'\n';                 // Ok(    3)
    std::wcout << result::Some(2.5) << L' ' << result::Option<int>() << L'\n'; // Some(2.5) None
}
