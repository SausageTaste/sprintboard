# Development tips

- After completing a task, commit the changes with a descriptive commit message.
- Format modified C/C++ code according to `.clang-format`.
- Log server output with the `SPDLOG_INFO`, `SPDLOG_WARN`, and `SPDLOG_ERROR` macros rather than `std::println` or spdlog's plain functions, so it reaches the log file with its source location.
- When requesting user input, do not set a timeout; wait indefinitely for a response.
