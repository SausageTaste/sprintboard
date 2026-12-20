#include <chrono>
#include <print>
#include <source_location>
#include <string_view>

#include <sqlite3.h>

#include "image_query.hpp"
#include "index/image_index.hpp"
#include "sung/auxiliary/filesys.hpp"


namespace {

    bool check(const bool condition, const std::string_view message) {
        if (!condition)
            std::println(stderr, "FAILED: {}", message);
        return condition;
    }

    std::shared_ptr<sung::ServerConfigs> make_configs(const sung::Path& root) {
        auto configs = std::make_shared<sung::ServerConfigs>();
        configs->fill_default();
        configs->dir_bindings_.clear();
        configs->dir_bindings_["test"].local_dir_ = root;
        return configs;
    }

    size_t image_count(
        const sung::ImageIndex& index, const std::string& query = std::string()
    ) {
        const auto response = index.query(sung::fromstr("test"), query, true);
        return response.make_json(0, 100)["totalImageCount"].get<size_t>();
    }

    bool mark_database_as_version_six(const sung::Path& database_path) {
        sqlite3* database = nullptr;
        const auto path = sung::tostr(database_path);
        if (sqlite3_open(path.c_str(), &database) != SQLITE_OK) {
            sqlite3_close(database);
            return false;
        }

        const auto result = sqlite3_exec(
            database,
            "ALTER TABLE image_tag_analysis ADD COLUMN sidecar_path TEXT NOT "
            "NULL DEFAULT ''; PRAGMA user_version=6;",
            nullptr,
            nullptr,
            nullptr
        );
        sqlite3_close(database);
        return result == SQLITE_OK;
    }

    bool has_version_nine_tag_table(
        const sung::Path& database_path, const size_t expected_count
    ) {
        sqlite3* database = nullptr;
        const auto path = sung::tostr(database_path);
        if (sqlite3_open(path.c_str(), &database) != SQLITE_OK) {
            sqlite3_close(database);
            return false;
        }

        int schema_version = 0;
        size_t timestamp_count = 0;
        sqlite3_stmt* statement = nullptr;
        if (sqlite3_prepare_v2(
                database, "PRAGMA user_version;", -1, &statement, nullptr
            ) == SQLITE_OK &&
            sqlite3_step(statement) == SQLITE_ROW) {
            schema_version = sqlite3_column_int(statement, 0);
        }
        sqlite3_finalize(statement);

        statement = nullptr;
        if (sqlite3_prepare_v2(
                database,
                "SELECT COUNT(*) FROM image_metadata WHERE sort_time_ns > 0;",
                -1,
                &statement,
                nullptr
            ) == SQLITE_OK &&
            sqlite3_step(statement) == SQLITE_ROW) {
            timestamp_count = static_cast<size_t>(
                sqlite3_column_int64(statement, 0)
            );
        }
        sqlite3_finalize(statement);
        bool tag_table_exists = false;
        size_t tag_count = 0;
        statement = nullptr;
        if (sqlite3_prepare_v2(
                database,
                "SELECT COUNT(*) FROM sqlite_master WHERE type='table' AND "
                "name='image_tag_analysis';",
                -1,
                &statement,
                nullptr
            ) == SQLITE_OK &&
            sqlite3_step(statement) == SQLITE_ROW) {
            tag_table_exists = sqlite3_column_int(statement, 0) == 1;
        }
        sqlite3_finalize(statement);
        statement = nullptr;
        if (sqlite3_prepare_v2(
                database,
                "SELECT COUNT(*) FROM image_tag_analysis;",
                -1,
                &statement,
                nullptr
            ) == SQLITE_OK &&
            sqlite3_step(statement) == SQLITE_ROW) {
            tag_count = static_cast<size_t>(sqlite3_column_int64(statement, 0));
        }
        sqlite3_finalize(statement);
        sqlite3_close(database);
        return schema_version == 9 && tag_table_exists && tag_count == 1 &&
               timestamp_count == expected_count;
    }

    bool set_sort_time(
        const sung::Path& database_path,
        const std::string_view filename,
        const int64_t sort_time_ns
    ) {
        sqlite3* database = nullptr;
        const auto path = sung::tostr(database_path);
        if (sqlite3_open(path.c_str(), &database) != SQLITE_OK) {
            sqlite3_close(database);
            return false;
        }

        sqlite3_stmt* statement = nullptr;
        auto success = sqlite3_prepare_v2(
                           database,
                           "UPDATE image_metadata SET sort_time_ns=? WHERE "
                           "physical_path LIKE ?;",
                           -1,
                           &statement,
                           nullptr
                       ) == SQLITE_OK;
        const auto pattern = "%" + std::string{ filename };
        if (success) {
            sqlite3_bind_int64(statement, 1, sort_time_ns);
            sqlite3_bind_text(
                statement, 2, pattern.c_str(), -1, SQLITE_TRANSIENT
            );
            success = sqlite3_step(statement) == SQLITE_DONE &&
                      sqlite3_changes(database) == 1;
        }
        sqlite3_finalize(statement);
        sqlite3_close(database);
        return success;
    }

