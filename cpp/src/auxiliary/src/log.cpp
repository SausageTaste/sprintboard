#include "sung/auxiliary/log.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <ctime>
#include <format>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include <spdlog/sinks/daily_file_sink.h>
#include <spdlog/sinks/dist_sink.h>
#include <spdlog/sinks/stdout_color_sinks.h>
#include <spdlog/spdlog.h>
#include <sung/basic/os_detect.hpp>

#if defined(SUNG_OS_WINDOWS)
    #define NOMINMAX
    #define WIN32_LEAN_AND_MEAN
    #include <windows.h>
#endif

namespace {

    constexpr std::string_view LOG_PREFIX = "sprintboard-";
    constexpr std::string_view LOG_EXTENSION = ".log";
    constexpr size_t DATE_LENGTH = 10;  // YYYY-MM-DD
    // Expanded with strftime by spdlog's daily file sink.
    constexpr std::string_view LOG_FILE_PATTERN = "sprintboard-%Y-%m-%d.log";

    constexpr auto CONSOLE_PATTERN = "[%Y-%m-%d %H:%M:%S.%e] [%^%l%$] %v";
    // Source file and line come from the SPDLOG_* macros.
    constexpr auto FILE_PATTERN = "[%Y-%m-%d %H:%M:%S.%e] [%l] [%s:%#] %v";

    struct LogState {
        std::mutex mutex_;
        std::shared_ptr<spdlog::sinks::sink> console_;
        std::shared_ptr<spdlog::sinks::dist_sink_mt> sinks_;
        std::optional<std::pair<sung::Path, int>> file_settings_;
    };

    LogState& log_state() {
        static LogState state;
        return state;
    }

    void init_logging_locked(LogState& state) {
        if (state.sinks_)
            return;

#if defined(SUNG_OS_WINDOWS)
        // spdlog writes console text as narrow bytes; without a UTF-8 code
        // page, non-ASCII paths are garbled.
        SetConsoleOutputCP(CP_UTF8);
#endif
        // Patterns are set per sink, so the dist sink's own formatter (which
        // would overwrite them) is never set.
        state.console_ =
            std::make_shared<spdlog::sinks::stdout_color_sink_mt>();
        state.console_->set_pattern(CONSOLE_PATTERN);
        state.sinks_ = std::make_shared<spdlog::sinks::dist_sink_mt>(
            std::vector<spdlog::sink_ptr>{state.console_}
        );
        auto logger =
            std::make_shared<spdlog::logger>("sprintboard", state.sinks_);
        logger->flush_on(spdlog::level::info);
        spdlog::set_default_logger(std::move(logger));
    }

    std::string local_date(const std::chrono::system_clock::time_point point) {
        const auto time = std::chrono::system_clock::to_time_t(point);
        std::tm local{};
#if defined(SUNG_OS_WINDOWS)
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

    // Returns the date of a `sprintboard-YYYY-MM-DD.log` file name, or empty.
    std::string_view log_file_date(const std::string_view name) {
        if (name.size() !=
                LOG_PREFIX.size() + DATE_LENGTH + LOG_EXTENSION.size() ||
            !name.starts_with(LOG_PREFIX) || !name.ends_with(LOG_EXTENSION))
            return {};

        const auto date = name.substr(LOG_PREFIX.size(), DATE_LENGTH);
        for (size_t i = 0; i < date.size(); ++i) {
            const bool separator = i == 4 || i == 7;
            if (separator ? date[i] != '-' : (date[i] < '0' || date[i] > '9'))
                return {};
        }
        return date;
    }

    // spdlog prunes only at rotation and only across consecutive days, so
    // files left before a gap in server uptime are removed here.
    void prune_log_files(
        const sung::Path& directory, const int retention_days
    ) {
        if (retention_days <= 0)
            return;

        const auto cutoff = local_date(
            std::chrono::system_clock::now() -
            std::chrono::hours{24} * retention_days
        );
        std::error_code error;
        for (sung::fs::directory_iterator it{directory, error}, end;
             !error && it != end;
             it.increment(error)) {
            const auto name = sung::tostr(it->path().filename());
            const auto date = log_file_date(name);
            if (date.empty() || date > cutoff)
                continue;

            std::error_code remove_error;
            sung::fs::remove(it->path(), remove_error);
        }
    }

}  // namespace

namespace sung {

    void init_logging() {
        auto& state = log_state();
        std::lock_guard lock{state.mutex_};
        init_logging_locked(state);
    }

    void configure_log_file(const Path& directory, const int retention_days) {
        auto& state = log_state();
        std::lock_guard lock{state.mutex_};
        init_logging_locked(state);

        const std::pair settings{directory, retention_days};
        if (state.file_settings_ == settings)
            return;
        // Recorded even if opening fails, so a broken directory is reported
        // once rather than on every config tick.
        state.file_settings_ = settings;

        std::vector<spdlog::sink_ptr> sinks{state.console_};
        if (!directory.empty()) {
            std::error_code error;
            fs::create_directories(directory, error);
            prune_log_files(directory, retention_days);
            try {
                auto file =
                    std::make_shared<spdlog::sinks::daily_file_format_sink_mt>(
                        tostr(directory / LOG_FILE_PATTERN),
                        0,
                        0,
                        false,
                        static_cast<uint16_t>(
                            std::clamp(retention_days, 0, 65535)
                        )
                    );
                file->set_pattern(FILE_PATTERN);
                sinks.push_back(std::move(file));
            } catch (const spdlog::spdlog_ex& ex) {
                SPDLOG_ERROR(
                    "Cannot open log file in {}: {}",
                    tostr(directory),
                    ex.what()
                );
            }
        }
        // Replacing the sinks releases any previous log file.
        state.sinks_->set_sinks(std::move(sinks));
    }

}  // namespace sung
