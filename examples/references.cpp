// Looking without copying: as_ref() borrows the payload, and Result<T&, E> holds a reference.
//
//   cx run --example references

#include <cstdio>
#include <string>
#include <vector>

#include <result/result.hpp>

using result::Err;
using result::Ok;
using result::Result;

Result<std::string&, std::string> find(std::vector<std::string>& names, std::size_t i) {
    if (i >= names.size()) {
        return Err(std::string("no such name"));
    }
    return Ok(std::ref(names[i]));
}

int main() {
    std::vector<std::string> names = {"ada", "alan"};
    find(names, 0).value() = "Ada"; // changes the vector itself
    std::printf("%s\n", names[0].c_str());

    Result<std::string, int> owned = Ok(std::string("a long string"));
    std::size_t length = owned.as_ref().transform([](const std::string& s) { return s.size(); }).value();
    std::printf("%zu characters, and still owned: %s\n", length, owned.value().c_str());
}
