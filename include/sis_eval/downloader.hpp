#pragma once

#include "sis_eval/catalog.hpp"
#include "sis_eval/config.hpp"
#include "sis_eval/http_client.hpp"
#include "sis_eval/time.hpp"

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace sis_eval::data {

struct DownloadedProduct {
    ProductKind kind = ProductKind::Broadcast;
    std::string filename;
    std::string source_catalog_url;
    std::string download_url;
    std::filesystem::path local_path;
    std::filesystem::path extracted_path;
    std::string status = "failed";
    std::string error;
    std::string content_type;
    std::string content_disposition;
    std::string sha256;
    std::string extracted_sha256;
    std::string extraction_status;
    std::string extraction_error;
    std::string time_coverage;
    std::uint64_t bytes = 0;
    std::uint64_t extracted_bytes = 0;
    std::uint64_t reported_size = 0;
    std::int64_t catalog_id = 0;
    int catalog_year = 0;
    int attempts = 0;
    bool cache_hit = false;
    bool extraction_cache_hit = false;
    bool valid = false;
};

struct ValidationResult {
    bool valid = false;
    std::string error;
};

class Downloader {
public:
    Downloader(const config::Config& config, const net::HttpClient& http);

    [[nodiscard]] ValidationResult validate_file(ProductKind kind, const std::filesystem::path& path) const;
    [[nodiscard]] DownloadedProduct download_candidate(const ProductCandidate& candidate,
                                                       const time::CivilDate& date) const;
    [[nodiscard]] std::filesystem::path destination_for(const ProductCandidate& candidate,
                                                         const time::CivilDate& date) const;
    [[nodiscard]] std::filesystem::path extracted_destination_for(const ProductCandidate& candidate,
                                                                const time::CivilDate& date) const;

private:
    const config::Config& config_;
    const net::HttpClient& http_;
};

}  // namespace sis_eval::data


