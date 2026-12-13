#include "sis_eval/module1.hpp"

#include "sis_eval/catalog.hpp"
#include "sis_eval/file_util.hpp"
#include "sis_eval/http_client.hpp"
#include "sis_eval/manifest.hpp"
#include "sis_eval/time.hpp"
#include "sis_eval/version.hpp"

#include <algorithm>
#include <atomic>
#include <filesystem>
#include <sstream>
#include <thread>
#include <vector>

#include <windows.h>

namespace sis_eval::app {
namespace {

std::string make_run_id() {
    std::string stamp = time::now_utc_iso8601();
    stamp.erase(std::remove_if(stamp.begin(), stamp.end(), [](char ch) {
                    return ch == '-' || ch == ':' || ch == 'T' || ch == 'Z';
                }), stamp.end());
    return stamp + "_" + std::to_string(GetCurrentProcessId()) + "_" + std::to_string(GetTickCount64());
}

std::string json_escape(const std::string& text) {
    std::string output;
    output.reserve(text.size());
    for (const char ch : text) {
        switch (ch) {
            case '"': output += "\\\""; break;
            case '\\': output += "\\\\"; break;
            case '\n': output += "\\n"; break;
            case '\r': output += "\\r"; break;
            case '\t': output += "\\t"; break;
            default: output += ch; break;
        }
    }
    return output;
}

std::string quote(const std::string& text) {
    return "\"" + json_escape(text) + "\"";
}

void write_run_metadata(const std::filesystem::path& path, const std::string& run_id,
                        const std::filesystem::path& config_path, const std::string& config_hash,
                        const std::vector<data::DownloadedProduct>& products, bool success) {
    std::ostringstream out;
    out << "{\n";
    out << "  \"run_id\": " << quote(run_id) << ",\n";
    out << "  \"application\": " << quote(std::string(kApplicationName)) << ",\n";
    out << "  \"application_version\": " << quote(std::string(kApplicationVersion)) << ",\n";
    out << "  \"module\": 1,\n";
    out << "  \"started_at_utc\": " << quote(time::now_utc_iso8601()) << ",\n";
    out << "  \"status\": " << quote(success ? "success" : "failed") << ",\n";
    out << "  \"config_source\": " << quote(io::relative_path_text(config_path)) << ",\n";
    out << "  \"config_snapshot\": \"config.yaml\",\n";
    out << "  \"config_sha256\": " << quote(config_hash) << ",\n";
    out << "  \"outputs\": [";
    bool first_output = true;
    for (const auto& product : products) {
        if (!first_output) out << ", ";
        out << quote(io::relative_path_text(product.local_path));
        first_output = false;
        if (!product.extracted_path.empty()) {
            out << ", " << quote(io::relative_path_text(product.extracted_path));
        }
    }
    out << "],\n";
    out << "  \"manifest\": \"manifest.json\"\n";
    out << "}\n";
    io::write_text(path, out.str());
}

data::DownloadedProduct failed_product(data::ProductKind kind, const std::string& error) {
    data::DownloadedProduct product;
    product.kind = kind;
    product.status = "failed";
    product.error = error;
    return product;
}

std::vector<data::DownloadedProduct> run_downloads(const config::Config& config, const net::HttpClient& http,
                                                   const data::CatalogService& catalog,
                                                   const data::CatalogDiscovery& discovery, logging::Logger& logger) {
    const auto broadcast_candidates = catalog.find_candidates(data::ProductKind::Broadcast, discovery);
    const auto orbit_candidates = catalog.find_candidates(data::ProductKind::PreciseOrbit, discovery);
    const auto clock_candidates = catalog.find_candidates(data::ProductKind::PreciseClock, discovery);
    logger.info("catalog candidates: broadcast=" + std::to_string(broadcast_candidates.size()) +
                ", precise_orbit=" + std::to_string(orbit_candidates.size()) +
                ", precise_clock=" + std::to_string(clock_candidates.size()));

    struct Task {
        std::vector<data::ProductCandidate> candidates;
        data::DownloadedProduct first_result;
        bool attempted = false;
    };
    std::vector<Task> tasks(3);
    tasks[0].candidates = broadcast_candidates;
    tasks[1].candidates = orbit_candidates;
    if (config.download.precise.include_clock) {
        tasks[2].candidates = clock_candidates;
    } else {
        logger.info("precise clock download disabled by download.precise.include_clock=false");
    }

    const data::Downloader downloader(config, http);
    const std::size_t worker_count = std::min<std::size_t>(
        static_cast<std::size_t>(std::max(1, config.source.concurrency)), tasks.size());
    std::atomic<std::size_t> next{0};
    std::vector<std::thread> workers;
    workers.reserve(worker_count);
    for (std::size_t worker = 0; worker < worker_count; ++worker) {
        workers.emplace_back([&]() {
            while (true) {
                const std::size_t index = next.fetch_add(1);
                if (index >= tasks.size()) {
                    break;
                }
                auto& task = tasks[index];
                if (task.candidates.empty()) {
                    continue;
                }
                task.attempted = true;
                task.first_result = downloader.download_candidate(task.candidates.front(), config.date.utc_date);
            }
        });
    }
    for (auto& worker : workers) {
        worker.join();
    }

    std::vector<data::DownloadedProduct> products;
    for (Task& task : tasks) {
        if (task.candidates.empty()) {
            continue;
        }
        data::DownloadedProduct selected = task.first_result;
        if (!task.attempted) {
            selected = failed_product(task.candidates.front().kind, "candidate was not attempted");
        }
        const std::size_t limit = std::min<std::size_t>(
            task.candidates.size(), static_cast<std::size_t>(config.download.max_candidates_per_product));
        for (std::size_t index = 1; index < limit && !selected.valid; ++index) {
            logger.warn("candidate failed for " + data::product_kind_name(task.candidates.front().kind) + ": " +
                        task.candidates[index - 1].filename + " -> " + selected.error);
            selected = downloader.download_candidate(task.candidates[index], config.date.utc_date);
        }
        if (selected.valid) {
            logger.info(data::product_kind_name(selected.kind) + " ready: " + selected.filename + " (" +
                        std::to_string(selected.bytes) + " compressed bytes, " +
                        (selected.cache_hit ? "cache hit" : "downloaded") + "; extracted " +
                        std::to_string(selected.extracted_bytes) + " bytes, " +
                        (selected.extraction_cache_hit ? "extraction cache hit" : "extracted") + ")");
        } else {
            logger.error(data::product_kind_name(selected.kind) + " unavailable: " + selected.error);
        }
        products.push_back(std::move(selected));
    }
    return products;
}

}  // namespace

Module1Result run_module1(const config::Config& config, const std::filesystem::path& config_path,
                          logging::Logger& logger) {
    Module1Result result;
    result.run_id = make_run_id();
    result.run_dir = config.storage.output_dir / "runs" / result.run_id;
    io::ensure_directory(result.run_dir);
    logger.set_file(result.run_dir / "module1.log");

    std::vector<data::DownloadedProduct> products;
    data::CatalogDiscovery discovery;
    try {
        logger.info("starting module 1; run_id=" + result.run_id);
        logger.info("UTC date=" + time::format_date(config.date.utc_date) +
                    ", DOY=" + std::to_string(time::day_of_year(config.date.utc_date)));
        const auto scales = config::make_time_converter(config.time).scales_from_utc(
            time::CivilDateTime{config.date.utc_date, 0, 0, 0.0});
        logger.info("midnight BDT week/sow=" + std::to_string(scales.bdt.week) + "/" +
                    std::to_string(scales.bdt.sow) + ", GPST week/sow=" + std::to_string(scales.gpst.week) + "/" +
                    std::to_string(scales.gpst.sow));

        const std::filesystem::path snapshot = result.run_dir / "config.yaml";
        std::error_code copy_error;
        std::filesystem::copy_file(config_path, snapshot, std::filesystem::copy_options::overwrite_existing, copy_error);
        if (copy_error) {
            throw std::runtime_error("cannot snapshot config: " + copy_error.message());
        }
        const std::string config_hash = io::sha256_hex(config_path);

        net::HttpClient http(config.source);
        data::CatalogService catalog(config, http);
        discovery = catalog.discover();
        logger.info("broadcast catalog URL: " + discovery.broadcast_catalog_url);
        logger.info("precise catalog URL: " + discovery.precise_catalog_url);
        logger.info("download URL template: " + discovery.download_url_template);

        products = run_downloads(config, http, catalog, discovery, logger);
        const auto find_product = [&](data::ProductKind kind) -> const data::DownloadedProduct* {
            const auto it = std::find_if(products.begin(), products.end(), [&](const auto& product) {
                return product.kind == kind;
            });
            return it == products.end() ? nullptr : &*it;
        };
        const auto* broadcast = find_product(data::ProductKind::Broadcast);
        const auto* orbit = find_product(data::ProductKind::PreciseOrbit);
        const auto* clock = find_product(data::ProductKind::PreciseClock);
        result.success = broadcast != nullptr && broadcast->valid && orbit != nullptr && orbit->valid;
        if (config.download.precise.include_clock && (clock == nullptr || !clock->valid)) {
            logger.warn("precise clock product is unavailable; module 3 must use orbit_only IURE unless a CLK file is supplied");
        }

        result.manifest_path = config.storage.manifest_dir / (time::year_doy_text(config.date.utc_date) + ".json");
        data::write_manifest(result.manifest_path, config.date.utc_date, result.run_id, discovery, products, result.success);
        std::error_code manifest_copy_error;
        std::filesystem::copy_file(result.manifest_path, result.run_dir / "manifest.json",
                                   std::filesystem::copy_options::overwrite_existing, manifest_copy_error);
        write_run_metadata(result.run_dir / "run.json", result.run_id, config_path, config_hash, products,
                           result.success);
        result.products = products;
        if (result.success) {
            logger.info("module 1 completed successfully; manifest=" + io::path_to_utf8(result.manifest_path));
        } else {
            logger.error("module 1 failed because a required broadcast or precise orbit product is unavailable");
        }
    } catch (const std::exception& error) {
        logger.error(std::string("module 1 exception: ") + error.what());
        result.success = false;
        try {
            result.manifest_path = config.storage.manifest_dir / (time::year_doy_text(config.date.utc_date) + ".json");
            data::write_manifest(result.manifest_path, config.date.utc_date, result.run_id, discovery, products, false);
            write_run_metadata(result.run_dir / "run.json", result.run_id, config_path, "", products, false);
        } catch (const std::exception& manifest_error) {
            logger.error(std::string("failed to write failure manifest: ") + manifest_error.what());
        }
        result.products = products;
    }
    return result;
}

}  // namespace sis_eval::app


