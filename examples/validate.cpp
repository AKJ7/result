// Reporting every problem at once: result::collect_all, result::zip_all and Error::join.
//
//   cx run --example validate

#include <cstdio>
#include <format>
#include <ranges>
#include <string>
#include <tuple>
#include <vector>

#include <result/error.hpp>

using result::Error;
using result::Ok;
using result::Result;

struct User {
    std::string name;
    int age;
};

Result<std::string, Error> check_name(const std::string& name) {
    RESULT_ENSURE(!name.empty(), "the name is empty");
    return Ok(name);
}

Result<int, Error> check_age(int age) {
    RESULT_ENSURE(age >= 0 && age < 150, "the age {} is out of range", age);
    return Ok(age);
}

// Every field checked; every problem reported.
Result<User, std::vector<Error>> make_user(const std::string& name, int age) {
    return result::zip_all(check_name(name), check_age(age)).map([](std::tuple<std::string, int> t) {
        return User{std::get<0>(t), std::get<1>(t)};
    });
}

int main() {
    auto ok = make_user("ada", 36);
    std::printf("%s is %d\n", ok.unwrap().name.c_str(), ok.unwrap().age);

    auto bad = make_user("", 200);
    for (const Error& e : bad.unwrap_err()) {
        std::printf("problem: %s\n", e.to_string().c_str());
    }

    // A whole list: every bad entry, merged into one Error for the caller.
    const std::vector<int> ages{30, -1, 45, 999};
    auto all = result::collect_all<std::vector<int>>(ages | std::views::transform(check_age)).map_err(Error::join);
    std::printf("%s\n", std::format("{}", all.unwrap_err()).c_str());

    // At most one error, for input that could have thousands.
    auto first = result::collect_all<std::vector<int>>(ages | std::views::transform(check_age), 1);
    std::printf("first problem only: %zu error\n", first.unwrap_err().size());
}