    bool get_sort_time(
        const sung::Path& database_path,
        const std::string_view filename,
        int64_t& sort_time_ns
    ) {
        sqlite3* database = nullptr;
        const auto path = sung::tostr(database_path);
        if (sqlite3_open(path.c_str(), &database) != SQLITE_OK) {
            sqlite3_close(database);
            return false;
        }

        sqlite3_stmt* statement = nullptr;
        auto success = sqlite3_prepare_v2(
                           database,
                           "SELECT sort_time_ns FROM image_metadata WHERE "
                           "physical_path LIKE ?;",
                           -1,
                           &statement,
                           nullptr
                       ) == SQLITE_OK;
        const auto pattern = "%" + std::string{ filename };
        if (success) {
            sqlite3_bind_text(
                statement, 1, pattern.c_str(), -1, SQLITE_TRANSIENT
            );
            success = sqlite3_step(statement) == SQLITE_ROW;
            if (success)
                sort_time_ns = sqlite3_column_int64(statement, 0);
        }
        sqlite3_finalize(statement);
        sqlite3_close(database);
        return success;
    }

    bool insert_tag_analysis(
        const sung::Path& database_path, const sung::Path& image_path
    ) {
        sqlite3* database = nullptr;
        const auto path = sung::tostr(database_path);
        if (sqlite3_open(path.c_str(), &database) != SQLITE_OK) {
            sqlite3_close(database);
            return false;
        }

        const auto logical_path = sung::tostr(
            sung::fs::weakly_canonical(
                sung::fromstr(sung::detail::logical_image_key(image_path))
            )
                .lexically_relative(
                    sung::fs::weakly_canonical(
                        database_path.parent_path().parent_path()
                    )
                )
        );
        const auto analysis =
            nlohmann::json{
                { "path", sung::tostr(image_path) },
                { "ratings",
                  nlohmann::json::array(
                      { { { "name", "safe" }, { "confidence", 0.9 } } }
                  ) },
                { "generalTags",
                  nlohmann::json::array(
                      { { { "name", "blue_hair" }, { "confidence", 0.8 } } }
                  ) },
                { "characterTags", nlohmann::json::array() },
            }
                .dump();
        sqlite3_stmt* statement = nullptr;
        auto success = sqlite3_prepare_v2(
                           database,
                           "INSERT INTO image_tag_analysis ("
                           "logical_path, input_path, analyzer_fingerprint, "
                           "model_id, general_threshold, "
                           "character_threshold, analysis_json, analyzed_at"
                           ") VALUES (?, ?, 'fixture', 'fixture-model', 0.35, "
                           "0.75, ?, 123);",
                           -1,
                           &statement,
                           nullptr
                       ) == SQLITE_OK;
        if (success) {
            sqlite3_bind_text(
                statement, 1, logical_path.c_str(), -1, SQLITE_TRANSIENT
            );
            const auto input_path = sung::tostr(image_path.lexically_relative(
                database_path.parent_path().parent_path()
            ));
            sqlite3_bind_text(
                statement, 2, input_path.c_str(), -1, SQLITE_TRANSIENT
            );
            sqlite3_bind_text(
                statement, 3, analysis.c_str(), -1, SQLITE_TRANSIENT
            );
            success = sqlite3_step(statement) == SQLITE_DONE;
        }
        sqlite3_finalize(statement);
        sqlite3_close(database);
        return success;
    }

}  // namespace


