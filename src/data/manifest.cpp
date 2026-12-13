#include "sis_eval/manifest.hpp"

#include "sis_eval/file_util.hpp"
#include "sis_eval/time.hpp"
#include "sis_eval/version.hpp"

#include <filesystem>
#include <sstream>

namespace sis_eval::data {
namespace {

std::string json_escape(const std::string& text) {
    std::ostringstream out;
    for (const unsigned char ch : text) {
        switch (ch) {
            case '"': out << "\\\""; break;
            case '\\': out << "\\\\"; break;
            case '\b': out << "\\b"; break;
            case '\f': out << "\\f"; break;
            case '\n': out << "\\n"; break;
            case '\r': out << "\\r"; break;
            case '\t': out << "\\t"; break;
            default:
                if (ch < 0x20) {
                    static constexpr char hex[] = "0123456789abcdef";
                    out << "\\u00" << hex[(ch >> 4U) & 0x0FU] << hex[ch & 0x0FU];
                } else {
                    out << static_cast<char>(ch);
                }
        }
    }
    return out.str();
}

std::string quoted(const std::string& text) {
    return "\"" + json_escape(text) + "\"";
}

std::string path_text(const std::filesystem::path& path) {
    if (path.empty()) {
        return {};
    }
    return io::relative_path_text(path);
}

}  // namespace

void write_manifest(const std::filesystem::path& path, const time::CivilDate& date, const std::string& run_id,
                    const CatalogDiscovery& discovery, const std::vector<DownloadedProduct>& products,
                    bool overall_success) {
    std::ostringstream out;
    out << "{\n";
    out << "  \"schema_version\": 1,\n";
    out << "  \"application\": " << quoted(std::string(kApplicationName)) << ",\n";
    out << "  \"application_version\": " << quoted(std::string(kApplicationVersion)) << ",\n";
    out << "  \"run_id\": " << quoted(run_id) << ",\n";
    out << "  \"generated_at_utc\": " << quoted(time::now_utc_iso8601()) << ",\n";
    out << "  \"status\": " << quoted(overall_success ? "success" : "failed") << ",\n";
    out << "  \"date_utc\": " << quoted(time::format_date(date)) << ",\n";
    out << "  \"doy\": " << time::day_of_year(date) << ",\n";
    out << "  \"discovery\": {\n";
    out << "    \"broadcast_catalog_url\": " << quoted(discovery.broadcast_catalog_url) << ",\n";
    out << "    \"precise_catalog_url\": " << quoted(discovery.precise_catalog_url) << ",\n";
    out << "    \"download_url_template\": " << quoted(discovery.download_url_template) << ",\n";
    out << "    \"evidence\": [";
    for (std::size_t i = 0; i < discovery.evidence.size(); ++i) {
        if (i != 0) out << ", ";
        out << quoted(discovery.evidence[i]);
    }
    out << "]\n";
    out << "  },\n";
    out << "  \"files\": [\n";
    for (std::size_t i = 0; i < products.size(); ++i) {
        const auto& product = products[i];
        out << "    {\n";
        out << "      \"product_type\": " << quoted(product_kind_name(product.kind)) << ",\n";
        out << "      \"filename\": " << quoted(product.filename) << ",\n";
        out << "      \"status\": " << quoted(product.valid ? product.status : "failed") << ",\n";
        out << "      \"valid\": " << (product.valid ? "true" : "false") << ",\n";
        out << "      \"error\": " << quoted(product.error) << ",\n";
        out << "      \"catalog_url\": " << quoted(product.source_catalog_url) << ",\n";
        out << "      \"actual_download_url\": " << quoted(product.download_url) << ",\n";
        out << "      \"local_path\": " << quoted(path_text(product.local_path)) << ",\n";
        out << "      \"extracted_path\": " << quoted(path_text(product.extracted_path)) << ",\n";
        out << "      \"bytes\": " << product.bytes << ",\n";
        out << "      \"reported_size_bytes\": " << product.reported_size << ",\n";
        out << "      \"sha256\": " << quoted(product.sha256) << ",\n";
        out << "      \"extracted_bytes\": " << product.extracted_bytes << ",\n";
        out << "      \"extracted_sha256\": " << quoted(product.extracted_sha256) << ",\n";
        out << "      \"extraction_status\": " << quoted(product.extraction_status) << ",\n";
        out << "      \"extraction_cache_hit\": " << (product.extraction_cache_hit ? "true" : "false") << ",\n";
        out << "      \"extraction_error\": " << quoted(product.extraction_error) << ",\n";
        out << "      \"downloaded_at_utc\": " << quoted(time::now_utc_iso8601()) << ",\n";
        out << "      \"cache_hit\": " << (product.cache_hit ? "true" : "false") << ",\n";
        out << "      \"attempts\": " << product.attempts << ",\n";
        out << "      \"time_coverage\": " << quoted(product.time_coverage) << ",\n";
        out << "      \"content_type\": " << quoted(product.content_type) << ",\n";
        out << "      \"content_disposition\": " << quoted(product.content_disposition) << ",\n";
        out << "      \"coordinate_frame\": \"not_inspected_in_module_1\"\n";
        out << "    }";
        if (i + 1 != products.size()) out << ',';
        out << '\n';
    }
    out << "  ]\n";
    out << "}\n";
    io::write_text(path, out.str());
}

}  // namespace sis_eval::data


