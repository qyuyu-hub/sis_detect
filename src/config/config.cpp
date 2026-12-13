#include "sis_eval/config.hpp"

#include "sis_eval/yaml.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <set>
#include <stdexcept>

namespace sis_eval::config {
namespace {

std::string lower(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    return text;
}

std::string upper(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char ch) { return static_cast<char>(std::toupper(ch)); });
    return text;
}

const yaml::Node& field(const yaml::Node& parent, std::string_view key, std::string_view context) {
    return parent.require(key, std::string(context));
}

std::string string_field(const yaml::Node& parent, std::string_view key, const std::string& context) {
    return field(parent, key, context).as_string(context + "." + std::string(key));
}

std::string scalar_string(const yaml::Node& node, const std::string& context) {
    if (node.kind == yaml::Node::Kind::String) {
        return node.string_value;
    }
    if (node.kind == yaml::Node::Kind::Integer) {
        return std::to_string(node.integer_value);
    }
    return node.as_string(context);
}

int optional_int_field(const yaml::Node& parent, std::string_view key, int default_value, const std::string& context) {
    const yaml::Node* node = parent.find(key);
    if (node == nullptr) return default_value;
    return static_cast<int>(node->as_int(context + "." + std::string(key)));
}

double optional_number_field(const yaml::Node& parent, std::string_view key, double default_value,
                             const std::string& context) {
    const yaml::Node* node = parent.find(key);
    if (node == nullptr) return default_value;
    return node->as_number(context + "." + std::string(key));
}

bool optional_bool_field(const yaml::Node& parent, std::string_view key, bool default_value,
                         const std::string& context) {
    const yaml::Node* node = parent.find(key);
    if (node == nullptr) return default_value;
    return node->as_bool(context + "." + std::string(key));
}

std::string optional_string_field(const yaml::Node& parent, std::string_view key, const std::string& default_value,
                                 const std::string& context) {
    const yaml::Node* node = parent.find(key);
    if (node == nullptr) return default_value;
    return node->as_string(context + "." + std::string(key));
}

std::vector<std::string> string_list(const yaml::Node& parent, std::string_view key, const std::string& context) {
    const std::string path = context + "." + std::string(key);
    std::vector<std::string> values;
    for (const auto& item : field(parent, key, context).as_sequence(path)) {
        values.push_back(item.as_string(path));
    }
    return values;
}

bool is_relative_path(const std::filesystem::path& path) {
    return !path.empty() && !path.is_absolute();
}

void require_relative(const std::filesystem::path& path, const std::string& context) {
    if (!is_relative_path(path)) {
        throw std::runtime_error(context + " must be a relative path, got: " + path.string());
    }
}

bool known_value(const std::string& value, const std::initializer_list<std::string_view>& allowed) {
    return std::any_of(allowed.begin(), allowed.end(), [&](std::string_view item) { return value == item; });
}

}  // namespace