int main() {
    const sung::detail::ImageQuery exclusion_query{
        "wanted, -blocked, -unwanted"
    };
    if (!check(
            exclusion_query.matches_metadata("", { "wanted" }),
            "accepts prompts that satisfy inclusions and exclusions"
        ) ||
        !check(
            !exclusion_query.matches_metadata("", { "wanted", "blocked" }),
            "applies exclusions across every image prompt"
        ) ||
        !check(
            sung::detail::ImageQuery{ "-blocked" }.matches_metadata("", {}),
            "allows metadata-free images for exclusion-only queries"
        ) ||
        !check(
            sung::detail::ImageQuery{ "wanted, blue_hair" }.matches_metadata(
                "", { "wanted" }, { "blue_hair" }
            ),
            "combines prompt and analyzed tag inclusions"
        ) ||
        !check(
            !sung::detail::ImageQuery{ "wanted, -blue_hair" }.matches_metadata(
                "", { "wanted" }, { "blue_hair" }
            ),
            "applies exclusions to analyzed tags"
        )) {
        return 1;
    }

    const sung::detail::ImageQuery square_query{"dim:sqr"};
    if (!check(
            square_query.matches_dimensions(1024, 1024),
            "accepts square images for square queries"
        ) ||
        !check(
            !square_query.matches_dimensions(1024, 1000) &&
                !square_query.matches_dimensions(1000, 1024),
            "rejects near-square images for square queries"
        ) ||
        !check(
            !sung::detail::ImageQuery{"dim:ver"}.matches_dimensions(8, 8) &&
                !sung::detail::ImageQuery{"dim:hor"}.matches_dimensions(8, 8),
            "keeps square images out of portrait and landscape queries"
        ) ||
        !check(
            sung::detail::ImageQuery{"dim:ver, dim:sqr"}.matches_dimensions(
                8, 8
            ),
            "lets the last dimension filter win"
        )) {
        return 1;
    }

    if (!check(
            sung::detail::select_image_sort_time(100, 200) == 100,
            "prefers filesystem creation time"
        ) ||
        !check(
            sung::detail::select_image_sort_time(0, 200) == 200,
            "falls back to filesystem modification time"
        )) {
        return 1;
    }

    const auto source_path = sung::fromstr(
        std::source_location::current().file_name()
    );
    const auto fixtures =
        source_path.parent_path().parent_path().parent_path() / "fixtures" /
        "images";
    const auto source_avif = fixtures / sung::fromstr("Émilie.avif");
    const auto source_png = fixtures / sung::fromstr("유우카.png");
    const auto proxy_identity = sung::detail::logical_image_key(
        fixtures / "nested" / ".." / "identity.png.sprintboard.avif"
    );
    const auto source_identity = sung::detail::logical_image_key(
        fixtures / "identity.png"
    );
    if (!check(
            proxy_identity == source_identity,
            "uses an absolute normalized source path as the proxy key"
        )) {
        return 1;
    }

    const auto unique =
        std::chrono::steady_clock::now().time_since_epoch().count();
    const auto temp = sung::fs::temp_directory_path() /
                      sung::fromstr(
                          std::format("sprintboard-index-test-{}", unique)
                      );
    const auto image_root = temp / "images";
    const auto database_path = image_root / ".sprintboard" /
                               "image-index.sqlite3";
    sung::fs::create_directories(image_root / "nested");
    sung::fs::copy_file(source_avif, image_root / "one.avif");
    sung::fs::copy_file(source_png, image_root / "nested" / "two.png");
    auto configs = make_configs(image_root);

    {
        sung::ImageIndex index;
        const auto first = index.refresh(configs);
        if (!check(first.persistent_, "opens a persistent SQLite cache") ||
            !check(first.metadata_indexed_ == 2, "indexes initial metadata") ||
            !check(image_count(index) == 2, "indexes recursive images") ||
            !check(
                index.query(sung::fromstr("test"), "", false)
                        .make_json(0, 100)["totalImageCount"] == 1,
                "limits non-recursive queries to direct children"
            ) ||
            !check(
                index.query(sung::fromstr("test/nested"), "", false)
                        .make_json(0, 100)["totalImageCount"] == 1,
                "queries indexed nested directories"
            ) ||
            !check(
                image_count(index, "demon girl") == 1,
                "searches eagerly indexed prompt metadata"
            ) ||
            !check(
                image_count(index, "-demon girl") == 1,
                "excludes indexed prompt metadata"
            ) ||
            !check(
                image_count(index, "demon girl, -demon girl") == 0,
                "combines included and excluded prompt terms"
            ) ||
            !check(
                image_count(index, "-not-a-real-tag") == 2,
                "supports exclusion-only searches"
            ) ||
            !check(
                image_count(index, "model:perfectdeliberate") +
                        image_count(index, "model:catTowerNoobaiXL") +
                        image_count(index, "model:hassaku") ==
                    2,
                "filters eagerly indexed model metadata"
            ) ||
            !check(
                image_count(index, "model:not-a-real-model") == 0,
                "rejects non-matching indexed model metadata"
            ) ||
            !check(
                !index.tag_analysis(image_root / "one.avif").has_value(),
                "returns no tag details from an empty published snapshot"
            )) {
            sung::fs::remove_all(temp);
            return 1;
        }

        const auto all_images = index.query(sung::fromstr("test"), "", true)
                                    .make_json(0, 100)["imageFiles"];
        size_t vertical_count = 0;
        size_t horizontal_count = 0;
        for (const auto& image : all_images) {
            const auto width = image["w"].get<int>();
            const auto height = image["h"].get<int>();
            vertical_count += height > width ? 1 : 0;
            horizontal_count += width > height ? 1 : 0;
        }
        if (!check(
                image_count(index, "dim:ver") == vertical_count,
                "filters indexed vertical dimensions"
            ) ||
            !check(
                image_count(index, "dim:hor") == horizontal_count,
                "filters indexed horizontal dimensions"
            )) {
            sung::fs::remove_all(temp);
            return 1;
        }

        const auto folders = index.query(sung::fromstr("test"), "", true)
                                 .make_json(0, 100)["folders"];
        const auto namespaces = index.query(sung::fromstr(""), "", false)
                                    .make_json(0, 100)["folders"];
        if (!check(folders.size() == 1, "indexes child folders") ||
            !check(
                folders[0]["sortTimeMs"].is_number_integer(),
                "indexes child folder timestamps"
            ) ||
            !check(
                namespaces.size() == 1 &&
                    namespaces[0]["sortTimeMs"].is_number_integer(),
                "indexes namespace folder timestamps"
            )) {
            sung::fs::remove_all(temp);
            return 1;
        }
    }

    if (!check(
            insert_tag_analysis(database_path, image_root / "one.avif"),
            "stores a fixture tag analysis"
        )) {
        sung::fs::remove_all(temp);
        return 1;
    }

    if (!check(
            mark_database_as_version_six(database_path),
            "creates a version-six migration fixture"
        )) {
        sung::fs::remove_all(temp);
        return 1;
    }

    {
        sung::ImageIndex index;
        const auto reopened = index.refresh(configs);
        if (!check(
                reopened.metadata_reused_ == 0,
                "invalidates platform-specific metadata during schema migration"
            ) ||
            !check(
                reopened.metadata_indexed_ == 2,
                "rebuilds portable metadata during schema migration"
            ) ||
            !check(
                image_count(index, "blue_hair") == 1,
                "preserves analyzed tags during migration"
            ) ||
            !check(
                index.tag_analysis(image_root / "one.avif").has_value(),
                "retains tag details"
            ) ||
            !check(
                has_version_nine_tag_table(database_path, 2),
                "migrates the cache to schema nine"
            )) {
            sung::fs::remove_all(temp);
            return 1;
        }

        std::error_code timestamp_error;
        const auto changed_path = image_root / "one.avif";
        const auto changed_time = sung::fs::last_write_time(changed_path) +
                                  std::chrono::seconds{ 2 };
        sung::fs::last_write_time(changed_path, changed_time, timestamp_error);
        const auto changed = index.refresh(configs);
        if (!check(!timestamp_error, "changes an image fingerprint") ||
            !check(
                changed.metadata_indexed_ == 0 && changed.metadata_reused_ == 2,
                "reuses unchanged content after timestamp changes"
            ) ||
            !check(image_count(index) == 2, "publishes changed files")) {
            sung::fs::remove_all(temp);
            return 1;
        }

        sung::fs::copy_file(source_avif, image_root / "new.avif");
        const auto added = index.refresh(configs);
        if (!check(added.metadata_indexed_ == 1, "indexes added files") ||
            !check(image_count(index) == 3, "publishes added files")) {
            sung::fs::remove_all(temp);
            return 1;
        }

        sung::fs::remove(image_root / "new.avif");
        index.remove_api_path("/img/test/new.avif");
        if (!check(
                image_count(index) == 2,
                "removes a deleted file from the active snapshot immediately"
            )) {
            sung::fs::remove_all(temp);
            return 1;
        }
        const auto removed = index.refresh(configs);
        if (!check(
                removed.metadata_removed_ == 0,
                "deleted metadata was already removed by the API"
            ) ||
            !check(
                image_count(index) == 2, "removes deleted files from snapshot"
            )) {
            sung::fs::remove_all(temp);
            return 1;
        }

        sqlite3* blocker = nullptr;
        const auto database_string = sung::tostr(database_path);
        if (!check(
                sqlite3_open(database_string.c_str(), &blocker) == SQLITE_OK,
                "opens a second database connection"
            ) ||
            !check(
                sqlite3_exec(
                    blocker, "BEGIN IMMEDIATE;", nullptr, nullptr, nullptr
                ) == SQLITE_OK,
                "locks the database for a write-failure test"
            )) {
            sqlite3_close(blocker);
            sung::fs::remove_all(temp);
            return 1;
        }

        sung::fs::copy_file(source_avif, image_root / "write-failure.avif");
        const auto failed_write = index.refresh(configs);
        if (!check(
                failed_write.metadata_indexed_ == 1,
                "indexes metadata despite a database write failure"
            ) ||
            !check(
                image_count(index) == 3,
                "publishes an in-memory snapshot after a database failure"
            )) {
            sqlite3_exec(blocker, "ROLLBACK;", nullptr, nullptr, nullptr);
            sqlite3_close(blocker);
            sung::fs::remove_all(temp);
            return 1;
        }
        sqlite3_exec(blocker, "ROLLBACK;", nullptr, nullptr, nullptr);
        sqlite3_close(blocker);

        const auto recovered_write = index.refresh(configs);
        if (!check(
                recovered_write.metadata_reused_ == 3,
                "retries the complete cache after a write failure"
            )) {
            sung::fs::remove_all(temp);
            return 1;
        }
        {
            sung::ImageIndex reopened_after_failure;
            const auto reopened_stats = reopened_after_failure.refresh(configs);
            if (!check(
                    reopened_stats.metadata_reused_ == 3,
                    "persists the recovered in-memory metadata"
                ) ||
                !check(
                    reopened_stats.metadata_indexed_ == 0,
                    "reopening after recovery performs no image reads"
                )) {
                sung::fs::remove_all(temp);
                return 1;
            }
        }
        sung::fs::remove(image_root / "write-failure.avif");
        index.refresh(configs);

        sung::fs::copy_file(source_png, image_root / "shadow.png");
        index.refresh(configs);
        if (!check(image_count(index) == 3, "indexes a PNG without a proxy")) {
            sung::fs::remove_all(temp);
            return 1;
        }
        sung::fs::copy_file(source_avif, image_root / "shadow.avif");
        index.refresh(configs);
        if (!check(
                image_count(index) == 4,
                "keeps a legacy same-stem AVIF as an independent source"
            )) {
            sung::fs::remove_all(temp);
            return 1;
        }
        sung::fs::copy_file(
            source_avif, image_root / "shadow.png.sprintboard.avif"
        );
        if (!check(
                !sung::copy_file_timestamps(
                    image_root / "shadow.png",
                    image_root / "shadow.png.sprintboard.avif"
                ),
                "aligns the managed proxy timestamp"
            )) {
            sung::fs::remove_all(temp);
            return 1;
        }
        index.refresh(configs);
        const auto shadow_files = index.query(sung::fromstr("test"), "", true)
                                      .make_json(0, 100)["imageFiles"];
        const auto shadow_avif_only = index
                                          .query(
                                              sung::fromstr("test"),
                                              "",
                                              true,
                                              sung::ImageSortOrder::date_desc,
                                              true
                                          )
                                          .make_json(0, 100)["totalImageCount"];
        bool found_proxy = false;
        bool found_legacy = false;
        for (const auto& file : shadow_files) {
            found_proxy = found_proxy ||
                          (file["name"] == "shadow.png" &&
                           file["src"] ==
                               "/img/test/shadow.png.sprintboard.avif");
            found_legacy = found_legacy || file["name"] == "shadow.avif";
        }
        if (!check(image_count(index) == 4, "proxy shadows only its source") ||
            !check(found_proxy, "serves the proxy with the source name") ||
            !check(found_legacy, "continues listing the legacy AVIF") ||
            !check(
                shadow_avif_only == 3,
                "AVIF-only mode includes native AVIFs and proxies"
            )) {
            sung::fs::remove_all(temp);
            return 1;
        }

#ifndef _WIN32
        // Windows locks directories containing open SQLite databases.
        const auto offline_root = temp / "images-offline";
        sung::fs::rename(image_root, offline_root);
        index.refresh(configs);
        if (!check(
                image_count(index) == 4,
                "preserves the last snapshot for an inaccessible root"
            )) {
            sung::fs::rename(offline_root, image_root);
            sung::fs::remove_all(temp);
            return 1;
        }
        sung::fs::rename(offline_root, image_root);

#endif
        auto empty_configs = make_configs(temp / "empty");
        sung::fs::create_directories(temp / "empty");
        index.refresh(empty_configs);
        if (!check(
                image_count(index) == 0,
                "removes mappings after binding changes"
            )) {
            sung::fs::remove_all(temp);
            return 1;
        }
    }

    sqlite3* database = nullptr;
    const auto database_string = sung::tostr(database_path);
    if (sqlite3_open(database_string.c_str(), &database) == SQLITE_OK) {
        sqlite3_exec(
            database, "PRAGMA user_version=999;", nullptr, nullptr, nullptr
        );
    }
    sqlite3_close(database);
    {
        sung::ImageIndex index;
        const auto rebuilt = index.refresh(configs);
        if (!check(
                rebuilt.metadata_indexed_ >= 4 && !rebuilt.persistent_,
                "browses unknown schemas without replacing the database"
            )) {
            sung::fs::remove_all(temp);
            return 1;
        }
    }

    const auto saved_database = temp / "saved-database.sqlite3";
    sung::fs::rename(database_path, saved_database);
    sung::fs::create_directory(database_path);
    configs->cache_dir_ = sung::tostr(saved_database);
    {
        sung::ImageIndex index;
        const auto fallback = index.refresh(configs);
        if (!check(
                !fallback.persistent_, "falls back when SQLite cannot open"
            ) ||
            !check(image_count(index) == 4, "memory fallback remains usable")) {
            sung::fs::remove_all(temp);
            return 1;
        }
    }

    sung::fs::remove(database_path);
    sung::fs::rename(saved_database, database_path);
    configs->cache_dir_ = sung::tostr(temp / "fallback");

    const auto source_date_root = temp / "source-date-images";
    const auto source_date_database = source_date_root / ".sprintboard" /
                                      "image-index.sqlite3";
    sung::fs::create_directories(source_date_root);
    sung::fs::copy_file(source_png, source_date_root / "paired.png");
    const auto source_date_configs = make_configs(source_date_root);
    {
        sung::ImageIndex index;
        index.refresh(source_date_configs);
    }
    int64_t source_sort_time = 0;
    if (!check(
            get_sort_time(
                source_date_database, "paired.png", source_sort_time
            ) && source_sort_time > 0,
            "records the source image timestamp"
        )) {
        sung::fs::remove_all(temp);
        return 1;
    }
    const auto paired_proxy = source_date_root / "paired.png.sprintboard.avif";
    sung::fs::copy_file(source_avif, paired_proxy);
    if (!check(
            !sung::copy_file_timestamps(
                source_date_root / "paired.png", paired_proxy
            ),
            "aligns the source-date proxy timestamp"
        )) {
        sung::fs::remove_all(temp);
        return 1;
    }
    {
        sung::ImageIndex index;
        index.refresh(source_date_configs);
    }
    if (!check(
            set_sort_time(
                source_date_database, "paired.png.sprintboard.avif", 123
            ),
            "changes the cached proxy timestamp"
        )) {
        sung::fs::remove_all(temp);
        return 1;
    }
    {
        sung::ImageIndex index;
        index.refresh(source_date_configs);
    }
    int64_t avif_sort_time = 0;
    if (!check(
            get_sort_time(
                source_date_database,
                "paired.png.sprintboard.avif",
                avif_sort_time
            ) && avif_sort_time == source_sort_time,
            "sorts a proxy using its source image timestamp"
        )) {
        sung::fs::remove_all(temp);
        return 1;
    }
    {
        sung::ImageIndex index;
        index.refresh(source_date_configs);
        const auto paired = index.query(sung::fromstr("test"), "", true)
                                .make_json(0, 100)["imageFiles"];
        if (!check(
                paired.size() == 1 && paired[0]["name"] == "paired.png" &&
                    paired[0]["src"] == "/img/test/paired.png.sprintboard.avif",
                "lists a paired proxy with the logical source name"
            )) {
            sung::fs::remove_all(temp);
            return 1;
        }

        sung::fs::remove(source_date_root / "paired.png");
        index.refresh(source_date_configs);
        const auto orphan = index.query(sung::fromstr("test"), "", true)
                                .make_json(0, 100)["imageFiles"];
        if (!check(
                orphan.size() == 1 &&
                    orphan[0]["name"] == "paired.png.sprintboard.avif" &&
                    orphan[0]["src"] == "/img/test/paired.png.sprintboard.avif",
                "lists an orphan proxy using its physical filename"
            )) {
            sung::fs::remove_all(temp);
            return 1;
        }
    }

    const auto ordering_root = temp / "ordering-images";
    const auto ordering_database = ordering_root / ".sprintboard" /
                                   "image-index.sqlite3";
    sung::fs::create_directories(ordering_root / "nested");
    sung::fs::copy_file(source_avif, ordering_root / "z-old.avif");
    sung::fs::copy_file(source_avif, ordering_root / "a-new.avif");
    sung::fs::copy_file(
        source_png, ordering_root / "nested" / "nested-new.png"
    );
    const auto ordering_configs = make_configs(ordering_root);
    {
        sung::ImageIndex index;
        index.refresh(ordering_configs);
    }
    if (!check(
            set_sort_time(ordering_database, "z-old.avif", 100),
            "sets the oldest ordering fixture"
        ) ||
        !check(
            set_sort_time(ordering_database, "a-new.avif", 300),
            "sets the newest direct ordering fixture"
        ) ||
        !check(
            set_sort_time(ordering_database, "nested-new.png", 400),
            "sets the newest recursive ordering fixture"
        )) {
        sung::fs::remove_all(temp);
        return 1;
    }
    {
        sung::ImageIndex index;
        const auto reopened = index.refresh(ordering_configs);
        const auto direct = index.query(sung::fromstr("test"), "", false)
                                .make_json(0, 100)["imageFiles"];
        const auto recursive = index.query(sung::fromstr("test"), "", true)
                                   .make_json(0, 100)["imageFiles"];
        const auto oldest = index
                                .query(
                                    sung::fromstr("test"),
                                    "",
                                    true,
                                    sung::ImageSortOrder::date_asc
                                )
                                .make_json(0, 100)["imageFiles"];
        const auto name_ascending = index
                                        .query(
                                            sung::fromstr("test"),
                                            "",
                                            true,
                                            sung::ImageSortOrder::name_asc
                                        )
                                        .make_json(0, 100)["imageFiles"];
        const auto name_descending = index
                                         .query(
                                             sung::fromstr("test"),
                                             "",
                                             true,
                                             sung::ImageSortOrder::name_desc
                                         )
                                         .make_json(0, 100)["imageFiles"];
        if (!check(
                reopened.metadata_reused_ == 3 &&
                    reopened.metadata_indexed_ == 0,
                "reuses metadata while loading persisted sort timestamps"
            ) ||
            !check(
                direct[0]["name"] == "a-new.avif" &&
                    direct[1]["name"] == "z-old.avif",
                "sorts direct galleries by newest timestamp"
            ) ||
            !check(
                recursive[0]["name"] == "nested-new.png" &&
                    recursive[1]["name"] == "a-new.avif" &&
                    recursive[2]["name"] == "z-old.avif",
                "sorts recursive galleries globally by newest timestamp"
            ) ||
            !check(
                oldest[0]["name"] == "z-old.avif" &&
                    oldest[1]["name"] == "a-new.avif" &&
                    oldest[2]["name"] == "nested-new.png",
                "sorts recursive galleries globally by oldest timestamp"
            ) ||
            !check(
                name_ascending[0]["name"] == "a-new.avif" &&
                    name_ascending[1]["name"] == "nested-new.png" &&
                    name_ascending[2]["name"] == "z-old.avif",
                "sorts recursive galleries globally by ascending name"
            ) ||
            !check(
                name_descending[0]["name"] == "z-old.avif" &&
                    name_descending[1]["name"] == "nested-new.png" &&
                    name_descending[2]["name"] == "a-new.avif",
                "sorts recursive galleries globally by descending name"
            )) {
            sung::fs::remove_all(temp);
            return 1;
        }
    }

    const auto staging_root = temp / "staging-images";
    const auto staging_database = staging_root / ".sprintboard" /
                                  "image-index.sqlite3";
    const auto staging_proxy = staging_root /
                               "image.png.sprintboard.avif.tmp-123-456";
    sung::fs::create_directories(staging_root);
    sung::fs::copy_file(source_avif, staging_root / "extensionless-image");
    sung::fs::copy_file(source_avif, staging_proxy);
    sung::fs::copy_file(
        source_avif, staging_root / "image.png.SPRINTBOARD.AVIF.TMP-789-012"
    );
    // Image bytes ensure discovery filters names before content probing.
    sung::fs::copy_file(
        source_avif,
        staging_root / "image.png.sprintboard.tags.json.tmp-123-456"
    );
    sung::fs::copy_file(
        source_avif, sung::make_sprintboard_tag_sidecar_path(staging_proxy)
    );
#ifndef _WIN32
    // Following these links fails with ELOOP. Reserved names must be filtered
    // before status queries, including the iterator's recursive descent check.
    for (const auto* name : {
             "broken.png.sprintboard.avif.tmp-123-456",
             "broken.png.sprintboard.tags.json",
             "broken.png.sprintboard.tags.json.tmp-123-456",
         }) {
        sung::fs::create_symlink(name, staging_root / name);
    }
    const auto reserved_parent = staging_root / "nested";
    sung::fs::create_directories(reserved_parent);
    sung::fs::create_symlink(".sprintboard", reserved_parent / ".sprintboard");
#endif
    const auto staging_configs = make_configs(staging_root);
    {
        sung::ImageIndex index;
        const auto initial = index.refresh(staging_configs);
        const auto refreshed = index.refresh(staging_configs);
        if (!check(
                initial.files_scanned_ == 1 && initial.metadata_indexed_ == 1 &&
                    refreshed.metadata_reused_ == 1 && image_count(index) == 1,
                "ignores temporary artifacts while indexing extensionless "
                "images"
            )) {
            sung::fs::remove_all(temp);
            return 1;
        }
    }
    if (!check(
            insert_tag_analysis(staging_database, staging_proxy),
            "seeds a temporary image analysis from an older index"
        )) {
        sung::fs::remove_all(temp);
        return 1;
    }
    {
        sung::ImageIndex index;
        const auto reopened = index.refresh(staging_configs);
        if (!check(
                reopened.metadata_reused_ == 1 && image_count(index) == 1 &&
                    !index.tag_analysis(staging_proxy),
                "drops cached temporary image analysis after restart"
            ) ||
            !check(
                sung::fs::exists(staging_proxy),
                "leaves temporary files owned by active writers untouched"
            )) {
            sung::fs::remove_all(temp);
            return 1;
        }
        sung::fs::rename(
            staging_proxy, staging_root / "image.png.sprintboard.avif"
        );
        index.refresh(staging_configs);
        if (!check(
                image_count(index) == 2,
                "discovers a proxy after its atomic write is published"
            )) {
            sung::fs::remove_all(temp);
            return 1;
        }
    }

    // A schema-eight cache must re-extract unchanged files and retain tags.
    {
        const auto root = temp / "extraction-migration";
        sung::fs::create_directories(root);
        const auto image = root / "legacy.png";
        sung::fs::copy_file(source_png, image);
        const auto cfg = make_configs(root);
        cfg->cache_dir_ = sung::tostr(temp / "extraction-snapshot");
        const auto db_path = root / ".sprintboard" / "image-index.sqlite3";
        {
            sung::ImageIndex index;
            index.refresh(cfg);
        }
        if (!check(insert_tag_analysis(db_path, image), "seeds migration tags"))
            return 1;
        const auto sql = [&](const char* statement) {
            sqlite3* db = nullptr;
            if (sqlite3_open(sung::tostr(db_path).c_str(), &db) != SQLITE_OK) {
                sqlite3_close(db);
                return false;
            }
            const bool success =
                sqlite3_exec(db, statement, nullptr, nullptr, nullptr) ==
                SQLITE_OK;
            sqlite3_close(db);
            return success;
        };
        if (!check(
                sql("ALTER TABLE image_metadata DROP COLUMN "
                    "extraction_version; UPDATE image_metadata SET "
                    "model='stale', prompts_json='[\"lowres\"]'; PRAGMA "
                    "user_version=8;"),
                "creates schema-eight cache"
            ))
            return 1;
        {
            sung::ImageIndex index;
            const auto stats = index.refresh(cfg);
            if (!check(
                    stats.metadata_indexed_ == 1 && stats.metadata_reused_ == 0,
                    "reindexes unchanged schema-eight metadata"
                ) ||
                !check(
                    image_count(index, "lowres") == 0 &&
                        image_count(index, "-lowres") == 1,
                    "negative text does not affect search or exclusion"
                ) ||
                !check(
                    image_count(index, "yuuka") == 1 &&
                        image_count(index, "model:catTowerNoobaiXL") == 1,
                    "indexes resolved positive text and model"
                ) ||
                !check(
                    image_count(index, "blue_hair") == 1 &&
                        index.tag_analysis(image).has_value(),
                    "migration preserves saved searchable tags"
                ))
                return 1;
            sung::ImageListResponse direct;
            direct.fetch_directory(
                sung::fromstr("test"), root, root, "lowres", true
            );
            if (!check(
                    direct.make_json(0, 10)["totalImageCount"] == 0,
                    "direct filtering also excludes negative prompts"
                ))
                return 1;
        }
        {
            sung::ImageIndex index;
            if (!check(
                    index.refresh(cfg).metadata_reused_ == 1,
                    "reuses current extraction after restart"
                ))
                return 1;
        }
        if (!check(
                sql("UPDATE image_metadata SET extraction_version=0, "
                    "modified_time=modified_time-1, model='stale', "
                    "prompts_json='[\"lowres\"]';"),
                "marks hash-compatible metadata stale"
            ))
            return 1;
        {
            sung::ImageIndex index;
            if (!check(
                    index.refresh(cfg).metadata_indexed_ == 1 &&
                        image_count(index, "lowres") == 0,
                    "hash reuse cannot bypass extraction version"
                ))
                return 1;
        }
    }

    sung::fs::remove_all(temp);
    return 0;
}
