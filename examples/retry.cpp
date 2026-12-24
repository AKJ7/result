// result::lazy: a flaky step retried with a backoff, and a configuration loaded once (and again
// after a failure).
//
//   cx run --example retry

#include <chrono>
#include <cstdio>
#include <string>

#include <result/error.hpp>
#include <result/lazy.hpp>

using namespace std::chrono_literals;
using result::Error;
using result::Ok;
using result::Result;

struct Response {
    int status;
    std::string body;
};

// Fails twice with a timeout, then answers.
Result<Response, Error> perform_once() {
    static int calls = 0;
    if (++calls < 3) {
        return result::fail("timed out (attempt {})", calls);
    }
    return Ok(Response{200, "{\"port\": 8080}"});
}

Result<Response, Error> check_status(Response r) {
    RESULT_ENSURE(r.status == 200, "HTTP {}", r.status);
    return Ok(std::move(r));
}

bool is_spurious(const Error& e) { return e.message().starts_with("timed out"); }

int main() {
    // Nothing runs yet: this describes the work.
    auto fetch = result::lazy(perform_once).and_then(check_status).map(&Response::body);

    auto body = fetch.retry({
        .attempts = 4,
        .when = is_spurious,
        .backoff = result::exponential(10ms, 100ms),
        .on_retry = [](const Error& e, unsigned left) { std::printf("%s; retrying (%u left)\n", e.to_string().c_str(), left); },
    });
    std::printf("body: %s\n", body.unwrap().c_str());

    // Loaded on first use; a failed load isn't kept, so the next get() tries again.
    static int loads = 0;
    auto config = result::lazy([]() -> Result<std::string, Error> {
                      if (++loads == 1) {
                          return result::fail("config server unavailable");
                      }
                      return Ok(std::string("release"));
                  }).memoize();
    for (int i = 0; i < 3; ++i) {
        auto c = config.get();
        std::printf("config: %s\n", c.is_ok() ? c.unwrap().c_str() : c.unwrap_err().to_string().c_str());
    }
    std::printf("loads: %d\n", loads);
}
