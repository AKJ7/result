// Going between Result and std::optional: ok(), err() and result::ok_or.
//
//   cx run --example optional

#include <cstdio>
#include <format>
#include <map>
#include <optional>
#include <string>

#include <result/result.hpp>

using result::Err;
using result::Ok;
using result::Result;

int main() {
    Result<int, std::string> r = Ok(7);
    std::optional<int> value = r.ok();          // 7
    std::optional<std::string> error = r.err(); // nothing
    std::printf("value: %d, has error: %d\n", *value, error.has_value());

    std::map<std::string, int> stock = {{"apples", 3}};
    auto find = [&](const std::string& item) -> std::optional<int> {
        auto it = stock.find(item);
        return it == stock.end() ? std::nullopt : std::optional<int>(it->second);
    };
    auto apples = result::ok_or(find("apples"), std::string("no apples"));
    auto pears = result::ok_or(find("pears"), std::string("no pears"));
    std::printf("%s %s\n", std::format("{}", apples).c_str(), std::format("{}", pears).c_str());
}
