#pragma once

#include "sis_eval/config.hpp"
#include "sis_eval/logger.hpp"
#include "sis_eval/time.hpp"

#include <cstddef>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace sis_eval::app {

struct BatchDayRecord {
    time::CivilDate date;
    std::string status = "pending";  // ok | failed | no_products
    std::string module1_status;      // downloaded | reused | not_required | failed
    std::string module2_status;      // computed | reused | failed | skipped
    std::string broadcast_file;
    std::string precise_orbit_file;
    std::size_t prn_files = 0;
    std::size_t valid_rows = 0;
    std::size_t invalid_rows = 0;
    std::size_t epochs_with_sisaoe = 0;
    std::size_t fault_epoch_count = 0;
    std::size_t fault_window_count = 0;
    std::size_t prns_with_fault = 0;
    std::size_t suspect_epoch_count = 0;
    std::size_t suspect_window_count = 0;
    std::size_t oc_suspect_epoch_count = 0;
    std::size_t oc_suspect_window_count = 0;
    double max_orbit_plane_error_m = 0.0;
    double max_error_to_threshold_ratio = 0.0;
    double max_error_to_sisaoe_ratio = 0.0;
    double max_radial_abs_m = 0.0;
    double max_radial_to_sisaoc_ratio = 0.0;
    std::string worst_prn;
    std::string station_stage;
    std::string note;
    std::string finished_at_utc;
};

struct BatchDatabaseResult {
    std::filesystem::path json_path;
    std::filesystem::path windows_csv;
    std::filesystem::path epochs_csv;
    std::filesystem::path suspect_windows_csv;
    std::filesystem::path suspect_epochs_csv;
    std::filesystem::path oc_suspect_windows_csv;
    std::filesystem::path oc_suspect_epochs_csv;
    std::filesystem::path daily_csv;
    std::filesystem::path prn_daily_csv;
    std::size_t days_total = 0;
    std::size_t days_ok = 0;
    std::size_t days_failed = 0;
    std::size_t days_without_output = 0;
    std::size_t prn_file_count = 0;
    std::size_t valid_epochs = 0;
    std::size_t fault_epoch_count = 0;
    std::size_t fault_window_count = 0;
    std::size_t suspect_epoch_count = 0;
    std::size_t suspect_window_count = 0;
    std::size_t oc_suspect_epoch_count = 0;
    std::size_t oc_suspect_window_count = 0;
};

struct BatchResult {
    bool success = false;
    std::string run_id;
    std::filesystem::path run_dir;
    BatchDatabaseResult database;
    std::size_t processed_days = 0;
    std::size_t reused_days = 0;
    std::size_t failed_days = 0;
};

// Inclusive UTC date iteration; throws for an invalid range.
[[nodiscard]] std::vector<time::CivilDate> enumerate_dates(const time::CivilDate& start,
                                                           const time::CivilDate& end);

// Scans output.orbit_diff_dir over config.batch start_date..end_date and writes the annual
// suspected-fault database. It never downloads or recomputes satellite positions, so it can be
// used offline to rebuild the database after a configuration change.
[[nodiscard]] BatchDatabaseResult build_fault_database(
    const config::Config& config,
    const std::map<std::string, BatchDayRecord>& day_records,
    const std::string& run_id,
    logging::Logger& logger);

[[nodiscard]] BatchResult run_batch(const config::Config& config,
                                    const std::filesystem::path& config_path,
                                    logging::Logger& logger);

}  // namespace sis_eval::app
