#include <chrono>
#include <ctime>
#include <format>
#include <fstream>
#include <print>
#include <sstream>
#include <string>
#include <string_view>

#include <spdlog/spdlog.h>

#include "sung/auxiliary/log.hpp"

namespace {

    bool check(const bool condition, const std::string_view message) {
        if (!condition)
            std::println(stderr, "FAILED: {}", message);
        return condition;
    }

    std::string local_date(const std::chrono::system_clock::time_point point) {
        const auto time = std::chrono::system_clock::to_time_t(point);
        std::tm local{};
#if defined(_WIN32)
        localtime_s(&local, &time);
#else
        localtime_r(&time, &local);
#endif
        return std::format(
            "{:04}-{:02}-{:02}",
            local.tm_year + 1900,
            local.tm_mon + 1,
            local.tm_mday
        );
    }

    std::string read_text(const sung::Path& path) {
        std::ifstream file{path, std::ios::binary};
        std::ostringstream output;
        output << file.rdbuf();
        return output.str();
    }

    void touch(const sung::Path& path) {
        std::ofstream file{path, std::ios::binary};
        file << "old\n";
    }

}  // namespace

int main() {
    const auto unique =
        std::chrono::steady_clock::now().time_since_epoch().count();
    const auto temp = sung::fs::temp_directory_path() /
                      std::format("sprintboard-log-test-{}", unique);
    const auto logs = temp / "logs";

    std::error_code error;
    sung::fs::create_directories(logs, error);
    if (!check(!error, "creates temporary log directory"))
        return 1;

    const auto now = std::chrono::system_clock::now();
    const auto today =
        logs / std::format("sprintboard-{}.log", local_date(now));
    const auto yesterday = logs / std::format(
                                      "sprintboard-{}.log",
                                      local_date(now - std::chrono::hours{24})
                                  );
    const auto ancient = logs / "sprintboard-2000-01-01.log";
    touch(yesterday);
    touch(ancient);
    touch(logs / "sprintboard-notes.log");
    touch(logs / "notes.txt");

    bool success = true;
    sung::init_logging();
    sung::configure_log_file(logs, 2);
    SPDLOG_INFO("log test {}", 42);

    // spdlog ends lines with the platform's newline, so match without it.
    const auto written = read_text(today);
    success = check(
                  written.contains("[info] [log.cpp:") &&
                      written.contains("log test 42"),
                  "writes levelled lines with source locations to today's file"
              ) &&
              success;
    if (!success)
        std::println(stderr, "Log file contents: {}", written);
    success = check(
                  !sung::fs::exists(ancient) && sung::fs::exists(yesterday),
                  "prunes dated files beyond the retention period"
              ) &&
              success;
    success = check(
                  sung::fs::exists(logs / "sprintboard-notes.log") &&
                      sung::fs::exists(logs / "notes.txt"),
                  "leaves files that are not dated logs"
              ) &&
              success;

    sung::configure_log_file({}, 2);
    SPDLOG_INFO("after disable");
    success = check(
                  !read_text(today).contains("after disable"),
                  "an empty directory disables file output"
              ) &&
              success;

    sung::fs::remove_all(temp, error);
    success = check(!error, "releases the log file when disabled") && success;
    return success ? 0 : 1;
}
