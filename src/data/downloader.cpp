#include "sis_eval/downloader.hpp"

#include "sis_eval/file_util.hpp"

#include <algorithm>
#include <cctype>
#include <regex>
#include <sstream>
#include <stdexcept>

namespace sis_eval::data {
namespace {

std::string lower(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(),
                   [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    return value;
}

std::string describe_coverage(const std::string& filename, const time::CivilDate& date) {
    static const std::regex long_date(R"((20[0-9]{2})([0-9]{3}))");
    static const std::regex duration(R"(_([0-9]{2})D_)", std::regex::icase);
    std::smatch match;
    if (std::regex_search(filename, match, long_date)) {
        const std::string start = match[1].str() + "-" + match[2].str();
        int days = 1;
        std::smatch duration_match;
        if (std::regex_search(filename, duration_match, duration)) {
            days = std::stoi(duration_match[1].str());
        }
        return start + "/" + std::to_string(days) + "D";
    }
    return time::year_doy_text(date) + "/configured_day";
}

bool is_html_like(const std::string& text) {
    const std::string prefix = lower(text.substr(0, std::min<std::size_t>(text.size(), 512)));
    return prefix.find("<html") != std::string::npos || prefix.find("<!doctype html") != std::string::npos;
}

}  // namespace

Downloader::Downloader(const config::Config& config, const net::HttpClient& http) : config_(config), http_(http) {}

std::filesystem::path Downloader::destination_for(const ProductCandidate& candidate,
                                                   const time::CivilDate& date) const {
    const std::filesystem::path root = candidate.kind == ProductKind::Broadcast ? config_.storage.broadcast_dir
                                                                                 : config_.storage.precise_dir;
    std::ostringstream doy;
    doy.width(3);
    doy.fill('0');
    doy << time::day_of_year(date);
    return root / std::to_string(date.year) / doy.str() / io::sanitize_filename(candidate.filename);
}

ValidationResult Downloader::validate_file(ProductKind kind, const std::filesystem::path& path) const {
    ValidationResult result;
    try {
        if (!std::filesystem::exists(path)) {
            result.error = "file does not exist: " + io::path_to_utf8(path);
            return result;
        }
        const std::uint64_t size = io::file_size(path);
        if (size == 0) {
            result.error = "file is empty";
            return result;
        }
        if (kind != ProductKind::Broadcast && size < config_.download.precise.min_candidate_size_bytes) {
            result.error = "file is smaller than the configured placeholder threshold";
            return result;
        }
        const auto bytes = io::read_maybe_gzip(path, 256U * 1024U * 1024U);
        if (bytes.empty()) {
            result.error = "file decompressed to zero bytes";
            return result;
        }
        const std::string text(reinterpret_cast<const char*>(bytes.data()), bytes.size());
        if (is_html_like(text)) {
            result.error = "file content is HTML rather than a navigation product";
            return result;
        }
        if (kind == ProductKind::Broadcast) {
            if (text.find("RINEX VERSION / TYPE") == std::string::npos ||
                text.find("NAVIGATION DATA") == std::string::npos ||
                text.find("4.00") == std::string::npos) {
                result.error = "broadcast file is not a RINEX 4 navigation file";
                return result;
            }
            const bool has_cnav1 = text.find("> EPH C") != std::string::npos &&
                                   text.find(" CNV1") != std::string::npos;
            const bool has_cnav2 = text.find("> EPH C") != std::string::npos &&
                                   text.find(" CNV2") != std::string::npos;
            const std::string required = config_.download.broadcast.message_type;
            if ((required == "CNV" && !has_cnav1 && !has_cnav2) ||
                (required == "CNV1" && !has_cnav1) || (required == "CNV2" && !has_cnav2)) {
                result.error = "broadcast file does not contain the configured BDS CNAV message type";
                return result;
            }
        } else if (kind == ProductKind::PreciseOrbit) {
            const std::size_t first = text.find_first_not_of(" \t\r\n");
            const std::string version = first == std::string::npos ? "" : text.substr(first, 2);
            if (version != "#a" && version != "#b" && version != "#c" && version != "#d") {
                result.error = "precise orbit file does not start with a supported SP3 header";
                return result;
            }
            if (text.find("%c") == std::string::npos ||
                (text.find("\nPC") == std::string::npos && text.find("\r\nPC") == std::string::npos)) {
                result.error = "SP3 file does not declare or contain BDS satellites";
                return result;
            }
        } else {
            if (text.find("RINEX VERSION / TYPE") == std::string::npos ||
                text.find("TIME SYSTEM ID") == std::string::npos) {
                result.error = "clock file is not a RINEX clock file";
                return result;
            }
            static const std::regex bds_clock(R"((?:\r?\n)(?:AS|AR) C[0-9]{2})");
            if (!std::regex_search(text, bds_clock)) {
                result.error = "clock file does not contain BDS clock records";
                return result;
            }
        }
        result.valid = true;
    } catch (const std::exception& error) {
        result.error = error.what();
    }
    return result;
}

std::filesystem::path Downloader::extracted_destination_for(const ProductCandidate& candidate,
                                                             const time::CivilDate& date) const {
    std::string plain_name = candidate.filename;
    if (plain_name.size() > 3 && lower(plain_name.substr(plain_name.size() - 3)) == ".gz") {
        plain_name.resize(plain_name.size() - 3);
    }
    std::ostringstream doy;
    doy.width(3);
    doy.fill('0');
    doy << time::day_of_year(date);
    const std::string category = candidate.kind == ProductKind::Broadcast ? "broadcast" : "precise";
    return config_.storage.processed_dir / std::to_string(date.year) / doy.str() / category /
           io::sanitize_filename(plain_name);
}

DownloadedProduct Downloader::download_candidate(const ProductCandidate& candidate,
                                                  const time::CivilDate& date) const {
    DownloadedProduct product;
    product.kind = candidate.kind;
    product.filename = candidate.filename;
    product.source_catalog_url = candidate.catalog_url;
    product.download_url = candidate.download_url;
    product.reported_size = candidate.reported_size;
    product.catalog_id = candidate.id;
    product.catalog_year = candidate.year;
    product.time_coverage = describe_coverage(candidate.filename, date);
    product.local_path = destination_for(candidate, date);
    product.extracted_path = extracted_destination_for(candidate, date);

    if (candidate.download_url.empty()) {
        product.error = "candidate has no resolved download URL";
        return product;
    }

    try {
        bool raw_ready = false;
        if (std::filesystem::exists(product.local_path)) {
            const ValidationResult validation = validate_file(candidate.kind, product.local_path);
            if (validation.valid) {
                raw_ready = true;
                product.cache_hit = true;
                product.bytes = io::file_size(product.local_path);
                product.sha256 = io::sha256_hex(product.local_path);
            } else {
                std::error_code remove_error;
                std::filesystem::remove(product.local_path, remove_error);
            }
        }

        if (!raw_ready) {
            io::ensure_directory(product.local_path.parent_path());
            const std::filesystem::path part = product.local_path.string() + ".part";
            const net::TransferResult transfer = http_.download_to_file(candidate.download_url, part);
            product.attempts = transfer.attempts;
            product.content_type = transfer.content_type;
            product.content_disposition = transfer.content_disposition;
            if (!transfer.ok) {
                product.error = transfer.error;
                std::error_code remove_error;
                std::filesystem::remove(part, remove_error);
                return product;
            }
            const ValidationResult validation = validate_file(candidate.kind, part);
            if (!validation.valid) {
                product.error = validation.error;
                std::error_code remove_error;
                std::filesystem::remove(part, remove_error);
                return product;
            }
            product.bytes = io::file_size(part);
            if (candidate.kind != ProductKind::Broadcast &&
                product.bytes < config_.download.precise.min_candidate_size_bytes) {
                product.error = "downloaded file is smaller than the configured placeholder threshold";
                std::error_code remove_error;
                std::filesystem::remove(part, remove_error);
                return product;
            }
            product.sha256 = io::sha256_hex(part);
            io::replace_file(part, product.local_path);
        }

        bool extracted_ready = false;
        if (std::filesystem::exists(product.extracted_path)) {
            const ValidationResult validation = validate_file(candidate.kind, product.extracted_path);
            if (validation.valid) {
                extracted_ready = true;
                product.extraction_cache_hit = true;
                product.extracted_bytes = io::file_size(product.extracted_path);
                product.extracted_sha256 = io::sha256_hex(product.extracted_path);
            } else {
                std::error_code remove_error;
                std::filesystem::remove(product.extracted_path, remove_error);
            }
        }

        if (!extracted_ready) {
            io::ensure_directory(product.extracted_path.parent_path());
            const std::filesystem::path extracted_part = product.extracted_path.string() + ".part";
            const io::MaterializeResult materialized =
                io::materialize_text_file(product.local_path, extracted_part, 512U * 1024U * 1024U);
            const ValidationResult validation = validate_file(candidate.kind, extracted_part);
            if (!validation.valid) {
                product.error = "extracted file validation failed: " + validation.error;
                product.extraction_status = "failed";
                product.extraction_error = product.error;
                std::error_code remove_error;
                std::filesystem::remove(extracted_part, remove_error);
                return product;
            }
            io::replace_file(extracted_part, product.extracted_path);
            product.extracted_bytes = materialized.bytes;
            product.extracted_sha256 = materialized.sha256;
            product.extraction_status = "extracted";
        } else {
            product.extraction_status = "cache_hit";
        }

        product.valid = true;
        product.status = product.cache_hit ? "cache_hit" : "success";
    } catch (const std::exception& error) {
        product.error = error.what();
        product.extraction_error = product.extraction_status.empty() ? error.what() : product.extraction_error;
        product.valid = false;
        product.status = "failed";
    }
    return product;
}
}  // namespace sis_eval::data





