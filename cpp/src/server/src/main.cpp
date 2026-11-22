#include <algorithm>
#include <cerrno>
#include <charconv>
#include <cstdio>
#include <expected>
#include <fstream>
#include <optional>
#include <print>
#include <string_view>
#include <system_error>

#define CPPHTTPLIB_OPENSSL_SUPPORT
#include <httplib.h>
#include <refimg/image/simple_img_info.hpp>

#include "index/image_index.hpp"
#include "response/img_details.hpp"
#include "response/img_list.hpp"
#include "source_image.hpp"
#include "sung/auxiliary/filesys.hpp"
#include "sung/auxiliary/log.hpp"
#include "sung/auxiliary/server_configs.hpp"
#include "task/img_walker.hpp"
#include "util/task.hpp"
#include "util/wake.hpp"


namespace {

    using HttpReq = httplib::Request;
    using HttpRes = httplib::Response;

    constexpr size_t DEFAULT_PAGE_SIZE = 100;
    constexpr size_t MAX_PAGE_SIZE = 200;

    // Scan roots can sit behind something slow (an encrypted vault, a
    // network share), so this is deliberately longer than a plain local
    // directory would need.


    std::expected<size_t, std::string> parse_size_param(
        const HttpReq& req,
        const std::string_view name,
        const size_t default_value,
        const bool allow_zero
    ) {
        const auto it = req.params.find(std::string{ name });
        if (it == req.params.end())
            return default_value;

        size_t value = 0;
        const auto& text = it->second;
        const auto [ptr, ec] = std::from_chars(
            text.data(), text.data() + text.size(), value
        );
        if (ec != std::errc{} || ptr != text.data() + text.size() ||
            (!allow_zero && value == 0)) {
            return std::unexpected(std::format("Invalid '{}' parameter", name));
        }

        return value;
    }


    std::pair<sung::Path, sung::Path> split_namespace(const sung::Path& p) {
        sung::Path namespace_path;
        sung::Path rest_path;

        for (auto x : p) {
            if (namespace_path.empty()) {
                namespace_path = x;
            } else {
                rest_path /= x;
            }
        }

        return { namespace_path, rest_path };
    }

    const char* determine_mime(const sung::Path& file_path) {
        if (const auto info = refimg::get_simple_img_info(file_path))
            return info->mime_type_;

        const auto ext = file_path.extension().string();
        if (ext == ".jpg" || ext == ".jpeg")
            return "image/jpeg";
        if (ext == ".png")
            return "image/png";
        if (ext == ".webp")
            return "image/webp";
        if (ext == ".gif")
            return "image/gif";
        if (ext == ".avif")
            return "image/avif";
        if (ext == ".heic")
            return "image/heic";

        return "application/octet-stream";
    }

    bool serve_file_streaming(
        const sung::Path& path, const char* mime, HttpRes& res
    ) {
        std::error_code ec;
        const auto size = sung::fs::file_size(path, ec);
        if (ec)
            return false;

        auto ifs = std::make_shared<std::ifstream>(path, std::ios::binary);
        if (!ifs->is_open())
            return false;

        // Good caching defaults for derived assets (thumbs)
        res.set_header("Cache-Control", "public, max-age=31536000, immutable");
        res.set_header("X-Content-Type-Options", "nosniff");

        // Stream file content
        res.set_content_provider(
            size,
            mime,
            [ifs](
                size_t offset, size_t length, httplib::DataSink& sink
            ) mutable {
                // Seek
                ifs->clear();  // clear eof/fail flags before seeking
                ifs->seekg(static_cast<std::streamoff>(offset), std::ios::beg);
                if (!(*ifs))
                    return false;

                // Read chunk
                std::string buf;
                buf.resize(length);

                ifs->read(buf.data(), static_cast<std::streamsize>(length));
                const auto got = static_cast<size_t>(ifs->gcount());

                if (got > 0)
                    sink.write(buf.data(), got);

                // If we read less than requested, it's only OK if we hit EOF
                return got == length || ifs->eof();
            },
            [ifs](bool success) mutable {
                // shared_ptr keeps stream alive until httplib is done
                // explicit close is optional
                if (ifs->is_open())
                    ifs->close();
            }
        );

        return true;
    }

