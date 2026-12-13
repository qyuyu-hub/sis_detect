#pragma once

#include "sis_eval/time.hpp"

#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace sis_eval::config {

struct ProjectConfig {
    std::string module;
    std::string log_level;
};

struct SourceConfig {
    std::string base_url;
    std::vector<std::string> allowed_protocols;
    int request_timeout_sec = 30;
    int retries = 3;
    int concurrency = 4;
    std::string user_agent;
    bool verify_tls = true;
    int max_redirects = 10;
};

struct DateConfig {
    time::CivilDate utc_date;
    std::string start_utc;
    std::string end_utc;
};

struct SatelliteConfig {
    std::string prn;
    std::vector<std::string> prn_filter;
};

struct BroadcastDownloadConfig {
    std::string index_url;
    std::string direct_url;
    std::string message_type = "CNV2";
    std::vector<std::string> product_keywords;
    std::vector<std::string> candidate_priority;
    std::vector<std::string> extensions;
};

struct PreciseDownloadConfig {
    std::string index_url;
    std::string orbit_direct_url;
    std::string clock_direct_url;
    std::vector<std::string> product_keywords;
    std::vector<std::string> orbit_candidate_priority;
    std::vector<std::string> clock_candidate_priority;
    std::vector<std::string> orbit_extensions;
    std::vector<std::string> clock_extensions;
    std::uint64_t min_candidate_size_bytes = 4096;
    bool include_clock = true;
};

struct DownloadConfig {
    std::string download_url_template;
    int max_candidates_per_product = 5;
    BroadcastDownloadConfig broadcast;
    PreciseDownloadConfig precise;
};

struct StorageConfig {
    std::filesystem::path data_dir;
    std::filesystem::path broadcast_dir;
    std::filesystem::path precise_dir;
    std::filesystem::path observation_dir;
    std::filesystem::path processed_dir;
    std::filesystem::path station_dir;
    std::filesystem::path manifest_dir;
    std::filesystem::path output_dir;
};

struct TimeConfig {
    std::string internal_scale;
    std::string precise_product_scale;
    double bdt_gpst_offset_sec = 14.0;
    double tai_minus_gps_seconds = 19.0;
    std::map<std::string, int> leap_seconds_table;
    double bdt_epoch_tai_minus_utc_seconds = 33.0;
};

struct CoordinatesConfig {
    std::string frame;
    bool apply_helmert = false;
    std::vector<double> helmert_params;
};

struct ProcessingConfig {
    std::string sign_convention;
    int sample_interval_sec = 0;
    int max_broadcast_age_sec = 7200;
    std::string precise_interpolation;
    int interpolation_order = 8;
    double max_interpolation_gap_sec = 1800.0;
    double sisai_threshold_factor = 4.42;
    int sisa_oc1_constant_n = 10;
};

struct SppConfig {
    bool enabled = true;
    std::string source = "cached";  // cached | fault_db
    std::vector<std::string> event_layers{"sisaoe_suspect", "sisaoc_suspect"};
    int visibility_interval_sec = 60;
    int event_padding_sec = 60;
    int event_limit = 0;  // 0 = all
    double data_snooping_alpha = 0.001;
    int data_snooping_min_epochs = 3;
    double data_snooping_rejection_ratio = 0.5;
    bool use_dual_frequency = true;
    std::vector<std::string> code_priority{"C5Q", "C5I", "C1C", "C1P"};
    std::vector<std::string> station_filter;
    int min_satellites = 5;
    int max_iterations = 12;
    double convergence_threshold_m = 0.001;
};

struct StationConfig {
    std::string list_url;
    std::string observation_index_url;
    std::string observation_file_type = "d";
    bool require_bds_capability = true;
    double min_elevation_deg = 7.0;
    int min_station_count = 3;
    int max_station_count = 10;
    std::string metadata_fallback_file;
    SppConfig spp;
};

struct OutputConfig {
    std::filesystem::path orbit_diff_dir;
    std::filesystem::path station_selection_dir;
    std::filesystem::path ure_dir;
    std::filesystem::path spp_dir;
    std::string csv_encoding;
};

struct BatchConfig {
    time::CivilDate start_date;
    time::CivilDate end_date;
    bool has_range = false;
    std::string download = "auto";  // auto | always | never
    bool resume = true;
    bool continue_on_error = true;
    bool download_clock = false;
    bool station_stage = false;
    bool write_fault_epochs = true;
    double screening_factor = 1.0;
    double oc_screening_factor = 4.42;
    std::filesystem::path db_dir = "output/fault_db";
    std::string db_prefix = "bds_suspected_faults";
};

struct Config {
    ProjectConfig project;
    SourceConfig source;
    DateConfig date;
    SatelliteConfig satellite;
    DownloadConfig download;
    StorageConfig storage;
    TimeConfig time;
    CoordinatesConfig coordinates;
    ProcessingConfig processing;
    StationConfig station;
    OutputConfig output;
    BatchConfig batch;
};

[[nodiscard]] Config load_config(const std::filesystem::path& path);
[[nodiscard]] time::TimeConverter make_time_converter(const TimeConfig& config);

}  // namespace sis_eval::config









