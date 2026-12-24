#include <atomic>
#include <chrono>
#include <print>
#include <source_location>
#include <stdexcept>

#include "image_index_test_utils.hpp"

// Scans that find nothing new must not repeat storage work, which costs
// time proportional to the whole library on every recurring pass.
namespace {

    namespace fs = sung::fs;

    void require(bool condition, const char* message) {
        if (!condition)
            throw std::runtime_error(message);
    }

}  // namespace

int main() {
    const auto temp =
        fs::temp_directory_path() /
        std::format(
            "sprintboard-idle-{}",
            std::chrono::steady_clock::now().time_since_epoch().count()
        );
    const auto fixture =
        sung::fromstr(std::source_location::current().file_name())
            .parent_path()
            .parent_path()
            .parent_path() /
        "fixtures" / "images" / sung::fromstr("Émilie.avif");
    try {
        const auto root = temp / "images";
        const auto dated = root / "2026-11-07";
        fs::create_directories(dated);
        fs::create_directories(root / "archive");
        fs::copy_file(fixture, dated / "old.avif");
        fs::copy_file(fixture, root / "archive" / "archive.avif");
        auto configs = std::make_shared<sung::ServerConfigs>();
        configs->fill_default();
        configs->dir_bindings_.clear();
        configs->dir_bindings_["test"].local_dir_ = root;
        configs->cache_dir_ = sung::tostr(temp / "cache");
        configs->tagger_enabled_ = false;

        std::atomic<int> storage_writes = 0, snapshot_writes = 0;
        // Closed before cleanup: Windows cannot delete open databases.
        auto index = sung::ImageIndexTestAccess::make([&](auto kind) {
            if (kind == "storage-write")
                ++storage_writes;
            if (kind == "snapshot-write")
                ++snapshot_writes;
        });
        index->refresh(configs);
        const auto visited = sung::fromstr("test/2026-11-07");

        // Scans wait for their persistence attempt and snapshot save, so
        // any work they cause has run when they return.
        const auto writes = storage_writes.load();
        const auto saves = snapshot_writes.load();
        const auto generation = index->generation();
        index->refresh_date(configs, "2026-11-07");
        index->refresh_folder(configs, visited);
        index->refresh_folder(configs, visited, true);
        require(
            storage_writes == writes,
            "unchanged scoped scans do not enqueue storage batches"
        );
        index->refresh(configs);
        require(
            index->generation() == generation && snapshot_writes == saves,
            "unchanged scans keep the generation and saved snapshot"
        );

        // The saved snapshot records the bindings of the configuration.
        const auto reloaded = std::make_shared<sung::ServerConfigs>(*configs);
        index->refresh_date(reloaded, "2026-11-07");
        require(
            snapshot_writes == saves + 1,
            "a new configuration saves the snapshot once"
        );
        index->refresh_date(reloaded, "2026-11-07");
        require(
            snapshot_writes == saves + 1,
            "the reloaded configuration does not save again"
        );

        fs::copy_file(fixture, dated / "new.avif");
        const auto before_new = index->generation();
        index->refresh_date(reloaded, "2026-11-07");
        require(
            storage_writes > writes && index->generation() > before_new,
            "a scoped scan with a new image persists and publishes it"
        );

        fs::remove(root / "archive" / "archive.avif");
        const auto before_removal = index->generation();
        index->refresh_folder(reloaded, sung::fromstr("test/archive"));
        require(
            index->generation() > before_removal,
            "a visit that finds a removed image publishes it"
        );
        index.reset();

        fs::remove_all(temp);
        std::println("Idle image index tests passed.");
        return 0;
    } catch (const std::exception& error) {
        std::println(stderr, "FAILED: {}", error.what());
        fs::remove_all(temp);
        return 1;
    }
}
