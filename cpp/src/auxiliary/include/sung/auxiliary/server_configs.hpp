#pragma once

#include <expected>
#include <map>
#include <mutex>
#include <optional>
#include <string>

#include <nlohmann/json.hpp>

#include "sung/auxiliary/path.hpp"


namespace sung {

    std::optional<Path> concat_path_safely(
        const Path& base_path, const Path& relative_path
    );


    class ServerConfigs {

    public:
        enum class AvifPixelFormat {
            yuv444,
            yuv422,
            yuv420,
            yuv400,
        };

        struct AvifOptions {
            AvifPixelFormat pix_format_;
            double quality_;
            int speed_;
            bool gen_;
            bool gen_remove_src_;
        };

        struct AvifOverrides {
            std::optional<AvifPixelFormat> pix_format_;
            std::optional<double> quality_;
            std::optional<int> speed_;
            std::optional<bool> gen_;
            std::optional<bool> gen_remove_src_;
        };

        struct BindingInfo {
            Path local_dir_;
            AvifOverrides avif_;
        };

        using DirBindings = std::map<std::string, BindingInfo>;

    public:
        void fill_default();

        AvifOptions effective_avif_options(const BindingInfo& binding) const;
        bool any_avif_gen() const;

        const BindingInfo* find_binding(const std::string& namespace_str) const;
        const BindingInfo* find_binding(const Path& namespace_path) const;

        std::expected<Path, std::string> resolve_paths(
            const Path& base_dir
        ) const;

        void import_json(const nlohmann::json& json_data);
        nlohmann::json export_json() const;

    public:
        DirBindings dir_bindings_;

        // Server settings
        std::string tls_keyfile_;
        std::string tls_certfile_;
        std::string cache_dir_ = ".sprintboard/cache";
        std::string server_host_;
        int server_port_;

        // Legacy full-scan interval remains readable for compatibility.
        double image_index_full_refresh_interval_seconds_ = 30;
        // Periodic five-day date-folder scans; zero disables recurring scans.
        double image_index_date_refresh_interval_seconds_ = 5;
        // Folder discovery cadence and minimum delay between content visits.
        double image_index_folder_discovery_interval_seconds_ = 300;
        double image_index_folder_poll_interval_seconds_ = 5;
        double image_index_visit_refresh_interval_seconds_ = 60;

        // Daily log files; an empty directory disables them, and zero
        // retention keeps every file.
        std::string log_dir_ = "logs";
        int log_retention_days_ = 30;

        // AVIF encoding settings
        AvifPixelFormat avif_pix_format_;
        double avif_quality_;
        int avif_speed_;
        bool avif_gen_;
        bool avif_gen_remove_src_;

        // Local image-tagging service settings
        bool tagger_enabled_;
        std::string tagger_host_;
        int tagger_port_;
        int tagger_batch_size_;
        double tagger_poll_interval_seconds_;
    };


    class ServerConfigsHolder {

    public:
        std::shared_ptr<const ServerConfigs> get() const {
            std::lock_guard lock(mut_);
            return configs_;
        }

        void store(std::shared_ptr<const ServerConfigs> new_configs) {
            std::lock_guard lock(mut_);
            configs_ = std::move(new_configs);
        }

    private:
        mutable std::mutex mut_;
        std::shared_ptr<const ServerConfigs> configs_;
    };


    class ServerConfigManager {

    public:
        ServerConfigManager(const Path& config_path);
        void tick();
        bool is_ready() const;

        [[nodiscard]]
        std::shared_ptr<const ServerConfigs> get() const;

    private:
        void update_last_write_time();

        Path config_path_;
        fs::file_time_type last_write_time_;
        ServerConfigsHolder configs_;
    };

}  // namespace sung