Config load_config(const std::filesystem::path& path) {
    const yaml::Node root = yaml::parse_file(path);
    Config config;

    const auto& project = field(root, "project", "config");
    config.project.module = scalar_string(project.require("module", "project"), "project.module");
    config.project.log_level = lower(string_field(project, "log_level", "project"));
    if (!known_value(config.project.module, {"1", "2", "3", "all", "batch", "spp"})) {
        throw std::runtime_error("project.module must be one of 1, 2, 3, all, batch, spp");
    }
    if (!known_value(config.project.log_level, {"trace", "debug", "info", "warn", "error"})) {
        throw std::runtime_error("project.log_level must be trace, debug, info, warn, or error");
    }

    const auto& source = field(root, "source", "config");
    config.source.base_url = string_field(source, "base_url", "source");
    config.source.allowed_protocols = string_list(source, "allowed_protocols", "source");
    config.source.request_timeout_sec = static_cast<int>(field(source, "request_timeout_sec", "source").as_int("source.request_timeout_sec"));
    config.source.retries = static_cast<int>(field(source, "retries", "source").as_int("source.retries"));
    config.source.concurrency = static_cast<int>(field(source, "concurrency", "source").as_int("source.concurrency"));
    config.source.user_agent = string_field(source, "user_agent", "source");
    config.source.verify_tls = field(source, "verify_tls", "source").as_bool("source.verify_tls");
    config.source.max_redirects = static_cast<int>(field(source, "max_redirects", "source").as_int("source.max_redirects"));
    if (config.source.base_url.empty()) {
        throw std::runtime_error("source.base_url must not be empty");
    }
    if (config.source.request_timeout_sec <= 0 || config.source.request_timeout_sec > 600) {
        throw std::runtime_error("source.request_timeout_sec must be in 1..600");
    }
    if (config.source.retries < 0 || config.source.retries > 20) {
        throw std::runtime_error("source.retries must be in 0..20");
    }
    if (config.source.concurrency < 1 || config.source.concurrency > 32) {
        throw std::runtime_error("source.concurrency must be in 1..32");
    }
    if (config.source.max_redirects < 1 || config.source.max_redirects > 50) {
        throw std::runtime_error("source.max_redirects must be in 1..50");
    }
    if (config.source.user_agent.empty()) {
        throw std::runtime_error("source.user_agent must not be empty");
    }
    if (config.source.allowed_protocols.empty()) {
        throw std::runtime_error("source.allowed_protocols must not be empty");
    }
    for (const auto& protocol : config.source.allowed_protocols) {
        if (!known_value(lower(protocol), {"http", "https", "ftp", "file"})) {
            throw std::runtime_error("unsupported protocol in source.allowed_protocols: " + protocol);
        }
    }

    const auto& date = field(root, "date", "config");
    config.date.utc_date = time::parse_date(string_field(date, "utc_date", "date"), "date.utc_date");
    config.date.start_utc = string_field(date, "start_utc", "date");
    config.date.end_utc = string_field(date, "end_utc", "date");
    if (!config.date.start_utc.empty() && config.date.start_utc.size() < 19) {
        throw std::runtime_error("date.start_utc must be empty or ISO-8601 UTC");
    }
    if (!config.date.end_utc.empty() && config.date.end_utc.size() < 19) {
        throw std::runtime_error("date.end_utc must be empty or ISO-8601 UTC");
    }

    const auto& satellite = field(root, "satellite", "config");
    config.satellite.prn = string_field(satellite, "prn", "satellite");
    config.satellite.prn_filter = string_list(satellite, "prn_filter", "satellite");
    auto validate_prn = [](const std::string& prn, const std::string& context) {
        if (prn.size() != 3 || prn[0] != 'C' || !std::isdigit(static_cast<unsigned char>(prn[1])) ||
            !std::isdigit(static_cast<unsigned char>(prn[2]))) {
            throw std::runtime_error(context + " must be a BDS PRN such as C30");
        }
    };
    validate_prn(config.satellite.prn, "satellite.prn");
    for (const auto& prn : config.satellite.prn_filter) {
        validate_prn(prn, "satellite.prn_filter item");
    }

    const auto& download = field(root, "download", "config");
    config.download.download_url_template = string_field(download, "download_url_template", "download");
    config.download.max_candidates_per_product =
        static_cast<int>(field(download, "max_candidates_per_product", "download").as_int("download.max_candidates_per_product"));
    if (config.download.max_candidates_per_product < 1 || config.download.max_candidates_per_product > 50) {
        throw std::runtime_error("download.max_candidates_per_product must be in 1..50");
    }

    const auto& broadcast = field(download, "broadcast", "download");
    config.download.broadcast.index_url = string_field(broadcast, "index_url", "download.broadcast");
    config.download.broadcast.direct_url = string_field(broadcast, "direct_url", "download.broadcast");
    config.download.broadcast.message_type = string_field(broadcast, "message_type", "download.broadcast");
    config.download.broadcast.product_keywords = string_list(broadcast, "product_keywords", "download.broadcast");
    config.download.broadcast.candidate_priority = string_list(broadcast, "candidate_priority", "download.broadcast");
    config.download.broadcast.extensions = string_list(broadcast, "extensions", "download.broadcast");
    if (!known_value(config.download.broadcast.message_type, {"CNV1", "CNV2"})) {
        throw std::runtime_error("download.broadcast.message_type must be CNV1 or CNV2");
    }
    if (config.download.broadcast.product_keywords.empty() || config.download.broadcast.extensions.empty()) {
        throw std::runtime_error("download.broadcast product_keywords and extensions must not be empty");
    }

    const auto& precise = field(download, "precise", "download");
    config.download.precise.index_url = string_field(precise, "index_url", "download.precise");
    config.download.precise.orbit_direct_url = string_field(precise, "orbit_direct_url", "download.precise");
    config.download.precise.clock_direct_url = string_field(precise, "clock_direct_url", "download.precise");
    config.download.precise.product_keywords = string_list(precise, "product_keywords", "download.precise");
    config.download.precise.orbit_candidate_priority = string_list(precise, "orbit_candidate_priority", "download.precise");
    config.download.precise.clock_candidate_priority = string_list(precise, "clock_candidate_priority", "download.precise");
    config.download.precise.orbit_extensions = string_list(precise, "orbit_extensions", "download.precise");
    config.download.precise.clock_extensions = string_list(precise, "clock_extensions", "download.precise");
    config.download.precise.min_candidate_size_bytes =
        static_cast<std::uint64_t>(field(precise, "min_candidate_size_bytes", "download.precise").as_int("download.precise.min_candidate_size_bytes"));
    config.download.precise.include_clock =
        optional_bool_field(precise, "include_clock", true, "download.precise");
    if (config.download.precise.product_keywords.empty() || config.download.precise.orbit_extensions.empty() ||
        config.download.precise.clock_extensions.empty()) {
        throw std::runtime_error("download.precise product_keywords and extensions must not be empty");
    }
    if (config.download.precise.min_candidate_size_bytes < 1) {
        throw std::runtime_error("download.precise.min_candidate_size_bytes must be positive");
    }

    const auto& storage = field(root, "storage", "config");
    config.storage.data_dir = string_field(storage, "data_dir", "storage");
    config.storage.broadcast_dir = string_field(storage, "broadcast_dir", "storage");
    config.storage.precise_dir = string_field(storage, "precise_dir", "storage");
    config.storage.observation_dir = string_field(storage, "observation_dir", "storage");
    config.storage.processed_dir = string_field(storage, "processed_dir", "storage");
    config.storage.station_dir = string_field(storage, "station_dir", "storage");
    config.storage.manifest_dir = string_field(storage, "manifest_dir", "storage");
    config.storage.output_dir = string_field(storage, "output_dir", "storage");
    require_relative(config.storage.data_dir, "storage.data_dir");
    require_relative(config.storage.broadcast_dir, "storage.broadcast_dir");
    require_relative(config.storage.precise_dir, "storage.precise_dir");
    require_relative(config.storage.observation_dir, "storage.observation_dir");
    require_relative(config.storage.processed_dir, "storage.processed_dir");
    require_relative(config.storage.station_dir, "storage.station_dir");
    require_relative(config.storage.manifest_dir, "storage.manifest_dir");
    require_relative(config.storage.output_dir, "storage.output_dir");

    const auto& time = field(root, "time", "config");
    config.time.internal_scale = string_field(time, "internal_scale", "time");
    config.time.precise_product_scale = string_field(time, "precise_product_scale", "time");
    config.time.bdt_gpst_offset_sec = field(time, "bdt_gpst_offset_sec", "time").as_number("time.bdt_gpst_offset_sec");
    config.time.tai_minus_gps_seconds = field(time, "tai_minus_gps_seconds", "time").as_number("time.tai_minus_gps_seconds");
    config.time.bdt_epoch_tai_minus_utc_seconds =
        field(time, "bdt_epoch_tai_minus_utc_seconds", "time").as_number("time.bdt_epoch_tai_minus_utc_seconds");
    for (const auto& [key, value] : field(time, "leap_seconds_table", "time").as_mapping("time.leap_seconds_table")) {
        (void)time::parse_date(key, "time.leap_seconds_table key");
        config.time.leap_seconds_table[key] = static_cast<int>(value.as_int("time.leap_seconds_table value"));
    }
    if (!known_value(config.time.internal_scale, {"BDT", "GPST", "UTC"})) {
        throw std::runtime_error("time.internal_scale must be BDT, GPST, or UTC");
    }
    if (!known_value(config.time.precise_product_scale, {"auto", "BDT", "GPST", "UTC"})) {
        throw std::runtime_error("time.precise_product_scale must be auto, BDT, GPST, or UTC");
    }

    const auto& coordinates = field(root, "coordinates", "config");
    config.coordinates.frame = string_field(coordinates, "frame", "coordinates");
    config.coordinates.apply_helmert = field(coordinates, "apply_helmert", "coordinates").as_bool("coordinates.apply_helmert");
    config.coordinates.helmert_params.clear();
    for (const auto& value : field(coordinates, "helmert_params", "coordinates").as_sequence("coordinates.helmert_params")) {
        config.coordinates.helmert_params.push_back(value.as_number("coordinates.helmert_params item"));
    }
    if (config.coordinates.frame != "ECEF") {
        throw std::runtime_error("coordinates.frame must be ECEF");
    }
    if (config.coordinates.helmert_params.size() != 7) {
        throw std::runtime_error("coordinates.helmert_params must contain exactly 7 numbers");
    }

    const auto& processing = field(root, "processing", "config");
    config.processing.sign_convention = string_field(processing, "sign_convention", "processing");
    config.processing.sample_interval_sec =
        static_cast<int>(field(processing, "sample_interval_sec", "processing").as_int("processing.sample_interval_sec"));
    config.processing.max_broadcast_age_sec =
        optional_int_field(processing, "max_broadcast_age_sec", 7200, "processing");
    config.processing.precise_interpolation = lower(string_field(processing, "precise_interpolation", "processing"));
    config.processing.interpolation_order =
        optional_int_field(processing, "interpolation_order", 8, "processing");
    config.processing.max_interpolation_gap_sec =
        field(processing, "max_interpolation_gap_sec", "processing").as_number("processing.max_interpolation_gap_sec");
    config.processing.sisai_threshold_factor =
        optional_number_field(processing, "sisai_threshold_factor", 4.42, "processing");
    config.processing.sisa_oc1_constant_n =
        optional_int_field(processing, "sisa_oc1_constant_n", 10, "processing");
    if (config.processing.sign_convention != "broadcast_minus_precise") {
        throw std::runtime_error("processing.sign_convention must be broadcast_minus_precise");
    }
    if (config.processing.sample_interval_sec < 0) {
        throw std::runtime_error("processing.sample_interval_sec must be non-negative");
    }
    if (config.processing.max_broadcast_age_sec <= 0) {
        throw std::runtime_error("processing.max_broadcast_age_sec must be positive");
    }
    if (!known_value(config.processing.precise_interpolation, {"lagrange", "chebyshev"})) {
        throw std::runtime_error("processing.precise_interpolation must be lagrange or chebyshev");
    }
    if (config.processing.interpolation_order < 4 || config.processing.interpolation_order > 16) {
        throw std::runtime_error("processing.interpolation_order must be in 4..16");
    }
    if (config.processing.max_interpolation_gap_sec <= 0.0) {
        throw std::runtime_error("processing.max_interpolation_gap_sec must be positive");
    }
    if (config.processing.sisai_threshold_factor <= 0.0) {
        throw std::runtime_error("processing.sisai_threshold_factor must be positive");
    }
    if (config.processing.sisa_oc1_constant_n < 1 || config.processing.sisa_oc1_constant_n > 14) {
        throw std::runtime_error("processing.sisa_oc1_constant_n must be in 1..14");
    }

    const auto& station = field(root, "station", "config");
    config.station.list_url = string_field(station, "list_url", "station");
    config.station.observation_index_url = string_field(station, "observation_index_url", "station");
    config.station.observation_file_type = lower(string_field(station, "observation_file_type", "station"));
    config.station.require_bds_capability = field(station, "require_bds_capability", "station").as_bool("station.require_bds_capability");
    config.station.min_elevation_deg = field(station, "min_elevation_deg", "station").as_number("station.min_elevation_deg");
    config.station.min_station_count = static_cast<int>(field(station, "min_station_count", "station").as_int("station.min_station_count"));
    config.station.max_station_count = static_cast<int>(field(station, "max_station_count", "station").as_int("station.max_station_count"));
    config.station.metadata_fallback_file = string_field(station, "metadata_fallback_file", "station");
    if (const yaml::Node* spp = station.find("spp")) {
        config.station.spp.enabled = optional_bool_field(*spp, "enabled", true, "station.spp");
        config.station.spp.source = lower(optional_string_field(*spp, "source", "cached", "station.spp"));
        if (const yaml::Node* layers = spp->find("event_layers")) {
            config.station.spp.event_layers.clear();
            for (const auto& value : layers->as_sequence("station.spp.event_layers")) {
                config.station.spp.event_layers.push_back(
                    lower(value.as_string("station.spp.event_layers item")));
            }
        }
        config.station.spp.visibility_interval_sec =
            optional_int_field(*spp, "visibility_interval_sec", 60, "station.spp");
        config.station.spp.event_padding_sec =
            optional_int_field(*spp, "event_padding_sec", 60, "station.spp");
        config.station.spp.event_limit =
            optional_int_field(*spp, "event_limit", 0, "station.spp");
        config.station.spp.data_snooping_alpha =
            optional_number_field(*spp, "data_snooping_alpha", 0.001, "station.spp");
        config.station.spp.data_snooping_min_epochs =
            optional_int_field(*spp, "data_snooping_min_epochs", 3, "station.spp");
        config.station.spp.data_snooping_rejection_ratio =
            optional_number_field(*spp, "data_snooping_rejection_ratio", 0.5, "station.spp");
        config.station.spp.use_dual_frequency =
            optional_bool_field(*spp, "use_dual_frequency", true, "station.spp");
        if (const yaml::Node* priority = spp->find("code_priority")) {
            config.station.spp.code_priority.clear();
            for (const auto& value : priority->as_sequence("station.spp.code_priority")) {
                config.station.spp.code_priority.push_back(upper(value.as_string("station.spp.code_priority item")));
            }
        }
        if (const yaml::Node* station_filter = spp->find("station_filter")) {
            config.station.spp.station_filter.clear();
            for (const auto& value : station_filter->as_sequence("station.spp.station_filter")) {
                config.station.spp.station_filter.push_back(
                    upper(value.as_string("station.spp.station_filter item")));
            }
        }
        config.station.spp.min_satellites =
            optional_int_field(*spp, "min_satellites", 5, "station.spp");
        config.station.spp.max_iterations =
            optional_int_field(*spp, "max_iterations", 12, "station.spp");
        config.station.spp.convergence_threshold_m =
            optional_number_field(*spp, "convergence_threshold_m", 0.001, "station.spp");
    }
    if (config.station.observation_file_type != "d" && config.station.observation_file_type != "o") {
        throw std::runtime_error("station.observation_file_type must be d or o");
    }
    if (config.station.min_elevation_deg < -90.0 || config.station.min_elevation_deg > 90.0) {
        throw std::runtime_error("station.min_elevation_deg must be in -90..90");
    }
    if (config.station.min_station_count < 1 || config.station.max_station_count < config.station.min_station_count) {
        throw std::runtime_error("station station counts are invalid");
    }
    if (config.station.spp.code_priority.empty()) {
        throw std::runtime_error("station.spp.code_priority must not be empty");
    }
    if (config.station.spp.source != "cached" && config.station.spp.source != "fault_db") {
        throw std::runtime_error("station.spp.source must be cached or fault_db");
    }
    if (config.station.spp.event_layers.empty()) {
        throw std::runtime_error("station.spp.event_layers must not be empty");
    }
    for (const auto& layer : config.station.spp.event_layers) {
        if (layer != "sisaoe_suspect" && layer != "sisaoc_suspect") {
            throw std::runtime_error(
                "station.spp.event_layers supports sisaoe_suspect and sisaoc_suspect");
        }
    }
    if (config.station.spp.visibility_interval_sec < 1 ||
        config.station.spp.visibility_interval_sec > 3600) {
        throw std::runtime_error("station.spp.visibility_interval_sec must be in 1..3600");
    }
    if (config.station.spp.event_limit < 0) {
        throw std::runtime_error("station.spp.event_limit must be non-negative");
    }
    if (config.station.spp.event_padding_sec < 0 ||
        config.station.spp.event_padding_sec > 3600) {
        throw std::runtime_error("station.spp.event_padding_sec must be in 0..3600");
    }
    if (config.station.spp.data_snooping_alpha <= 0.0 ||
        config.station.spp.data_snooping_alpha >= 1.0) {
        throw std::runtime_error("station.spp.data_snooping_alpha must be in (0,1)");
    }
    if (config.station.spp.data_snooping_min_epochs < 1) {
        throw std::runtime_error("station.spp.data_snooping_min_epochs must be positive");
    }
    if (config.station.spp.data_snooping_rejection_ratio <= 0.0 ||
        config.station.spp.data_snooping_rejection_ratio > 1.0) {
        throw std::runtime_error(
            "station.spp.data_snooping_rejection_ratio must be in (0,1]");
    }
    if (config.station.spp.min_satellites < 5) {
        throw std::runtime_error("station.spp.min_satellites must be at least 5");
    }
    if (config.station.spp.max_iterations < 1 || config.station.spp.max_iterations > 100) {
        throw std::runtime_error("station.spp.max_iterations must be in 1..100");
    }
    if (config.station.spp.convergence_threshold_m <= 0.0) {
        throw std::runtime_error("station.spp.convergence_threshold_m must be positive");
    }

    const auto& output = field(root, "output", "config");
    config.output.orbit_diff_dir = string_field(output, "orbit_diff_dir", "output");
    config.output.station_selection_dir = string_field(output, "station_selection_dir", "output");
    config.output.ure_dir = string_field(output, "ure_dir", "output");
    config.output.spp_dir = optional_string_field(output, "spp_dir", "output/spp", "output");
    config.output.csv_encoding = lower(string_field(output, "csv_encoding", "output"));
    require_relative(config.output.orbit_diff_dir, "output.orbit_diff_dir");
    require_relative(config.output.station_selection_dir, "output.station_selection_dir");
    require_relative(config.output.ure_dir, "output.ure_dir");
    require_relative(config.output.spp_dir, "output.spp_dir");
    if (config.output.csv_encoding != "utf-8") {
        throw std::runtime_error("output.csv_encoding must be utf-8");
    }

    if (const yaml::Node* batch = root.find("batch")) {
        const std::string start_text = optional_string_field(*batch, "start_date", "", "batch");
        const std::string end_text = optional_string_field(*batch, "end_date", "", "batch");
        if (!start_text.empty() || !end_text.empty()) {
            if (start_text.empty() || end_text.empty()) {
                throw std::runtime_error("batch.start_date and batch.end_date must both be set or both be empty");
            }
            config.batch.start_date = time::parse_date(start_text, "batch.start_date");
            config.batch.end_date = time::parse_date(end_text, "batch.end_date");
            config.batch.has_range = true;
        }
        config.batch.download = lower(optional_string_field(*batch, "download", "auto", "batch"));
        config.batch.resume = optional_bool_field(*batch, "resume", true, "batch");
        config.batch.continue_on_error = optional_bool_field(*batch, "continue_on_error", true, "batch");
        config.batch.download_clock = optional_bool_field(*batch, "download_clock", false, "batch");
        config.batch.station_stage = optional_bool_field(*batch, "station_stage", false, "batch");
        config.batch.write_fault_epochs = optional_bool_field(*batch, "write_fault_epochs", true, "batch");
        config.batch.screening_factor = optional_number_field(*batch, "screening_factor", 1.0, "batch");
        config.batch.oc_screening_factor =
            optional_number_field(*batch, "oc_screening_factor", 4.42, "batch");
        config.batch.db_dir = optional_string_field(*batch, "db_dir", "output/fault_db", "batch");
        config.batch.db_prefix =
            optional_string_field(*batch, "db_prefix", "bds_suspected_faults", "batch");
    }
    if (!known_value(config.batch.download, {"auto", "always", "never"})) {
        throw std::runtime_error("batch.download must be auto, always, or never");
    }
    require_relative(config.batch.db_dir, "batch.db_dir");
    if (config.batch.db_prefix.empty()) {
        throw std::runtime_error("batch.db_prefix must not be empty");
    }
    if (config.batch.screening_factor <= 0.0 ||
        config.batch.screening_factor > config.processing.sisai_threshold_factor) {
        throw std::runtime_error(
            "batch.screening_factor must be positive and not greater than processing.sisai_threshold_factor");
    }
    if (config.batch.oc_screening_factor <= 0.0) {
        throw std::runtime_error("batch.oc_screening_factor must be positive");
    }
    for (const char ch : config.batch.db_prefix) {
        const bool allowed = std::isalnum(static_cast<unsigned char>(ch)) || ch == '_' || ch == '-';
        if (!allowed) {
            throw std::runtime_error("batch.db_prefix may contain only letters, digits, '_' and '-'");
        }
    }
    if (config.project.module == "batch") {
        if (!config.batch.has_range) {
            throw std::runtime_error("project.module=batch requires batch.start_date and batch.end_date");
        }
        const std::int64_t start_seconds =
            time::unix_seconds_utc(time::CivilDateTime{config.batch.start_date, 0, 0, 0.0});
        const std::int64_t end_seconds =
            time::unix_seconds_utc(time::CivilDateTime{config.batch.end_date, 0, 0, 0.0});
        if (end_seconds < start_seconds) {
            throw std::runtime_error("batch.end_date must not be earlier than batch.start_date");
        }
        if (config.batch.start_date.year != config.batch.end_date.year) {
            throw std::runtime_error("batch range must stay within one calendar year for the annual database");
        }
        const std::int64_t days = (end_seconds - start_seconds) / 86400 + 1;
        if (days > 400) {
            throw std::runtime_error("batch range is longer than 400 days");
        }
        if (config.batch.station_stage &&
            (config.station.list_url.empty() || config.station.observation_index_url.empty())) {
            throw std::runtime_error(
                "batch.station_stage requires station.list_url and station.observation_index_url");
        }
    }

    (void)make_time_converter(config.time);
    return config;
}

time::TimeConverter make_time_converter(const TimeConfig& config) {
    return time::TimeConverter(config.tai_minus_gps_seconds, config.leap_seconds_table,
                               config.bdt_epoch_tai_minus_utc_seconds, config.bdt_gpst_offset_sec);
}

}  // namespace sis_eval::config