    std::unique_ptr<httplib::Server> create_server(
        sung::ServerConfigManager& server_configs
    ) {
        const auto svrcfg = server_configs.get();

        if (svrcfg->tls_keyfile_.empty() || svrcfg->tls_certfile_.empty()) {
            return std::make_unique<httplib::Server>();
        }

        return std::make_unique<httplib::SSLServer>(
            svrcfg->tls_certfile_.c_str(), svrcfg->tls_keyfile_.c_str()
        );
    }

    bool is_https_server(const httplib::Server& server) {
        return dynamic_cast<const httplib::SSLServer*>(&server) != nullptr;
    }


    class PowerRequestTask : public sung::ITask {

    public:
        void run() override { power_gate_.check(); }

        sung::GatedPowerRequest& get() { return power_gate_; }

    private:
        sung::GatedPowerRequest power_gate_;
    };

}  // namespace


int main() {
    sung::init_logging();

    sung::ServerConfigManager server_configs{ "server_configs.json" };
    if (!server_configs.is_ready()) {
        std::println("Cannot initialize server configs. Exiting.");
        return 1;
    }
    // Relative log directories resolve against the working directory.
    // Reapplied after each config reload; unchanged settings are a no-op.
    const auto apply_log_settings = [&server_configs]() {
        const auto configs = server_configs.get();
        sung::configure_log_file(
            sung::fromstr(configs->log_dir_), configs->log_retention_days_
        );
    };
    apply_log_settings();

    sung::ImageIndex image_index;
    image_index.initialize(server_configs.get());
    image_index.start_auto_refresh([&server_configs]() {
        return server_configs.get();
    });
    image_index.start_auto_tagging([&server_configs]() {
        return server_configs.get();
    });

    sung::TaskManager tasks;
    auto power_req = std::make_shared<::PowerRequestTask>();
    tasks.add_periodic_task(power_req, 3.0);

    tasks.add_periodic_task(
        [&server_configs, &apply_log_settings]() {
            server_configs.tick();
            apply_log_settings();
        },
        1
    );

    tasks.add_periodic_task(
        sung::create_img_walker_task(
            server_configs, power_req->get(), image_index
        ),
        sung::AVIF_ENCODE_TIME_INTERVAL
    );

    auto p_svr = ::create_server(server_configs);
    auto& svr = *p_svr;
    if (!svr.is_valid()) {
        std::println("SSLServer is not valid (check OpenSSL + cert/key files)");
        return 1;
    }

    // Serve static assets from ./dist
    if (svr.set_mount_point("/", "./dist")) {
        std::println("Serving static files from ./dist");
    } else {
        std::println("Warning: cannot serve static files from ./dist");
    }

    svr.Get("/api/images/list", [&](const HttpReq& req, HttpRes& res) {
        const sung::ScopedWakeLock wake_lock{ power_req->get() };

        const auto it_param_dir = req.params.find("dir");
        if (it_param_dir == req.params.end()) {
            res.status = 400;
            res.set_content("Missing 'dir' parameter", "text/plain");
            return;
        }
        auto& param_dir = it_param_dir->second;

        bool recursive = false;
        const auto it_param_recursive = req.params.find("recursive");
        if (it_param_recursive != req.params.end())
            recursive = it_param_recursive->second == "1";

        const auto it_param_query = req.params.find("query");
        std::string query;
        if (it_param_query != req.params.end())
            query = it_param_query->second;

        auto sort_order = sung::ImageSortOrder::date_desc;
        const auto it_param_sort = req.params.find("sort");
        if (it_param_sort != req.params.end()) {
            const auto parsed_sort_order = sung::parse_image_sort_order(
                it_param_sort->second
            );
            if (!parsed_sort_order) {
                res.status = 400;
                res.set_content(parsed_sort_order.error(), "text/plain");
                return;
            }
            sort_order = *parsed_sort_order;
        }

        const auto offset = ::parse_size_param(req, "offset", 0, true);
        if (!offset) {
            res.status = 400;
            res.set_content(offset.error(), "text/plain");
            return;
        }

        const auto parsed_limit = ::parse_size_param(
            req, "limit", ::DEFAULT_PAGE_SIZE, false
        );
        if (!parsed_limit) {
            res.status = 400;
            res.set_content(parsed_limit.error(), "text/plain");
            return;
        }
        const auto limit = std::min(*parsed_limit, ::MAX_PAGE_SIZE);

        std::string cursor;
        const auto it_param_cursor = req.params.find("cursor");
        if (it_param_cursor != req.params.end())
            cursor = it_param_cursor->second;
        if (!cursor.empty() && req.params.contains("offset") && *offset != 0) {
            res.status = 400;
            res.set_content(
                "'cursor' cannot be combined with a nonzero 'offset'",
                "text/plain"
            );
            return;
        }

        const auto svrcfg = server_configs.get();
        if (!param_dir.empty()) {
            const auto dir_path = sung::fromstr(param_dir);
            auto [namespace_path, rest_path] = ::split_namespace(dir_path);

            const auto binding = svrcfg->find_binding(namespace_path);
            if (!binding) {
                res.status = 400;
                res.set_content(
                    "Invalid namespace in 'dir' parameter", "text/plain"
                );
                return;
            }

            const auto& local_dir = binding->local_dir_;
            const auto full_path = sung::concat_path_safely(
                local_dir, rest_path
            );
            if (!full_path) {
                res.status = 400;
                res.set_content(
                    "Invalid path in 'dir' parameter", "text/plain"
                );
                return;
            }
        }

        bool avif_only = false;
        const auto it_param_avif_only = req.params.find("avif_only");
        if (it_param_avif_only != req.params.end())
            avif_only = it_param_avif_only->second == "1";

        const auto index_generation = image_index.generation();
        sung::ImageListResponse response = image_index.query(
            sung::fromstr(param_dir), query, recursive, sort_order, avif_only
        );

        nlohmann::json json_data;
        if (cursor.empty()) {
            json_data = response.make_json(*offset, limit);
        } else {
            const auto cursor_response = response.make_json(cursor, limit);
            if (!cursor_response) {
                res.status = 400;
                res.set_content(cursor_response.error(), "text/plain");
                return;
            }
            json_data = *cursor_response;
        }
        // Visits refresh the selected folder (or subtree). Passive result
        // reads use visit=0; the gallery sends separate periodic visits.
        if (!req.has_param("visit") || req.get_param_value("visit") != "0")
            image_index.visit_page(
                sung::fromstr(param_dir), json_data, recursive
            );
        json_data["unscannedFolderCount"] =
            recursive ? image_index.unscanned_folders(sung::fromstr(param_dir))
                      : 0;
        json_data["indexGeneration"] = index_generation;
        const auto json_str = json_data.dump();
        res.status = 200;
        res.set_content(json_str, "application/json");
        return;
    });

    svr.Get("/api/images/index/status", [&](const HttpReq&, HttpRes& res) {
        res.set_header("Cache-Control", "no-store");
        res.set_content(
            nlohmann::json{ { "state", image_index.initial_refresh_state() },
                            { "generation", image_index.generation() } }
                .dump(),
            "application/json"
        );
    });

    svr.Post("/api/images/index/refresh", [&](const HttpReq&, HttpRes& res) {
        const sung::ScopedWakeLock wake_lock{ power_req->get() };
        const auto stats = image_index.refresh(server_configs.get());
        res.status = 200;
        res.set_content(stats.make_json().dump(), "application/json");
    });

    svr.Get("/api/images/details", [&](const HttpReq& req, HttpRes& res) {
        const sung::ScopedWakeLock wake_lock{ power_req->get() };

        const auto it_param_path = req.params.find("path");
        if (it_param_path == req.params.end()) {
            res.status = 400;
            res.set_content("Missing 'path' parameter", "text/plain");
            return;
        }

        auto param_path = it_param_path->second;
        if (param_path.starts_with("/img/")) {
            param_path = param_path.substr(5);
        }

        const auto svrcfg = server_configs.get();
        const auto full_path = svrcfg->resolve_paths(sung::fromstr(param_path));
        if (!full_path) {
            res.status = 400;
            res.set_content(full_path.error(), "text/plain");
            return;
        }

        const auto response = sung::make_img_detail_response();
        const auto err = response->fetch_img(*full_path);
        if (!err) {
            res.status = 400;
            res.set_content(
                "Error fetching image details: " + err.error(), "text/plain"
            );
            return;
        }

        auto json_data = response->make_json();
        if (const auto tag_analysis = image_index.tag_analysis(*full_path))
            json_data["tagAnalysis"] = *tag_analysis;
        const auto json_str = json_data.dump();
        res.status = 200;
        res.set_content(json_str, "application/json");
        return;
    });

    svr.Get("/api/images/download", [&](const HttpReq& req, HttpRes& res) {
        const sung::ScopedWakeLock wake_lock{ power_req->get() };

        const auto it_param_path = req.params.find("path");
        if (it_param_path == req.params.end()) {
            res.status = 400;
            res.set_content("Missing 'path' parameter", "text/plain");
            return;
        }

        auto param_path = it_param_path->second;
        if (param_path.starts_with("/img/"))
            param_path = param_path.substr(5);

        const auto requested_path = sung::fromstr(param_path);
        const auto [namespace_path, rest_path] = ::split_namespace(
            requested_path
        );
        const auto svrcfg = server_configs.get();
        const auto binding = svrcfg->find_binding(namespace_path);
        if (!binding) {
            res.status = 400;
            res.set_content(
                "Invalid namespace in 'path' parameter", "text/plain"
            );
            return;
        }

        const auto& local_dir = binding->local_dir_;
        const auto full_path = sung::concat_path_safely(local_dir, rest_path);
        if (!full_path) {
            res.status = 400;
            res.set_content("Invalid 'path' parameter", "text/plain");
            return;
        }
        const auto source_path = sung::select_source_image_path(*full_path);

        if (!source_path) {
            res.status = 404;
            res.set_content("Source image not found", "text/plain");
            return;
        }

        const auto mime = ::determine_mime(*source_path);
        if (::serve_file_streaming(*source_path, mime, res)) {
            res.set_header(
                "Content-Disposition",
                sung::make_image_attachment_header(*source_path)
            );
            res.status = 200;
            return;
        }

        res.status = 404;
        res.set_content("Source image not found", "text/plain");
    });

    svr.Delete("/api/images/delete", [&](const HttpReq& req, HttpRes& res) {
        const sung::ScopedWakeLock wake_lock{ power_req->get() };

        const auto it_param_path = req.params.find("path");
        if (it_param_path == req.params.end()) {
            res.status = 400;
            res.set_content("Missing 'path' parameter", "text/plain");
            return;
        }

        auto api_path = it_param_path->second;
        auto param_path = api_path;
        if (param_path.starts_with("/img/")) {
            param_path = param_path.substr(5);
        } else {
            api_path = "/img/" + api_path;
        }

        const auto [namespace_path, rest_path] = ::split_namespace(
            sung::fromstr(param_path)
        );
        const auto svrcfg = server_configs.get();
        const auto binding = svrcfg->find_binding(namespace_path);
        if (!binding) {
            res.status = 400;
            res.set_content(
                "Invalid namespace in 'path' parameter", "text/plain"
            );
            return;
        }

        const auto& local_dir = binding->local_dir_;
        const auto full_path = sung::concat_path_safely(local_dir, rest_path);
        if (!full_path) {
            res.status = 400;
            res.set_content("Invalid 'path' parameter", "text/plain");
            return;
        }

        const auto deleted = sung::delete_image_files(local_dir, *full_path);
        if (!deleted) {
            using Kind = sung::DeleteImageFailure::Kind;
            const auto& failure = deleted.error();
            switch (failure.kind_) {
                case Kind::invalid_target:
                    res.status = 400;
                    break;
                case Kind::not_found:
                    res.status = 404;
                    break;
                case Kind::remove_failed:
                    res.status = 500;
                    break;
            }
            std::println(
                stderr, "Delete failed for {}: {}", api_path, failure.message_
            );
            res.set_content(failure.message_, "text/plain");
            return;
        }
        for (const auto& file_path : *deleted)
            std::println("Deleted file: {}", sung::tostr(file_path));

        // Only forget the image once every file is gone; otherwise its tag
        // analysis would be lost while a file remains on disk.
        const auto requested_api_path = sung::fromstr(api_path);
        const auto api_paths = sung::image_source_proxy_paths(
            requested_api_path
        );
        image_index.remove_api_path(sung::tostr(api_paths.source_));
        image_index.remove_api_path(sung::tostr(api_paths.proxy_));

        res.status = 200;
        res.set_content("File deleted", "text/plain");
    });

    svr.Get("/api/wake", [&](const HttpReq& req, HttpRes& res) {
        auto response = nlohmann::json::object();
        response["wake_on"] = power_req->get().is_active();
        response["idle_time"] = sung::get_idle_time();

        res.status = 200;
        res.set_content(response.dump(), "application/json");
        return;
    });

    svr.Get("/api/wakeup", [&](const HttpReq& req, HttpRes& res) {
        const sung::ScopedWakeLock wake_lock{ power_req->get() };
        auto response = nlohmann::json::object();
        response["wake_on"] = power_req->get().is_active();
        response["idle_time"] = sung::get_idle_time();

        res.status = 200;
        res.set_content(response.dump(), "application/json");
        return;
    });

    svr.Get(R"(/img/(.*))", [&](const HttpReq& req, HttpRes& res) {
        const sung::ScopedWakeLock wake_lock{ power_req->get() };

        const auto param_path = sung::fromstr(req.path.substr(5));
        const auto svrcfg = server_configs.get();
        const auto full_path = svrcfg->resolve_paths(param_path);
        if (!full_path) {
            res.status = 400;
            res.set_content(full_path.error(), "text/plain");
            return;
        }

        const auto mime = ::determine_mime(*full_path);

        if (serve_file_streaming(*full_path, mime, res)) {
            res.status = 200;
            return;
        }

        res.status = 404;
        res.set_content("Not found", "text/plain");
        return;
    });

    svr.Get("/health", [](const HttpReq&, HttpRes& res) {
        res.set_content("ok", "text/plain");
    });

    // SPA fallback: for any non-API GET that wasn't matched by a real file,
    // return index.html so the client-side router can handle it.
    svr.set_error_handler([&](const HttpReq& req, HttpRes& res) {
        using HandlerResponse = httplib::Server::HandlerResponse;

        sung::ScopedWakeLock wake_lock{ power_req->get() };

        // cpp-httplib invokes the error handler for every response with a
        // status >= 400, including malformed requests and errors returned
        // by successfully matched routes.
        if (req.method.empty() || req.path.empty()) {
            std::println(
                "Malformed request from {}:{} (status {})",
                req.remote_addr,
                req.remote_port,
                res.status
            );
            return HandlerResponse::Unhandled;
        }

        if (!req.matched_route.empty()) {
            std::println(
                "Request failed: {} {} matched {} (status {})",
                req.method,
                req.path,
                req.matched_route,
                res.status
            );
            return HandlerResponse::Unhandled;
        }

        if (res.status != 404) {
            std::println(
                "Request failed before routing: {} {} (status {})",
                req.method,
                req.path,
                res.status
            );
            return HandlerResponse::Unhandled;
        }

        if (req.method != "GET") {
            std::println(
                "Non-GET route not found: {} {}", req.method, req.path
            );
            return HandlerResponse::Unhandled;
        }
        if (req.path.rfind("/api/", 0) == 0 || req.path == "/api") {
            std::println("API route not found: {} {}", req.method, req.path);
            return HandlerResponse::Unhandled;
        }

        std::string html;
        if (sung::read_file("./dist/index.html", html)) {
            res.status = 200;
            res.set_content(std::move(html), "text/html; charset=utf-8");
        } else {
            res.status = 500;
            res.set_content("Internal Server Error", "text/plain");
        }
        return HandlerResponse::Handled;
    });

    {
        const auto svrcfg = server_configs.get();
        const auto http_type = ::is_https_server(svr) ? "https" : "http";
        const auto& host = svrcfg->server_host_;
        const auto& port = svrcfg->server_port_;
        const auto server_address =
            host.find(':') == std::string::npos
                ? std::format("{}://{}:{}", http_type, host, port)
                : std::format("{}://[{}]:{}", http_type, host, port);
        std::string server_error;
        svr.set_error_logger(
            [&server_error](const httplib::Error& error, const HttpReq*) {
                server_error = httplib::to_string(error);

#ifdef _WIN32
                const std::error_code socket_error{ WSAGetLastError(),
                                                    std::system_category() };
#else
                const std::error_code socket_error{ errno,
                                                    std::generic_category() };
#endif
                if (socket_error) {
                    server_error += std::format(
                        ": {} (OS error {})",
                        socket_error.message(),
                        socket_error.value()
                    );
                }
            }
        );

        std::println("Starting server at {}", server_address);
        if (svr.listen(host, port)) {
            std::println("Server stopped");
        } else {
            if (server_error.empty()) {
                server_error =
                    "check that the configured host is valid and the port is "
                    "available";
            }
            std::println(
                stderr,
                "Error starting server at {}: {}",
                server_address,
                server_error
            );
        }
    }

    return 0;
}
