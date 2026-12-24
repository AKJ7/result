// result::bracket: an atomic file write whose close can fail (a full disk shows up there), that
// reports the failure and removes the temporary file.
//
//   cx run --example write_file

#include <cerrno>
#include <cstdio>
#include <filesystem>
#include <string>
#include <string_view>
#include <system_error>

#include <result/bracket.hpp>
#include <result/error.hpp>

using result::Error;
using result::Ok;
using result::Result;

namespace fs = std::filesystem;

Result<std::FILE*, Error> open_for_write(const fs::path& p) {
    std::FILE* f = std::fopen(p.string().c_str(), "wb");
    if (f == nullptr) {
        return result::Err(Error::from(std::error_code(errno, std::generic_category())).context(
            "could not open `" + p.string() + "`"));
    }
    return Ok(f);
}

Result<void, Error> write_all(std::FILE* f, std::string_view data) {
    RESULT_ENSURE(std::fwrite(data.data(), 1, data.size(), f) == data.size(), "could not write");
    return Ok();
}

// fclose writes what is still buffered, so its failure means the file is incomplete.
Result<void, Error> close(std::FILE* f, bool simulate_full_disk) {
    const bool closed = std::fclose(f) == 0;
    RESULT_ENSURE(closed && !simulate_full_disk, "could not close the file: no space left on device");
    return Ok();
}

Result<void, Error> write_file(const fs::path& file, std::string_view content, bool full_disk = false) {
    const fs::path tmp = fs::path(file) += ".tmp";
    return result::bracket([&] { return open_for_write(tmp); },
                           [&](std::FILE*& f) { return write_all(f, content); },
                           [&](std::FILE*& f) { return close(f, full_disk); })
        .and_then([&] {
            return result::with_ec([&](auto& ec) { fs::rename(tmp, file, ec); }).context("could not rename");
        })
        .inspect_err([&](const Error&) {
            std::error_code ignored;
            fs::remove(tmp, ignored);
        });
}

int main() {
    const fs::path file = fs::temp_directory_path() / "result-write-file-example.txt";

    auto ok = write_file(file, "hello\n");
    std::printf("first write: %s\n", ok.is_ok() ? "ok" : ok.unwrap_err().to_string().c_str());

    auto full = write_file(file, "a longer text\n", true);
    std::printf("second write: %s\n", full.is_ok() ? "ok" : full.unwrap_err().to_string().c_str());
    std::printf("temporary file left behind: %s\n", fs::exists(fs::path(file) += ".tmp") ? "yes" : "no");

    std::error_code ignored;
    fs::remove(file, ignored);
}
