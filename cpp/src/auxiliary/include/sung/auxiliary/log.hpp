#pragma once

#include "sung/auxiliary/path.hpp"

namespace sung {

    // Installs spdlog's default logger, which writes to the console. Call once
    // at startup before logging; later calls do nothing.
    void init_logging();

    // Adds a daily log file, `sprintboard-YYYY-MM-DD.log` in `directory`, to
    // the default logger, replacing any previous one. An empty directory
    // disables file output. A retention of N days keeps today's file and the
    // previous N - 1, pruned now and at each midnight rotation; zero keeps
    // every file. Unchanged settings are a no-op.
    void configure_log_file(const Path& directory, int retention_days);

}  // namespace sung
