#include "sis_eval/batch.hpp"

#include "sis_eval/anomaly.hpp"
#include "sis_eval/file_util.hpp"
#include "sis_eval/json.hpp"
#include "sis_eval/module1.hpp"
#include "sis_eval/module2.hpp"
#include "sis_eval/module3.hpp"
#include "sis_eval/version.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <functional>
#include <iomanip>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include <windows.h>

namespace sis_eval::app {
namespace {

// ---------------------------------------------------------------- helpers

std::string lower(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(),
                   [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    return value;
}

bool has_extension(const std::filesystem::path& path, const std::string& extension) {
    return lower(path.extension().string()) == lower(extension);
}

std::string make_run_id() {
    std::string stamp = time::now_utc_iso8601();
    stamp.erase(std::remove_if(stamp.begin(), stamp.end(), [](char ch) {
                    return ch == '-' || ch == ':' || ch == 'T' || ch == 'Z';
                }),
                stamp.end());
    return "batch_" + stamp + "_" + std::to_string(GetCurrentProcessId()) + "_" +
           std::to_string(GetTickCount64());
}

std::string json_escape(const std::string& text) {
    std::string output;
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

std::string quote(const std::string& text) { return "\"" + json_escape(text) + "\""; }

std::string csv_cell(const std::string& value) {
    if (value.find_first_of(",\"\r\n") == std::string::npos) return value;
    std::string escaped = "\"";
    for (const char ch : value) escaped += ch == '"' ? std::string("\"\"") : std::string(1, ch);
    escaped += '"';
    return escaped;
}

std::string number(double value, int precision = 6) {
    std::ostringstream out;
    out << std::fixed << std::setprecision(precision) << value;
    return out.str();
}

std::string int_cell(int value, bool has_value) { return has_value ? std::to_string(value) : std::string(); }

// Windows often locks a CSV that is open in a spreadsheet. Fall back to a sibling
// *_new.csv so a database rebuild is not lost, and report the actual path in the JSON.
std::filesystem::path write_csv_or_alternate(
    const std::filesystem::path& path,
    const std::function<void(const std::filesystem::path&)>& write, logging::Logger& logger) {
    try {
        write(path);
        return path;
    } catch (const std::exception& error) {
        auto alternate = path;
        alternate.replace_filename(path.stem().string() + "_new" + path.extension().string());
        write(alternate);
        logger.warn("could not write " + io::relative_path_text(path) + " (" + error.what() +
                    "); wrote " + io::relative_path_text(alternate) + " instead");
        return alternate;
    }
}

std::int64_t day_index(const time::CivilDate& date) {
    return time::unix_seconds_utc(time::CivilDateTime{date, 0, 0, 0.0});
}

bool has_non_empty_file(const std::filesystem::path& directory, const std::string& extension) {
    std::error_code error;
    if (!std::filesystem::exists(directory, error)) return false;
    for (const auto& entry : std::filesystem::directory_iterator(directory, error)) {
        if (!entry.is_regular_file()) continue;
        if (!has_extension(entry.path(), extension)) continue;
        const auto size = std::filesystem::file_size(entry.path(), error);
        if (!error && size > 0) return true;
    }
    return false;
}

// Module 1 leaves the broadcast RINEX and precise SP3 in data/processed/<year>/<doy>/.
bool has_processed_products(const config::Config& config, const time::CivilDate& date) {
    std::ostringstream doy;
    doy << std::setfill('0') << std::setw(3) << time::day_of_year(date);
    const auto root = config.storage.processed_dir / std::to_string(date.year) / doy.str();
    return has_non_empty_file(root / "broadcast", ".rnx") && has_non_empty_file(root / "precise", ".sp3");
}

std::string first_file_name(const std::filesystem::path& directory, const std::string& extension) {
    std::error_code error;
    if (!std::filesystem::exists(directory, error)) return {};
    std::vector<std::string> names;
    for (const auto& entry : std::filesystem::directory_iterator(directory, error)) {
        if (!entry.is_regular_file() || !has_extension(entry.path(), extension)) continue;
        const auto size = std::filesystem::file_size(entry.path(), error);
        if (!error && size > 0) names.push_back(entry.path().filename().string());
    }
    std::sort(names.begin(), names.end());
    return names.empty() ? std::string() : names.front();
}

// Records which products were actually used for a day: manifest first, processed directory as fallback.
void fill_product_names(const config::Config& config, const time::CivilDate& date, BatchDayRecord& record) {
    const auto manifest = config.storage.manifest_dir / (time::year_doy_text(date) + ".json");
    if (std::filesystem::exists(manifest)) {
        try {
            const auto root = json::parse(io::read_text(manifest));
            for (const auto& item : root.require("files", "manifest").as_array("manifest.files")) {
                const auto* valid = item.find("valid");
                if (valid == nullptr || !valid->as_bool("manifest.valid")) continue;
                const auto* type = item.find("product_type");
                if (type == nullptr) continue;
                std::string filename = item.find("filename") != nullptr
                                           ? item.find("filename")->as_string("manifest.filename")
                                           : std::string();
                if (filename.empty() && item.find("extracted_path") != nullptr) {
                    filename = std::filesystem::path(
                                   item.find("extracted_path")->as_string("manifest.extracted_path"))
                                   .filename()
                                   .string();
                }
                if (filename.empty()) continue;
                const std::string kind = type->as_string("manifest.product_type");
                if (kind == "broadcast" && record.broadcast_file.empty()) {
                    record.broadcast_file = filename;
                } else if (kind == "precise_orbit" && record.precise_orbit_file.empty()) {
                    record.precise_orbit_file = filename;
                }
            }
        } catch (const std::exception&) {
            // A malformed manifest must not stop the database build; fall back to directory scanning.
        }
    }
    std::ostringstream doy;
    doy << std::setfill('0') << std::setw(3) << time::day_of_year(date);
    const auto root = config.storage.processed_dir / std::to_string(date.year) / doy.str();
    if (record.broadcast_file.empty()) record.broadcast_file = first_file_name(root / "broadcast", ".rnx");
    if (record.precise_orbit_file.empty()) record.precise_orbit_file = first_file_name(root / "precise", ".sp3");
}

std::vector<std::filesystem::path> orbit_diff_files(const config::Config& config, const time::CivilDate& date) {
    std::vector<std::filesystem::path> files;
    std::error_code error;
    const auto directory = config.output.orbit_diff_dir;
    if (!std::filesystem::exists(directory, error)) return files;
    const std::string prefix = "orbit_diff_" + time::format_date(date) + "_";
    for (const auto& entry : std::filesystem::directory_iterator(directory, error)) {
        if (!entry.is_regular_file()) continue;
        const std::string name = entry.path().filename().string();
        if (name.starts_with(prefix) && name.ends_with(".csv")) files.push_back(entry.path());
    }
    std::sort(files.begin(), files.end());
    return files;
}

std::string prn_from_orbit_diff_file(const std::filesystem::path& path) {
    const std::string name = path.stem().string();  // orbit_diff_YYYY-MM-DD_<PRN>
    const auto underscore = name.find_last_of('_');
    if (underscore == std::string::npos) return name;
    return name.substr(underscore + 1);
}

std::string processing_signature(const config::Config& config) {
    std::ostringstream out;
    out << "message=" << config.download.broadcast.message_type
        << ";sample=" << config.processing.sample_interval_sec
        << ";order=" << config.processing.interpolation_order
        << ";gap=" << number(config.processing.max_interpolation_gap_sec, 3)
        << ";factor=" << number(config.processing.sisai_threshold_factor, 6)
        << ";oc_n=" << config.processing.sisa_oc1_constant_n
        << ";max_age=" << config.processing.max_broadcast_age_sec
        << ";helmert=" << (config.coordinates.apply_helmert ? "on" : "off")
        << ";prn_filter=";
    for (std::size_t i = 0; i < config.satellite.prn_filter.size(); ++i) {
        if (i != 0) out << ',';
        out << config.satellite.prn_filter[i];
    }
    return out.str();
}

std::filesystem::path ledger_path(const config::Config& config) {
    return config.batch.db_dir /
           (config.batch.db_prefix + "_ledger_" + std::to_string(config.batch.start_date.year) + ".jsonl");
}

std::filesystem::path database_file(const config::Config& config, const std::string& middle,
                                    const std::string& extension) {
    const std::string year = std::to_string(config.batch.start_date.year);
    const std::string name = middle.empty() ? (config.batch.db_prefix + "_" + year + extension)
                                            : (config.batch.db_prefix + "_" + middle + "_" + year + extension);
    return config.batch.db_dir / name;
}

// ---------------------------------------------------------------- scan model

struct EpochRecord {
    std::size_t event_id = 0;
    std::string date_utc;
    int doy = 0;
    std::string prn;
    std::size_t window_index = 0;
    std::string epoch_utc;
    std::int64_t bdt_seconds = 0;
    std::int64_t bdt_week = 0;
    double bdt_sow = 0.0;
    double orbit_plane_error_m = 0.0;
    double radial_m = 0.0;
    double along_track_m = 0.0;
    double cross_track_m = 0.0;
    double sisai_oe = 0.0;
    bool has_sisai_oe = false;
    double sisa_oe_m = 0.0;
    double threshold_m = 0.0;
    double error_to_threshold_ratio = 0.0;
    double sismai = 0.0;
    int health = 0;
    int integrity_flags = 0;
    int dif = 0;
    int sif = 0;
    int aif = 0;
    bool has_integrity = false;
};

struct WindowRecord {
    std::size_t event_id = 0;
    std::string date_utc;
    int doy = 0;
    std::string prn;
    std::size_t window_index = 0;
    std::int64_t bdt_week = 0;
    std::int64_t start_bdt_seconds = 0;
    std::int64_t end_bdt_seconds = 0;
    std::int64_t peak_bdt_seconds = 0;
    std::string start_utc;
    std::string end_utc;
    std::string peak_utc;
    std::size_t fault_epoch_count = 0;
    double max_orbit_plane_error_m = 0.0;
    double mean_orbit_plane_error_m = 0.0;
    double sisai_oe_at_max_ratio = 0.0;
    bool has_sisai_oe_at_max_ratio = false;
    double sisa_oe_m_at_max_ratio = 0.0;
    double threshold_m_at_max_ratio = 0.0;
    double max_error_to_threshold_ratio = 0.0;
    double sismai_at_max_ratio = 0.0;
    int health_at_max_ratio = 0;
    int integrity_flags_at_max_ratio = 0;
    int dif_at_max_ratio = 0;
    int sif_at_max_ratio = 0;
    int aif_at_max_ratio = 0;
    bool has_integrity_at_max_ratio = false;
    std::size_t epochs_with_integrity_flag = 0;
    std::vector<EpochRecord> epochs;
};

struct PrnDayScan {
    std::string date_utc;
    int doy = 0;
    std::string prn;
    std::string source_file;
    std::size_t total_rows = 0;
    std::size_t valid_rows = 0;
    std::size_t invalid_rows = 0;
    std::size_t epochs_with_sisaoe = 0;
    std::size_t fault_epoch_count = 0;
    std::size_t fault_window_count = 0;
    std::size_t suspect_epoch_count = 0;
    std::size_t suspect_window_count = 0;
    std::size_t oc_suspect_epoch_count = 0;
    std::size_t oc_suspect_window_count = 0;
    double max_orbit_plane_error_m = 0.0;
    std::string max_orbit_plane_error_utc;
    double max_radial_abs_m = 0.0;
    double max_radial_to_sisaoc_ratio = 0.0;
    bool has_oc_envelope = false;
    double sisai_oe_min = 0.0;
    double sisai_oe_max = 0.0;
    bool has_sisai_oe_range = false;
    double sisa_oe_min_m = 0.0;
    double sisa_oe_max_m = 0.0;
    bool has_sisa_oe_range = false;
    double max_error_to_threshold_ratio = 0.0;
    double max_error_to_sisaoe_ratio = 0.0;
    std::map<std::string, std::size_t> invalid_reasons;
    std::string status = "ok";
    std::string note;
};

struct OcEpochRecord {
    std::size_t event_id = 0;
    std::string date_utc;
    int doy = 0;
    std::string prn;
    std::size_t window_index = 0;
    std::string epoch_utc;
    std::int64_t bdt_seconds = 0;
    std::int64_t bdt_week = 0;
    double bdt_sow = 0.0;
    double radial_abs_m = 0.0;
    double radial_m = 0.0;
    double along_track_m = 0.0;
    double cross_track_m = 0.0;
    double sisa_oc_m = 0.0;
    double threshold_m = 0.0;
    double radial_to_threshold_ratio = 0.0;
    double sisai_ocb = 0.0;
    double sisai_oc1 = 0.0;
    double sisai_oc2 = 0.0;
    double dt_since_top_s = 0.0;
    std::string oc_terms;
    double sismai = 0.0;
    int health = 0;
    int integrity_flags = 0;
    int dif = 0;
    int sif = 0;
    int aif = 0;
    bool has_integrity = false;
};

struct OcWindowRecord {
    std::size_t event_id = 0;
    std::string date_utc;
    int doy = 0;
    std::string prn;
    std::size_t window_index = 0;
    std::int64_t bdt_week = 0;
    std::int64_t start_bdt_seconds = 0;
    std::int64_t end_bdt_seconds = 0;
    std::int64_t peak_bdt_seconds = 0;
    std::string start_utc;
    std::string end_utc;
    std::string peak_utc;
    std::size_t epoch_count = 0;
    double max_radial_abs_m = 0.0;
    double mean_radial_abs_m = 0.0;
    double sisa_oc_m_at_max_ratio = 0.0;
    double threshold_m_at_max_ratio = 0.0;
    double max_radial_to_threshold_ratio = 0.0;
    double sismai_at_max_ratio = 0.0;
    int health_at_max_ratio = 0;
    int integrity_flags_at_max_ratio = 0;
    int dif_at_max_ratio = 0;
    int sif_at_max_ratio = 0;
    int aif_at_max_ratio = 0;
    bool has_integrity_at_max_ratio = false;
    std::size_t epochs_with_integrity_flag = 0;
    std::vector<OcEpochRecord> epochs;
};

struct DayScan {
    time::CivilDate date;
    std::string date_utc;
    int doy = 0;
    std::size_t prn_files = 0;
    std::size_t total_rows = 0;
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
    std::vector<PrnDayScan> prns;
    std::vector<WindowRecord> windows;
    std::vector<WindowRecord> suspect_windows;
    std::vector<OcWindowRecord> oc_windows;
};

std::vector<OcWindowRecord> build_oc_window_records(const DayScan& scan, const PrnDayScan& prn,
                                                    const std::vector<anomaly::FaultWindow>& windows,
                                                    const std::vector<const anomaly::OrbitDiffRow*>& sorted_rows,
                                                    double factor, const time::TimeConverter& converter) {
    std::vector<OcWindowRecord> records;
    records.reserve(windows.size());
    for (std::size_t wi = 0; wi < windows.size(); ++wi) {
        const auto& window = windows[wi];
        OcWindowRecord record;
        record.date_utc = scan.date_utc;
        record.doy = scan.doy;
        record.prn = prn.prn;
        record.window_index = wi + 1;
        record.start_bdt_seconds = window.start_bdt_seconds;
        record.end_bdt_seconds = window.end_bdt_seconds;
        record.peak_bdt_seconds = window.peak_bdt_seconds;
        record.bdt_week = converter.bdt_week_second_from_seconds(window.start_bdt_seconds).week;
        record.start_utc = time::format_utc(converter.utc_from_bdt_seconds(window.start_bdt_seconds), 3);
        record.end_utc = time::format_utc(converter.utc_from_bdt_seconds(window.end_bdt_seconds), 3);
        record.peak_utc = time::format_utc(converter.utc_from_bdt_seconds(window.peak_bdt_seconds), 3);
        double sum = 0.0;
        for (const auto* row : sorted_rows) {
            if (row->bdt_seconds < window.start_bdt_seconds || row->bdt_seconds > window.end_bdt_seconds) {
                continue;
            }
            const double threshold = factor * row->sisa_oc_m;
            const double radial_abs = std::fabs(row->radial_m);
            if (threshold <= 0.0 || radial_abs <= threshold) continue;
            OcEpochRecord epoch;
            epoch.date_utc = scan.date_utc;
            epoch.doy = scan.doy;
            epoch.prn = prn.prn;
            epoch.window_index = record.window_index;
            epoch.epoch_utc = row->epoch_utc;
            epoch.bdt_seconds = row->bdt_seconds;
            epoch.bdt_week = row->bdt_week;
            epoch.bdt_sow = row->bdt_sow;
            epoch.radial_abs_m = radial_abs;
            epoch.radial_m = row->radial_m;
            epoch.along_track_m = row->along_track_m;
            epoch.cross_track_m = row->cross_track_m;
            epoch.sisa_oc_m = row->sisa_oc_m;
            epoch.threshold_m = threshold;
            epoch.radial_to_threshold_ratio = radial_abs / threshold;
            epoch.sisai_ocb = row->has_sisai_ocb ? row->sisai_ocb : 0.0;
            epoch.sisai_oc1 = row->has_sisai_oc1 ? row->sisai_oc1 : -1.0;
            epoch.sisai_oc2 = row->has_sisai_oc2 ? row->sisai_oc2 : -1.0;
            epoch.dt_since_top_s = row->dt_since_top_s;
            epoch.oc_terms = row->sisai_oc_terms;
            epoch.sismai = row->sismai;
            epoch.health = row->health;
            epoch.integrity_flags = row->integrity_flags;
            epoch.dif = row->dif;
            epoch.sif = row->sif;
            epoch.aif = row->aif;
            epoch.has_integrity = row->has_integrity;
            if (row->dif != 0 || row->sif != 0 || row->aif != 0) ++record.epochs_with_integrity_flag;
            sum += radial_abs;
            record.max_radial_abs_m = std::max(record.max_radial_abs_m, radial_abs);
            if (epoch.radial_to_threshold_ratio > record.max_radial_to_threshold_ratio) {
                record.max_radial_to_threshold_ratio = epoch.radial_to_threshold_ratio;
                record.sisa_oc_m_at_max_ratio = epoch.sisa_oc_m;
                record.threshold_m_at_max_ratio = epoch.threshold_m;
                record.sismai_at_max_ratio = epoch.sismai;
                record.health_at_max_ratio = epoch.health;
                record.integrity_flags_at_max_ratio = epoch.integrity_flags;
                record.dif_at_max_ratio = epoch.dif;
                record.sif_at_max_ratio = epoch.sif;
                record.aif_at_max_ratio = epoch.aif;
                record.has_integrity_at_max_ratio = epoch.has_integrity;
            }
            record.epochs.push_back(epoch);
        }
        record.epoch_count = record.epochs.size();
        if (!record.epochs.empty()) {
            record.mean_radial_abs_m = sum / static_cast<double>(record.epochs.size());
        }
        records.push_back(std::move(record));
    }
    return records;
}

std::string invalid_reasons_text(const std::map<std::string, std::size_t>& reasons) {
    std::string text;
    for (const auto& [reason, count] : reasons) {
        if (!text.empty()) text += "; ";
        text += reason + " (" + std::to_string(count) + ")";
    }
    return text;
}

std::vector<WindowRecord> build_window_records(const DayScan& scan, const PrnDayScan& prn,
                                               const std::vector<anomaly::FaultWindow>& windows,
                                               const std::vector<const anomaly::OrbitDiffRow*>& sorted_rows,
                                               double factor, const time::TimeConverter& converter) {
    std::vector<WindowRecord> records;
    records.reserve(windows.size());
    for (std::size_t wi = 0; wi < windows.size(); ++wi) {
        const auto& window = windows[wi];
        WindowRecord record;
        record.date_utc = scan.date_utc;
        record.doy = scan.doy;
        record.prn = prn.prn;
        record.window_index = wi + 1;
        record.start_bdt_seconds = window.start_bdt_seconds;
        record.end_bdt_seconds = window.end_bdt_seconds;
        record.peak_bdt_seconds = window.peak_bdt_seconds;
        record.bdt_week = converter.bdt_week_second_from_seconds(window.start_bdt_seconds).week;
        record.start_utc = time::format_utc(converter.utc_from_bdt_seconds(window.start_bdt_seconds), 3);
        record.end_utc = time::format_utc(converter.utc_from_bdt_seconds(window.end_bdt_seconds), 3);
        record.peak_utc = time::format_utc(converter.utc_from_bdt_seconds(window.peak_bdt_seconds), 3);
        record.max_orbit_plane_error_m = window.max_orbit_plane_error_m;
        record.mean_orbit_plane_error_m = window.mean_orbit_plane_error_m;
        double sum = 0.0;
        for (const auto* row : sorted_rows) {
            if (row->bdt_seconds < window.start_bdt_seconds || row->bdt_seconds > window.end_bdt_seconds) {
                continue;
            }
            const double row_threshold = factor * row->sisa_oe_m;
            if (row_threshold <= 0.0 || row->orbit_plane_error_m <= row_threshold) continue;
            EpochRecord epoch;
            epoch.date_utc = scan.date_utc;
            epoch.doy = scan.doy;
            epoch.prn = prn.prn;
            epoch.window_index = record.window_index;
            epoch.epoch_utc = row->epoch_utc;
            epoch.bdt_seconds = row->bdt_seconds;
            epoch.bdt_week = row->bdt_week;
            epoch.bdt_sow = row->bdt_sow;
            epoch.orbit_plane_error_m = row->orbit_plane_error_m;
            epoch.radial_m = row->radial_m;
            epoch.along_track_m = row->along_track_m;
            epoch.cross_track_m = row->cross_track_m;
            epoch.has_sisai_oe = row->has_sisai_oe;
            epoch.sisai_oe = row->sisai_oe;
            epoch.sisa_oe_m = row->sisa_oe_m;
            epoch.threshold_m = row_threshold;
            epoch.error_to_threshold_ratio = row->orbit_plane_error_m / row_threshold;
            epoch.sismai = row->sismai;
            epoch.health = row->health;
            epoch.integrity_flags = row->integrity_flags;
            epoch.dif = row->dif;
            epoch.sif = row->sif;
            epoch.aif = row->aif;
            epoch.has_integrity = row->has_integrity;
            if (row->dif != 0 || row->sif != 0 || row->aif != 0) ++record.epochs_with_integrity_flag;
            sum += epoch.orbit_plane_error_m;
            if (epoch.error_to_threshold_ratio > record.max_error_to_threshold_ratio) {
                record.max_error_to_threshold_ratio = epoch.error_to_threshold_ratio;
                record.has_sisai_oe_at_max_ratio = epoch.has_sisai_oe;
                record.sisai_oe_at_max_ratio = epoch.sisai_oe;
                record.sisa_oe_m_at_max_ratio = epoch.sisa_oe_m;
                record.threshold_m_at_max_ratio = epoch.threshold_m;
                record.sismai_at_max_ratio = epoch.sismai;
                record.health_at_max_ratio = epoch.health;
                record.integrity_flags_at_max_ratio = epoch.integrity_flags;
                record.dif_at_max_ratio = epoch.dif;
                record.sif_at_max_ratio = epoch.sif;
                record.aif_at_max_ratio = epoch.aif;
                record.has_integrity_at_max_ratio = epoch.has_integrity;
            }
            record.epochs.push_back(epoch);
        }
        record.fault_epoch_count = record.epochs.size();
        if (!record.epochs.empty()) {
            record.mean_orbit_plane_error_m = sum / static_cast<double>(record.epochs.size());
        }
        records.push_back(std::move(record));
    }
    return records;
}

DayScan scan_day(const config::Config& config, const time::CivilDate& date,
                 const time::TimeConverter& converter) {
    DayScan scan;
    scan.date = date;
    scan.date_utc = time::format_date(date);
    scan.doy = time::day_of_year(date);
    const auto files = orbit_diff_files(config, date);
    scan.prn_files = files.size();

    for (const auto& file : files) {
        PrnDayScan prn;
        prn.date_utc = scan.date_utc;
        prn.doy = scan.doy;
        prn.prn = prn_from_orbit_diff_file(file);
        prn.source_file = io::relative_path_text(file);
        try {
            const auto rows = anomaly::load_orbit_diff_rows(file);
            prn.total_rows = rows.size();
            std::vector<const anomaly::OrbitDiffRow*> threshold_rows;
            threshold_rows.reserve(rows.size());
            std::vector<const anomaly::OrbitDiffRow*> oc_rows;
            oc_rows.reserve(rows.size());
            for (const auto& row : rows) {
                if (!row.valid) {
                    ++prn.invalid_rows;
                    prn.invalid_reasons[row.error_note.empty() ? "unspecified" : row.error_note] += 1;
                    continue;
                }
                ++prn.valid_rows;
                const double radial_abs = std::fabs(row.radial_m);
                prn.max_radial_abs_m = std::max(prn.max_radial_abs_m, radial_abs);
                if (row.has_sisa_oc) {
                    prn.has_oc_envelope = true;
                    prn.max_radial_to_sisaoc_ratio =
                        std::max(prn.max_radial_to_sisaoc_ratio, radial_abs / row.sisa_oc_m);
                    oc_rows.push_back(&row);
                }
                if (row.orbit_plane_error_m > prn.max_orbit_plane_error_m) {
                    prn.max_orbit_plane_error_m = row.orbit_plane_error_m;
                    prn.max_orbit_plane_error_utc = row.epoch_utc;
                }
                if (row.has_sisai_oe) {
                    if (!prn.has_sisai_oe_range) {
                        prn.sisai_oe_min = prn.sisai_oe_max = row.sisai_oe;
                        prn.has_sisai_oe_range = true;
                    } else {
                        prn.sisai_oe_min = std::min(prn.sisai_oe_min, row.sisai_oe);
                        prn.sisai_oe_max = std::max(prn.sisai_oe_max, row.sisai_oe);
                    }
                }
                if (!row.has_threshold) continue;
                ++prn.epochs_with_sisaoe;
                if (!prn.has_sisa_oe_range) {
                    prn.sisa_oe_min_m = prn.sisa_oe_max_m = row.sisa_oe_m;
                    prn.has_sisa_oe_range = true;
                } else {
                    prn.sisa_oe_min_m = std::min(prn.sisa_oe_min_m, row.sisa_oe_m);
                    prn.sisa_oe_max_m = std::max(prn.sisa_oe_max_m, row.sisa_oe_m);
                }
                if (row.threshold_m > 0.0) {
                    prn.max_error_to_threshold_ratio =
                        std::max(prn.max_error_to_threshold_ratio, row.orbit_plane_error_m / row.threshold_m);
                }
                if (row.sisa_oe_m > 0.0) {
                    prn.max_error_to_sisaoe_ratio =
                        std::max(prn.max_error_to_sisaoe_ratio, row.orbit_plane_error_m / row.sisa_oe_m);
                }
                threshold_rows.push_back(&row);
            }
            std::sort(threshold_rows.begin(), threshold_rows.end(),
                      [](const anomaly::OrbitDiffRow* left, const anomaly::OrbitDiffRow* right) {
                          return left->bdt_seconds < right->bdt_seconds;
                      });
            std::sort(oc_rows.begin(), oc_rows.end(),
                      [](const anomaly::OrbitDiffRow* left, const anomaly::OrbitDiffRow* right) {
                          return left->bdt_seconds < right->bdt_seconds;
                      });

            const auto make_samples = [&threshold_rows](double factor) {
                std::vector<anomaly::OrbitSisaiSample> samples;
                samples.reserve(threshold_rows.size());
                for (const auto* row : threshold_rows) {
                    anomaly::OrbitSisaiSample sample;
                    sample.bdt_seconds = row->bdt_seconds;
                    sample.radial_m = row->radial_m;
                    sample.along_track_m = row->along_track_m;
                    sample.cross_track_m = row->cross_track_m;
                    sample.orbit_plane_error_m = row->orbit_plane_error_m;
                    sample.sisa_oe_m = row->sisa_oe_m;
                    sample.threshold_m = factor * row->sisa_oe_m;
                    sample.exceeds_threshold =
                        sample.threshold_m > 0.0 && row->orbit_plane_error_m > sample.threshold_m;
                    samples.push_back(sample);
                }
                return samples;
            };

            const double strict_factor = config.processing.sisai_threshold_factor;
            const auto strict_windows = anomaly::detect_fault_windows(make_samples(strict_factor));
            auto strict_records =
                build_window_records(scan, prn, strict_windows, threshold_rows, strict_factor, converter);
            prn.fault_window_count = strict_records.size();
            for (auto& record : strict_records) {
                prn.fault_epoch_count += record.fault_epoch_count;
                scan.windows.push_back(std::move(record));
            }

            // Auxiliary screening tier: error above the declared SISAoe itself, without the 4.42 safety
            // factor. It is a watchlist for review, not a confirmed fault criterion. Windows that overlap
            // a strict fault window are omitted to avoid duplicate events.
            if (config.batch.screening_factor < strict_factor) {
                std::vector<anomaly::FaultWindow> screen_windows =
                    anomaly::detect_fault_windows(make_samples(config.batch.screening_factor));
                std::vector<anomaly::FaultWindow> filtered;
                for (const auto& candidate : screen_windows) {
                    bool overlaps_strict = false;
                    for (const auto& strict_window : strict_windows) {
                        if (candidate.start_bdt_seconds <= strict_window.end_bdt_seconds &&
                            strict_window.start_bdt_seconds <= candidate.end_bdt_seconds) {
                            overlaps_strict = true;
                            break;
                        }
                    }
                    if (!overlaps_strict) filtered.push_back(candidate);
                }
                auto screen_records = build_window_records(scan, prn, filtered, threshold_rows,
                                                           config.batch.screening_factor, converter);
                prn.suspect_window_count = screen_records.size();
                for (auto& record : screen_records) {
                    prn.suspect_epoch_count += record.fault_epoch_count;
                    scan.suspect_windows.push_back(std::move(record));
                }
            }

            // OC channel: |radial| versus the time-dependent SISAoc envelope. SISAoc bounds radial
            // orbit plus clock bias; without precise clocks only the radial part is available here,
            // so these are proxy screening events, not the paper's |R-C| test.
            if (config.batch.oc_screening_factor > 0.0 && !oc_rows.empty()) {
                std::vector<anomaly::OrbitSisaiSample> oc_samples;
                oc_samples.reserve(oc_rows.size());
                for (const auto* row : oc_rows) {
                    anomaly::OrbitSisaiSample sample;
                    sample.bdt_seconds = row->bdt_seconds;
                    sample.radial_m = row->radial_m;
                    sample.along_track_m = row->along_track_m;
                    sample.cross_track_m = row->cross_track_m;
                    sample.orbit_plane_error_m = std::fabs(row->radial_m);
                    sample.sisa_oe_m = row->sisa_oe_m;
                    sample.threshold_m = config.batch.oc_screening_factor * row->sisa_oc_m;
                    sample.exceeds_threshold = sample.threshold_m > 0.0 && sample.orbit_plane_error_m > sample.threshold_m;
                    oc_samples.push_back(sample);
                }
                const auto oc_windows = anomaly::detect_fault_windows(oc_samples);
                auto oc_records = build_oc_window_records(scan, prn, oc_windows, oc_rows,
                                                          config.batch.oc_screening_factor, converter);
                prn.oc_suspect_window_count = oc_records.size();
                for (auto& record : oc_records) {
                    prn.oc_suspect_epoch_count += record.epoch_count;
                    scan.oc_windows.push_back(std::move(record));
                }
            }
            if (rows.empty()) {
                prn.status = "empty";
            } else if (prn.epochs_with_sisaoe == 0) {
                prn.status = "no_sisaoe";
            }
        } catch (const std::exception& error) {
            prn.status = "parse_failed";
            prn.note = error.what();
        }
        scan.prns.push_back(std::move(prn));
    }
    std::sort(scan.prns.begin(), scan.prns.end(),
              [](const PrnDayScan& left, const PrnDayScan& right) { return left.prn < right.prn; });

    for (const auto& prn : scan.prns) {
        scan.total_rows += prn.total_rows;
        scan.valid_rows += prn.valid_rows;
        scan.invalid_rows += prn.invalid_rows;
        scan.epochs_with_sisaoe += prn.epochs_with_sisaoe;
        scan.fault_epoch_count += prn.fault_epoch_count;
        scan.suspect_epoch_count += prn.suspect_epoch_count;
        scan.oc_suspect_epoch_count += prn.oc_suspect_epoch_count;
        if (prn.fault_window_count > 0) ++scan.prns_with_fault;
        scan.max_orbit_plane_error_m = std::max(scan.max_orbit_plane_error_m, prn.max_orbit_plane_error_m);
        scan.max_radial_abs_m = std::max(scan.max_radial_abs_m, prn.max_radial_abs_m);
        scan.max_radial_to_sisaoc_ratio =
            std::max(scan.max_radial_to_sisaoc_ratio, prn.max_radial_to_sisaoc_ratio);
        if (prn.max_error_to_threshold_ratio > scan.max_error_to_threshold_ratio) {
            scan.max_error_to_threshold_ratio = prn.max_error_to_threshold_ratio;
            scan.worst_prn = prn.prn;
        }
        scan.max_error_to_sisaoe_ratio = std::max(scan.max_error_to_sisaoe_ratio, prn.max_error_to_sisaoe_ratio);
    }
    scan.fault_window_count = scan.windows.size();
    scan.suspect_window_count = scan.suspect_windows.size();
    scan.oc_suspect_window_count = scan.oc_windows.size();
    if (scan.worst_prn.empty() && !scan.prns.empty()) scan.worst_prn = scan.prns.front().prn;
    return scan;
}

// ---------------------------------------------------------------- ledger

std::string ledger_line(const BatchDayRecord& record, const std::string& signature) {
    std::ostringstream out;
    out << "{\"date_utc\":" << quote(time::format_date(record.date))
        << ",\"doy\":" << time::day_of_year(record.date)
        << ",\"status\":" << quote(record.status)
        << ",\"module1\":" << quote(record.module1_status)
        << ",\"module2\":" << quote(record.module2_status)
        << ",\"prn_files\":" << record.prn_files
        << ",\"valid_rows\":" << record.valid_rows
        << ",\"invalid_rows\":" << record.invalid_rows
        << ",\"epochs_with_sisaoe\":" << record.epochs_with_sisaoe
        << ",\"fault_windows\":" << record.fault_window_count
        << ",\"fault_epochs\":" << record.fault_epoch_count
        << ",\"prns_with_fault\":" << record.prns_with_fault
        << ",\"suspect_windows\":" << record.suspect_window_count
        << ",\"suspect_epochs\":" << record.suspect_epoch_count
        << ",\"oc_suspect_windows\":" << record.oc_suspect_window_count
        << ",\"oc_suspect_epochs\":" << record.oc_suspect_epoch_count
        << ",\"max_error_m\":" << number(record.max_orbit_plane_error_m)
        << ",\"max_ratio\":" << number(record.max_error_to_threshold_ratio)
        << ",\"max_sisaoe_ratio\":" << number(record.max_error_to_sisaoe_ratio)
        << ",\"max_radial_abs_m\":" << number(record.max_radial_abs_m)
        << ",\"max_radial_to_sisaoc_ratio\":" << number(record.max_radial_to_sisaoc_ratio)
        << ",\"worst_prn\":" << quote(record.worst_prn)
        << ",\"station_stage\":" << quote(record.station_stage)
        << ",\"note\":" << quote(record.note)
        << ",\"signature\":" << quote(signature)
        << ",\"finished_at_utc\":" << quote(record.finished_at_utc) << "}\n";
    return out.str();
}

std::map<std::string, BatchDayRecord> read_ledger(const std::filesystem::path& path,
                                                  const std::string& signature,
                                                  bool& signature_mismatch,
                                                  logging::Logger& logger) {
    std::map<std::string, BatchDayRecord> records;
    signature_mismatch = false;
    if (!std::filesystem::exists(path)) return records;
    std::istringstream input(io::read_text(path));
    std::string line;
    std::size_t line_number = 0;
    while (std::getline(input, line)) {
        ++line_number;
        if (line.empty()) continue;
        try {
            const auto value = json::parse(line);
            const auto* signature_node = value.find("signature");
            if (signature_node == nullptr || signature_node->as_string("signature") != signature) {
                signature_mismatch = true;
                logger.warn("batch ledger " + io::relative_path_text(path) +
                            " was produced with a different processing signature; ignoring it");
                return {};
            }
            BatchDayRecord record;
            record.date = time::parse_date(value.require("date_utc", "ledger").as_string("ledger.date_utc"),
                                           "ledger.date_utc");
            record.status = value.require("status", "ledger").as_string("ledger.status");
            auto text = [&](const char* key) -> std::string {
                const auto* node = value.find(key);
                return node != nullptr ? node->as_string("ledger." + std::string(key)) : std::string();
            };
            auto count = [&](const char* key) -> std::size_t {
                const auto* node = value.find(key);
                return node != nullptr ? static_cast<std::size_t>(node->as_int64("ledger." + std::string(key))) : 0;
            };
            auto real = [&](const char* key) -> double {
                const auto* node = value.find(key);
                return node != nullptr ? node->as_number("ledger." + std::string(key)) : 0.0;
            };
            record.module1_status = text("module1");
            record.module2_status = text("module2");
            record.prn_files = count("prn_files");
            record.valid_rows = count("valid_rows");
            record.invalid_rows = count("invalid_rows");
            record.epochs_with_sisaoe = count("epochs_with_sisaoe");
            record.fault_window_count = count("fault_windows");
            record.fault_epoch_count = count("fault_epochs");
            record.prns_with_fault = count("prns_with_fault");
            record.suspect_window_count = count("suspect_windows");
            record.suspect_epoch_count = count("suspect_epochs");
            record.oc_suspect_window_count = count("oc_suspect_windows");
            record.oc_suspect_epoch_count = count("oc_suspect_epochs");
            record.max_orbit_plane_error_m = real("max_error_m");
            record.max_error_to_threshold_ratio = real("max_ratio");
            record.max_error_to_sisaoe_ratio = real("max_sisaoe_ratio");
            record.max_radial_abs_m = real("max_radial_abs_m");
            record.max_radial_to_sisaoc_ratio = real("max_radial_to_sisaoc_ratio");
            record.worst_prn = text("worst_prn");
            record.station_stage = text("station_stage");
            record.note = text("note");
            record.finished_at_utc = text("finished_at_utc");
            records[time::format_date(record.date)] = record;
        } catch (const std::exception& error) {
            logger.warn("ignoring malformed batch ledger line " + std::to_string(line_number) + ": " + error.what());
        }
    }
    return records;
}

// ---------------------------------------------------------------- database writers

void write_windows_csv(const std::filesystem::path& path, const std::vector<WindowRecord>& windows) {
    std::ostringstream out;
    out << "event_id,date_utc,doy,prn,window_index,bdt_week,start_utc,end_utc,start_bdt_seconds,"
           "end_bdt_seconds,duration_sec,fault_epoch_count,max_orbit_plane_error_m,"
           "mean_orbit_plane_error_m,peak_utc,sisai_oe_at_max_ratio,sisa_oe_m_at_max_ratio,"
           "threshold_m_at_max_ratio,max_error_to_threshold_ratio,sismai_at_max_ratio,"
           "health_at_max_ratio,integrity_flags_at_max_ratio,dif_at_max_ratio,sif_at_max_ratio,"
           "aif_at_max_ratio,epochs_with_integrity_flag\n";
    for (const auto& window : windows) {
        out << window.event_id << ',' << csv_cell(window.date_utc) << ',' << window.doy << ','
            << csv_cell(window.prn) << ',' << window.window_index << ',' << window.bdt_week << ','
            << csv_cell(window.start_utc) << ',' << csv_cell(window.end_utc) << ','
            << window.start_bdt_seconds << ',' << window.end_bdt_seconds << ','
            << (window.end_bdt_seconds - window.start_bdt_seconds) << ',' << window.fault_epoch_count << ','
            << number(window.max_orbit_plane_error_m) << ',' << number(window.mean_orbit_plane_error_m) << ','
            << csv_cell(window.peak_utc) << ','
            << (window.has_sisai_oe_at_max_ratio ? number(window.sisai_oe_at_max_ratio, 0) : std::string())
            << ',' << number(window.sisa_oe_m_at_max_ratio) << ','
            << number(window.threshold_m_at_max_ratio) << ',' << number(window.max_error_to_threshold_ratio)
            << ',' << (window.has_integrity_at_max_ratio ? number(window.sismai_at_max_ratio, 0) : std::string())
            << ',' << int_cell(window.health_at_max_ratio, window.has_integrity_at_max_ratio)
            << ',' << int_cell(window.integrity_flags_at_max_ratio, window.has_integrity_at_max_ratio)
            << ',' << int_cell(window.dif_at_max_ratio, window.has_integrity_at_max_ratio)
            << ',' << int_cell(window.sif_at_max_ratio, window.has_integrity_at_max_ratio)
            << ',' << int_cell(window.aif_at_max_ratio, window.has_integrity_at_max_ratio)
            << ',' << window.epochs_with_integrity_flag << '\n';
    }
    io::write_text(path, out.str());
}

void write_epochs_csv(const std::filesystem::path& path, const std::vector<WindowRecord>& windows) {
    std::ostringstream out;
    out << "event_id,date_utc,doy,prn,window_index,epoch_utc,bdt_week,bdt_sow,bdt_seconds,"
           "orbit_plane_error_m,radial_m,along_track_m,cross_track_m,sisai_oe,sisa_oe_m,threshold_m,"
           "error_to_threshold_ratio,sismai,health,integrity_flags,dif,sif,aif\n";
    for (const auto& window : windows) {
        for (const auto& epoch : window.epochs) {
            out << epoch.event_id << ',' << csv_cell(epoch.date_utc) << ',' << epoch.doy << ','
                << csv_cell(epoch.prn) << ',' << epoch.window_index << ',' << csv_cell(epoch.epoch_utc)
                << ',' << epoch.bdt_week << ',' << number(epoch.bdt_sow, 3) << ','
                << epoch.bdt_seconds << ',' << number(epoch.orbit_plane_error_m) << ','
                << number(epoch.radial_m) << ',' << number(epoch.along_track_m) << ','
                << number(epoch.cross_track_m) << ','
                << (epoch.has_sisai_oe ? number(epoch.sisai_oe, 0) : std::string()) << ','
                << number(epoch.sisa_oe_m) << ',' << number(epoch.threshold_m) << ','
                << number(epoch.error_to_threshold_ratio) << ','
                << (epoch.has_integrity ? number(epoch.sismai, 0) : std::string()) << ','
                << int_cell(epoch.health, epoch.has_integrity) << ','
                << int_cell(epoch.integrity_flags, epoch.has_integrity) << ','
                << int_cell(epoch.dif, epoch.has_integrity) << ','
                << int_cell(epoch.sif, epoch.has_integrity) << ','
                << int_cell(epoch.aif, epoch.has_integrity) << '\n';
        }
    }
    io::write_text(path, out.str());
}

void write_oc_windows_csv(const std::filesystem::path& path, const std::vector<OcWindowRecord>& windows) {
    std::ostringstream out;
    out << "event_id,date_utc,doy,prn,window_index,bdt_week,start_utc,end_utc,start_bdt_seconds,"
           "end_bdt_seconds,duration_sec,oc_epoch_count,max_radial_abs_m,mean_radial_abs_m,peak_utc,"
           "sisa_oc_m_at_max_ratio,threshold_m_at_max_ratio,max_radial_to_threshold_ratio,"
           "sismai_at_max_ratio,health_at_max_ratio,integrity_flags_at_max_ratio,dif_at_max_ratio,"
           "sif_at_max_ratio,aif_at_max_ratio,epochs_with_integrity_flag\n";
    for (const auto& window : windows) {
        out << window.event_id << ',' << csv_cell(window.date_utc) << ',' << window.doy << ','
            << csv_cell(window.prn) << ',' << window.window_index << ',' << window.bdt_week << ','
            << csv_cell(window.start_utc) << ',' << csv_cell(window.end_utc) << ','
            << window.start_bdt_seconds << ',' << window.end_bdt_seconds << ','
            << (window.end_bdt_seconds - window.start_bdt_seconds) << ',' << window.epoch_count << ','
            << number(window.max_radial_abs_m) << ',' << number(window.mean_radial_abs_m) << ','
            << csv_cell(window.peak_utc) << ',' << number(window.sisa_oc_m_at_max_ratio) << ','
            << number(window.threshold_m_at_max_ratio) << ','
            << number(window.max_radial_to_threshold_ratio) << ','
            << (window.has_integrity_at_max_ratio ? number(window.sismai_at_max_ratio, 0) : std::string())
            << ',' << int_cell(window.health_at_max_ratio, window.has_integrity_at_max_ratio)
            << ',' << int_cell(window.integrity_flags_at_max_ratio, window.has_integrity_at_max_ratio)
            << ',' << int_cell(window.dif_at_max_ratio, window.has_integrity_at_max_ratio)
            << ',' << int_cell(window.sif_at_max_ratio, window.has_integrity_at_max_ratio)
            << ',' << int_cell(window.aif_at_max_ratio, window.has_integrity_at_max_ratio)
            << ',' << window.epochs_with_integrity_flag << '\n';
    }
    io::write_text(path, out.str());
}

void write_oc_epochs_csv(const std::filesystem::path& path, const std::vector<OcWindowRecord>& windows) {
    std::ostringstream out;
    out << "event_id,date_utc,doy,prn,window_index,epoch_utc,bdt_week,bdt_sow,bdt_seconds,"
           "radial_abs_m,radial_m,along_track_m,cross_track_m,sisa_oc_m,threshold_m,"
           "radial_to_threshold_ratio,sisai_ocb,sisai_oc1,sisai_oc2,dt_since_top_s,oc_terms,"
           "sismai,health,integrity_flags,dif,sif,aif\n";
    for (const auto& window : windows) {
        for (const auto& epoch : window.epochs) {
            out << epoch.event_id << ',' << csv_cell(epoch.date_utc) << ',' << epoch.doy << ','
                << csv_cell(epoch.prn) << ',' << epoch.window_index << ',' << csv_cell(epoch.epoch_utc)
                << ',' << epoch.bdt_week << ',' << number(epoch.bdt_sow, 3) << ','
                << epoch.bdt_seconds << ',' << number(epoch.radial_abs_m) << ','
                << number(epoch.radial_m) << ',' << number(epoch.along_track_m) << ','
                << number(epoch.cross_track_m) << ',' << number(epoch.sisa_oc_m) << ','
                << number(epoch.threshold_m) << ',' << number(epoch.radial_to_threshold_ratio) << ','
                << number(epoch.sisai_ocb, 0) << ',' << number(epoch.sisai_oc1, 0) << ','
                << number(epoch.sisai_oc2, 0) << ',' << number(epoch.dt_since_top_s, 3) << ','
                << csv_cell(epoch.oc_terms) << ','
                << (epoch.has_integrity ? number(epoch.sismai, 0) : std::string()) << ','
                << int_cell(epoch.health, epoch.has_integrity) << ','
                << int_cell(epoch.integrity_flags, epoch.has_integrity) << ','
                << int_cell(epoch.dif, epoch.has_integrity) << ','
                << int_cell(epoch.sif, epoch.has_integrity) << ','
                << int_cell(epoch.aif, epoch.has_integrity) << '\n';
        }
    }
    io::write_text(path, out.str());
}

void write_daily_csv(const std::filesystem::path& path, const std::vector<BatchDayRecord>& days) {
    std::ostringstream out;
    out << "date_utc,doy,status,module1_status,module2_status,broadcast_file,precise_orbit_file,"
           "prn_files,valid_epochs,invalid_epochs,"
           "epochs_with_sisaoe,fault_epoch_count,fault_window_count,prns_with_fault,"
           "suspect_epoch_count,suspect_window_count,max_error_to_sisaoe_ratio,"
           "oc_suspect_epoch_count,oc_suspect_window_count,max_radial_abs_m,"
           "max_radial_to_sisaoc_ratio,"
           "max_orbit_plane_error_m,max_error_to_threshold_ratio,worst_prn,station_stage,note\n";
    for (const auto& day : days) {
        out << csv_cell(time::format_date(day.date)) << ',' << time::day_of_year(day.date) << ','
            << csv_cell(day.status) << ',' << csv_cell(day.module1_status) << ','
            << csv_cell(day.module2_status) << ',' << csv_cell(day.broadcast_file) << ','
            << csv_cell(day.precise_orbit_file) << ',' << day.prn_files << ',' << day.valid_rows << ','
            << day.invalid_rows << ',' << day.epochs_with_sisaoe << ',' << day.fault_epoch_count << ','
            << day.fault_window_count << ',' << day.prns_with_fault << ','
            << day.suspect_epoch_count << ',' << day.suspect_window_count << ','
            << number(day.max_error_to_sisaoe_ratio) << ','
            << day.oc_suspect_epoch_count << ',' << day.oc_suspect_window_count << ','
            << number(day.max_radial_abs_m) << ',' << number(day.max_radial_to_sisaoc_ratio) << ','
            << number(day.max_orbit_plane_error_m) << ',' << number(day.max_error_to_threshold_ratio) << ','
            << csv_cell(day.worst_prn) << ',' << csv_cell(day.station_stage) << ',' << csv_cell(day.note)
            << '\n';
    }
    io::write_text(path, out.str());
}

void write_prn_daily_csv(const std::filesystem::path& path, const std::vector<PrnDayScan>& prns) {
    std::ostringstream out;
    out << "date_utc,doy,prn,source_file,total_rows,valid_epochs,invalid_epochs,epochs_with_sisaoe,"
           "max_orbit_plane_error_m,max_orbit_plane_error_utc,sisai_oe_min,sisai_oe_max,sisa_oe_min_m,"
           "sisa_oe_max_m,max_error_to_threshold_ratio,max_error_to_sisaoe_ratio,fault_epoch_count,"
           "fault_window_count,suspect_epoch_count,suspect_window_count,oc_suspect_epoch_count,"
           "oc_suspect_window_count,max_radial_abs_m,max_radial_to_sisaoc_ratio,status,"
           "invalid_reasons,note\n";
    for (const auto& prn : prns) {
        out << csv_cell(prn.date_utc) << ',' << prn.doy << ',' << csv_cell(prn.prn) << ','
            << csv_cell(prn.source_file) << ',' << prn.total_rows << ',' << prn.valid_rows << ','
            << prn.invalid_rows << ',' << prn.epochs_with_sisaoe << ','
            << number(prn.max_orbit_plane_error_m) << ',' << csv_cell(prn.max_orbit_plane_error_utc) << ','
            << (prn.has_sisai_oe_range ? number(prn.sisai_oe_min, 0) : std::string()) << ','
            << (prn.has_sisai_oe_range ? number(prn.sisai_oe_max, 0) : std::string()) << ','
            << (prn.has_sisa_oe_range ? number(prn.sisa_oe_min_m) : std::string()) << ','
            << (prn.has_sisa_oe_range ? number(prn.sisa_oe_max_m) : std::string()) << ','
            << number(prn.max_error_to_threshold_ratio) << ',' << number(prn.max_error_to_sisaoe_ratio) << ','
            << prn.fault_epoch_count << ',' << prn.fault_window_count << ','
            << prn.suspect_epoch_count << ',' << prn.suspect_window_count << ','
            << prn.oc_suspect_epoch_count << ',' << prn.oc_suspect_window_count << ','
            << number(prn.max_radial_abs_m) << ',' << number(prn.max_radial_to_sisaoc_ratio) << ','
            << csv_cell(prn.status) << ',' << csv_cell(invalid_reasons_text(prn.invalid_reasons)) << ','
            << csv_cell(prn.note) << '\n';
    }
    io::write_text(path, out.str());
}

void write_database_json(const std::filesystem::path& path, const config::Config& config,
                         const std::vector<BatchDayRecord>& days,
                         const std::vector<WindowRecord>& windows,
                         const std::vector<WindowRecord>& suspect_windows,
                         const std::vector<OcWindowRecord>& oc_windows,
                         const BatchDatabaseResult& result, const std::string& run_id) {
    const bool complete = result.days_ok > 0 && result.days_failed == 0 && result.days_without_output == 0;
    std::ostringstream out;
    out << "{\n";
    out << "  \"schema_version\": 2,\n";
    out << "  \"application\": " << quote(std::string(kApplicationName)) << ",\n";
    out << "  \"application_version\": " << quote(std::string(kApplicationVersion)) << ",\n";
    out << "  \"run_id\": " << quote(run_id) << ",\n";
    out << "  \"generated_at_utc\": " << quote(time::now_utc_iso8601()) << ",\n";
    out << "  \"database\": \"suspected_bds_sis_faults\",\n";
    out << "  \"year\": " << config.batch.start_date.year << ",\n";
    out << "  \"date_range\": {\"start_utc\": " << quote(time::format_date(config.batch.start_date))
        << ", \"end_utc\": " << quote(time::format_date(config.batch.end_date))
        << ", \"days\": " << result.days_total << "},\n";
    out << "  \"criterion\": {\n";
    out << "    \"name\": \"orbit_plane_error_exceeds_sisaoe_envelope\",\n";
    out << "    \"expression\": \"sqrt(along_track_m^2 + cross_track_m^2) > sisai_threshold_factor * SISAoe(SISAI_oe)\",\n";
    out << "    \"sisai_threshold_factor\": " << number(config.processing.sisai_threshold_factor) << ",\n";
    out << "    \"sisai_mapping\": \"Jian et al. 2026, Table 2 upper bound of the declared SISAI level\",\n";
    out << "    \"scope\": \"orbit plane (along-track/cross-track) only; radial and clock are excluded\",\n";
    out << "    \"clock_included\": false,\n";
    out << "    \"full_iure\": false,\n";
    out << "    \"note\": \"fault events use the paper criterion; they are not confirmed SIS faults without station-side IURE\"\n";
    out << "  },\n";
    out << "  \"screening_criterion\": {\n";
    out << "    \"name\": \"error_above_declared_sisaoe\",\n";
    out << "    \"expression\": \"sqrt(along_track_m^2 + cross_track_m^2) > screening_factor * SISAoe(SISAI_oe)\",\n";
    out << "    \"screening_factor\": " << number(config.batch.screening_factor) << ",\n";
    out << "    \"role\": \"watchlist for review; not a confirmed fault criterion\",\n";
    out << "    \"note\": \"suspect windows overlapping a fault window are omitted\"\n";
    out << "  },\n";
    out << "  \"oc_screening_criterion\": {\n";
    out << "    \"name\": \"radial_error_above_sisaoc_envelope\",\n";
    out << "    \"expression\": \"abs(radial_m) > oc_screening_factor * SISAoc\",\n";
    out << "    \"oc_screening_factor\": " << number(config.batch.oc_screening_factor) << ",\n";
    out << "    \"sisaoc_expression\": \"SISAocb + SISAoc1*dt, dt>93600 adds 0.5*SISAoc2*(dt-93600)^2, dt=t-t_op\",\n";
    out << "    \"sisaoc1_constant_n\": " << config.processing.sisa_oc1_constant_n << ",\n";
    out << "    \"scope\": \"radial orbit only; SISAoc also bounds clock bias, so this is a proxy, not the paper |R-C| test\",\n";
    out << "    \"clock_included\": false\n";
    out << "  },\n";
    out << "  \"processing_signature\": " << quote(processing_signature(config)) << ",\n";
    out << "  \"status\": " << quote(complete ? "ok" : "partial") << ",\n";
    out << "  \"counts\": {\n";
    out << "    \"days_ok\": " << result.days_ok << ",\n";
    out << "    \"days_failed\": " << result.days_failed << ",\n";
    out << "    \"days_without_output\": " << result.days_without_output << ",\n";
    out << "    \"prn_files\": " << result.prn_file_count << ",\n";
    out << "    \"valid_epochs\": " << result.valid_epochs << ",\n";
    out << "    \"fault_epochs\": " << result.fault_epoch_count << ",\n";
    out << "    \"fault_windows\": " << result.fault_window_count << ",\n";
    out << "    \"suspect_epochs\": " << result.suspect_epoch_count << ",\n";
    out << "    \"suspect_windows\": " << result.suspect_window_count << ",\n";
    out << "    \"oc_suspect_epochs\": " << result.oc_suspect_epoch_count << ",\n";
    out << "    \"oc_suspect_windows\": " << result.oc_suspect_window_count << "\n";
    out << "  },\n";
    out << "  \"files\": {\n";
    out << "    \"windows_csv\": " << quote(io::relative_path_text(result.windows_csv)) << ",\n";
    out << "    \"epochs_csv\": " << quote(io::relative_path_text(result.epochs_csv)) << ",\n";
    out << "    \"suspect_windows_csv\": " << quote(io::relative_path_text(result.suspect_windows_csv)) << ",\n";
    out << "    \"suspect_epochs_csv\": " << quote(io::relative_path_text(result.suspect_epochs_csv)) << ",\n";
    out << "    \"oc_suspect_windows_csv\": "
        << quote(io::relative_path_text(result.oc_suspect_windows_csv)) << ",\n";
    out << "    \"oc_suspect_epochs_csv\": "
        << quote(io::relative_path_text(result.oc_suspect_epochs_csv)) << ",\n";
    out << "    \"daily_csv\": " << quote(io::relative_path_text(result.daily_csv)) << ",\n";
    out << "    \"prn_daily_csv\": " << quote(io::relative_path_text(result.prn_daily_csv)) << "\n";
    out << "  },\n";
    out << "  \"days\": [\n";
    for (std::size_t i = 0; i < days.size(); ++i) {
        const auto& day = days[i];
        out << "    {\"date_utc\":" << quote(time::format_date(day.date))
            << ",\"doy\":" << time::day_of_year(day.date)
            << ",\"status\":" << quote(day.status)
            << ",\"module1\":" << quote(day.module1_status)
            << ",\"module2\":" << quote(day.module2_status)
            << ",\"broadcast_file\":" << quote(day.broadcast_file)
            << ",\"precise_orbit_file\":" << quote(day.precise_orbit_file)
            << ",\"prn_files\":" << day.prn_files
            << ",\"valid_epochs\":" << day.valid_rows
            << ",\"invalid_epochs\":" << day.invalid_rows
            << ",\"epochs_with_sisaoe\":" << day.epochs_with_sisaoe
            << ",\"fault_epochs\":" << day.fault_epoch_count
            << ",\"fault_windows\":" << day.fault_window_count
            << ",\"prns_with_fault\":" << day.prns_with_fault
            << ",\"suspect_epochs\":" << day.suspect_epoch_count
            << ",\"suspect_windows\":" << day.suspect_window_count
            << ",\"oc_suspect_epochs\":" << day.oc_suspect_epoch_count
            << ",\"oc_suspect_windows\":" << day.oc_suspect_window_count
            << ",\"max_orbit_plane_error_m\":" << number(day.max_orbit_plane_error_m)
            << ",\"max_error_to_threshold_ratio\":" << number(day.max_error_to_threshold_ratio)
            << ",\"max_error_to_sisaoe_ratio\":" << number(day.max_error_to_sisaoe_ratio)
            << ",\"max_radial_abs_m\":" << number(day.max_radial_abs_m)
            << ",\"max_radial_to_sisaoc_ratio\":" << number(day.max_radial_to_sisaoc_ratio)
            << ",\"worst_prn\":" << quote(day.worst_prn)
            << ",\"station_stage\":" << quote(day.station_stage)
            << ",\"note\":" << quote(day.note) << '}';
        if (i + 1 != days.size()) out << ',';
        out << '\n';
    }
    out << "  ],\n";
    const auto write_window_array = [&out](const char* key, const std::vector<WindowRecord>& records) {
        out << "  \"" << key << "\": [\n";
        for (std::size_t i = 0; i < records.size(); ++i) {
            const auto& window = records[i];
            out << "    {\"event_id\":" << window.event_id
                << ",\"date_utc\":" << quote(window.date_utc)
                << ",\"doy\":" << window.doy
                << ",\"prn\":" << quote(window.prn)
                << ",\"window_index\":" << window.window_index
                << ",\"start_utc\":" << quote(window.start_utc)
                << ",\"end_utc\":" << quote(window.end_utc)
                << ",\"peak_utc\":" << quote(window.peak_utc)
                << ",\"start_bdt_seconds\":" << window.start_bdt_seconds
                << ",\"end_bdt_seconds\":" << window.end_bdt_seconds
                << ",\"fault_epoch_count\":" << window.fault_epoch_count
                << ",\"max_orbit_plane_error_m\":" << number(window.max_orbit_plane_error_m)
                << ",\"mean_orbit_plane_error_m\":" << number(window.mean_orbit_plane_error_m)
                << ",\"threshold_m_at_max_ratio\":" << number(window.threshold_m_at_max_ratio)
                << ",\"max_error_to_threshold_ratio\":" << number(window.max_error_to_threshold_ratio) << '}';
            if (i + 1 != records.size()) out << ',';
            out << '\n';
        }
        out << "  ],\n";
    };
    write_window_array("fault_windows", windows);
    write_window_array("suspect_windows", suspect_windows);
    out << "  \"oc_suspect_windows\": [\n";
    for (std::size_t i = 0; i < oc_windows.size(); ++i) {
        const auto& window = oc_windows[i];
        out << "    {\"event_id\":" << window.event_id
            << ",\"date_utc\":" << quote(window.date_utc)
            << ",\"doy\":" << window.doy
            << ",\"prn\":" << quote(window.prn)
            << ",\"window_index\":" << window.window_index
            << ",\"start_utc\":" << quote(window.start_utc)
            << ",\"end_utc\":" << quote(window.end_utc)
            << ",\"peak_utc\":" << quote(window.peak_utc)
            << ",\"start_bdt_seconds\":" << window.start_bdt_seconds
            << ",\"end_bdt_seconds\":" << window.end_bdt_seconds
            << ",\"oc_epoch_count\":" << window.epoch_count
            << ",\"max_radial_abs_m\":" << number(window.max_radial_abs_m)
            << ",\"mean_radial_abs_m\":" << number(window.mean_radial_abs_m)
            << ",\"sisa_oc_m_at_max_ratio\":" << number(window.sisa_oc_m_at_max_ratio)
            << ",\"threshold_m_at_max_ratio\":" << number(window.threshold_m_at_max_ratio)
            << ",\"max_radial_to_threshold_ratio\":" << number(window.max_radial_to_threshold_ratio)
            << '}';
        if (i + 1 != oc_windows.size()) out << ',';
        out << '\n';
    }
    out << "  ],\n";
    out << "  \"status_detail\": \"fault_windows use 4.42 x SISAoe; suspect_windows use the configured screening factor; oc_suspect_windows use |radial| vs the SISAoc envelope\"\n";
    out << "}\n";
    io::write_text(path, out.str());
}

void write_batch_run_metadata(const std::filesystem::path& path, const BatchResult& result,
                              const config::Config& config, const std::filesystem::path& config_path,
                              const std::string& started_at, bool success) {
    std::ostringstream out;
    out << "{\n  \"run_id\": " << quote(result.run_id) << ",\n";
    out << "  \"application\": " << quote(std::string(kApplicationName)) << ",\n";
    out << "  \"application_version\": " << quote(std::string(kApplicationVersion)) << ",\n";
    out << "  \"module\": \"batch\",\n";
    out << "  \"status\": " << quote(success ? "success" : "failed") << ",\n";
    out << "  \"started_at_utc\": " << quote(started_at) << ",\n";
    out << "  \"finished_at_utc\": " << quote(time::now_utc_iso8601()) << ",\n";
    out << "  \"config_source\": " << quote(io::relative_path_text(config_path)) << ",\n";
    out << "  \"config_snapshot\": \"config.yaml\",\n";
    out << "  \"config_sha256\": "
        << quote(std::filesystem::exists(config_path) ? io::sha256_hex(config_path) : "") << ",\n";
    out << "  \"date_range\": {\"start_utc\": " << quote(time::format_date(config.batch.start_date))
        << ", \"end_utc\": " << quote(time::format_date(config.batch.end_date)) << "},\n";
    out << "  \"download_mode\": " << quote(config.batch.download) << ",\n";
    out << "  \"processed_days\": " << result.processed_days << ",\n";
    out << "  \"reused_days\": " << result.reused_days << ",\n";
    out << "  \"failed_days\": " << result.failed_days << ",\n";
    out << "  \"days_total\": " << result.database.days_total << ",\n";
    out << "  \"days_ok\": " << result.database.days_ok << ",\n";
    out << "  \"days_failed\": " << result.database.days_failed << ",\n";
    out << "  \"days_without_output\": " << result.database.days_without_output << ",\n";
    out << "  \"fault_windows\": " << result.database.fault_window_count << ",\n";
    out << "  \"fault_epochs\": " << result.database.fault_epoch_count << ",\n";
    out << "  \"suspect_windows\": " << result.database.suspect_window_count << ",\n";
    out << "  \"suspect_epochs\": " << result.database.suspect_epoch_count << ",\n";
    out << "  \"oc_suspect_windows\": " << result.database.oc_suspect_window_count << ",\n";
    out << "  \"oc_suspect_epochs\": " << result.database.oc_suspect_epoch_count << ",\n";
    out << "  \"database_json\": " << quote(io::relative_path_text(result.database.json_path)) << ",\n";
    out << "  \"windows_csv\": " << quote(io::relative_path_text(result.database.windows_csv)) << ",\n";
    out << "  \"epochs_csv\": " << quote(io::relative_path_text(result.database.epochs_csv)) << ",\n";
    out << "  \"suspect_windows_csv\": "
        << quote(io::relative_path_text(result.database.suspect_windows_csv)) << ",\n";
    out << "  \"suspect_epochs_csv\": "
        << quote(io::relative_path_text(result.database.suspect_epochs_csv)) << ",\n";
    out << "  \"oc_suspect_windows_csv\": "
        << quote(io::relative_path_text(result.database.oc_suspect_windows_csv)) << ",\n";
    out << "  \"oc_suspect_epochs_csv\": "
        << quote(io::relative_path_text(result.database.oc_suspect_epochs_csv)) << ",\n";
    out << "  \"daily_csv\": " << quote(io::relative_path_text(result.database.daily_csv)) << ",\n";
    out << "  \"iure_implemented\": false\n}\n";
    io::write_text(path, out.str());
}

std::string module1_failure_note(const Module1Result& result) {
    std::string note;
    for (const auto& product : result.products) {
        if (product.valid) continue;
        if (!note.empty()) note += "; ";
        note += data::product_kind_name(product.kind) + ": " +
                (product.error.empty() ? "unavailable" : product.error);
    }
    if (note.empty()) note = "module 1 failed without product details";
    return note;
}

}  // namespace

std::vector<time::CivilDate> enumerate_dates(const time::CivilDate& start, const time::CivilDate& end) {
    if (!time::is_valid_date(start) || !time::is_valid_date(end)) {
        throw std::runtime_error("enumerate_dates: invalid date range");
    }
    if (day_index(end) < day_index(start)) {
        throw std::runtime_error("enumerate_dates: end date is before start date");
    }
    std::vector<time::CivilDate> dates;
    for (time::CivilDate date = start;; date = time::add_days(date, 1)) {
        dates.push_back(date);
        if (day_index(date) == day_index(end)) break;
        if (dates.size() > 400) throw std::runtime_error("enumerate_dates: range longer than 400 days");
    }
    return dates;
}

BatchDatabaseResult build_fault_database(const config::Config& config,
                                         const std::map<std::string, BatchDayRecord>& day_records,
                                         const std::string& run_id, logging::Logger& logger) {
    BatchDatabaseResult result;
    const auto converter = config::make_time_converter(config.time);
    io::ensure_directory(config.batch.db_dir);
    result.json_path = database_file(config, "", ".json");
    result.windows_csv = database_file(config, "windows", ".csv");
    result.epochs_csv = database_file(config, "epochs", ".csv");
    result.suspect_windows_csv = database_file(config, "suspect_windows", ".csv");
    result.suspect_epochs_csv = database_file(config, "suspect_epochs", ".csv");
    result.oc_suspect_windows_csv = database_file(config, "oc_suspect_windows", ".csv");
    result.oc_suspect_epochs_csv = database_file(config, "oc_suspect_epochs", ".csv");
    result.daily_csv = database_file(config, "daily", ".csv");
    result.prn_daily_csv = database_file(config, "prn_daily", ".csv");

    const auto dates = enumerate_dates(config.batch.start_date, config.batch.end_date);
    std::vector<BatchDayRecord> days;
    std::vector<PrnDayScan> prns;
    std::vector<WindowRecord> windows;
    std::vector<WindowRecord> suspect_windows;
    std::vector<OcWindowRecord> oc_windows;
    std::size_t event_id = 0;
    std::size_t suspect_event_id = 0;
    std::size_t oc_event_id = 0;

    for (const auto& date : dates) {
        DayScan scan = scan_day(config, date, converter);
        const std::string key = time::format_date(date);
        BatchDayRecord day;
        day.date = date;
        const auto it = day_records.find(key);
        if (it != day_records.end()) day = it->second;
        day.date = date;
        day.prn_files = scan.prn_files;
        day.valid_rows = scan.valid_rows;
        day.invalid_rows = scan.invalid_rows;
        day.epochs_with_sisaoe = scan.epochs_with_sisaoe;
        day.fault_epoch_count = scan.fault_epoch_count;
        day.fault_window_count = scan.fault_window_count;
        day.prns_with_fault = scan.prns_with_fault;
        day.suspect_epoch_count = scan.suspect_epoch_count;
        day.suspect_window_count = scan.suspect_window_count;
        day.oc_suspect_epoch_count = scan.oc_suspect_epoch_count;
        day.oc_suspect_window_count = scan.oc_suspect_window_count;
        day.max_orbit_plane_error_m = scan.max_orbit_plane_error_m;
        day.max_error_to_threshold_ratio = scan.max_error_to_threshold_ratio;
        day.max_error_to_sisaoe_ratio = scan.max_error_to_sisaoe_ratio;
        day.max_radial_abs_m = scan.max_radial_abs_m;
        day.max_radial_to_sisaoc_ratio = scan.max_radial_to_sisaoc_ratio;
        if (!scan.worst_prn.empty()) day.worst_prn = scan.worst_prn;

        if (scan.prn_files == 0) {
            if (it != day_records.end() && it->second.status == "failed") {
                day.status = "failed";
            } else if (it != day_records.end() && it->second.status == "no_products") {
                day.status = "no_products";
            } else if (it != day_records.end() && it->second.status == "ok") {
                day.status = "missing_output";
            } else if (day.status.empty() || day.status == "pending") {
                day.status = "no_output";
            }
        } else if (day.status.empty() || day.status == "pending") {
            day.status = "scanned";
        }
        fill_product_names(config, date, day);

        for (auto& prn : scan.prns) prns.push_back(prn);
        for (auto& window : scan.windows) {
            window.event_id = ++event_id;
            for (auto& epoch : window.epochs) epoch.event_id = event_id;
            windows.push_back(std::move(window));
        }
        for (auto& window : scan.suspect_windows) {
            window.event_id = ++suspect_event_id;
            for (auto& epoch : window.epochs) epoch.event_id = suspect_event_id;
            suspect_windows.push_back(std::move(window));
        }
        for (auto& window : scan.oc_windows) {
            window.event_id = ++oc_event_id;
            for (auto& epoch : window.epochs) epoch.event_id = oc_event_id;
            oc_windows.push_back(std::move(window));
        }
        days.push_back(day);
        ++result.days_total;
        if (day.status == "ok" || day.status == "scanned") {
            ++result.days_ok;
        } else if (day.status == "failed") {
            ++result.days_failed;
        } else {
            ++result.days_without_output;
        }
        result.prn_file_count += scan.prn_files;
        result.valid_epochs += scan.valid_rows;
        result.fault_epoch_count += scan.fault_epoch_count;
        result.fault_window_count += scan.fault_window_count;
        result.suspect_epoch_count += scan.suspect_epoch_count;
        result.suspect_window_count += scan.suspect_window_count;
        result.oc_suspect_epoch_count += scan.oc_suspect_epoch_count;
        result.oc_suspect_window_count += scan.oc_suspect_window_count;
    }

    result.windows_csv = write_csv_or_alternate(
        result.windows_csv, [&](const std::filesystem::path& path) { write_windows_csv(path, windows); }, logger);
    result.suspect_windows_csv = write_csv_or_alternate(
        result.suspect_windows_csv,
        [&](const std::filesystem::path& path) { write_windows_csv(path, suspect_windows); }, logger);
    result.oc_suspect_windows_csv = write_csv_or_alternate(
        result.oc_suspect_windows_csv,
        [&](const std::filesystem::path& path) { write_oc_windows_csv(path, oc_windows); }, logger);
    const std::vector<WindowRecord> empty_windows;
    const std::vector<WindowRecord>& epoch_source = config.batch.write_fault_epochs ? windows : empty_windows;
    const std::vector<WindowRecord>& suspect_epoch_source =
        config.batch.write_fault_epochs ? suspect_windows : empty_windows;
    const std::vector<OcWindowRecord> empty_oc_windows;
    const std::vector<OcWindowRecord>& oc_epoch_source =
        config.batch.write_fault_epochs ? oc_windows : empty_oc_windows;
    result.epochs_csv = write_csv_or_alternate(
        result.epochs_csv,
        [&](const std::filesystem::path& path) { write_epochs_csv(path, epoch_source); }, logger);
    result.suspect_epochs_csv = write_csv_or_alternate(
        result.suspect_epochs_csv,
        [&](const std::filesystem::path& path) { write_epochs_csv(path, suspect_epoch_source); }, logger);
    result.oc_suspect_epochs_csv = write_csv_or_alternate(
        result.oc_suspect_epochs_csv,
        [&](const std::filesystem::path& path) { write_oc_epochs_csv(path, oc_epoch_source); }, logger);
    result.daily_csv = write_csv_or_alternate(
        result.daily_csv, [&](const std::filesystem::path& path) { write_daily_csv(path, days); }, logger);
    result.prn_daily_csv = write_csv_or_alternate(
        result.prn_daily_csv, [&](const std::filesystem::path& path) { write_prn_daily_csv(path, prns); }, logger);
    write_database_json(result.json_path, config, days, windows, suspect_windows, oc_windows, result, run_id);
    logger.info("fault database written: days=" + std::to_string(result.days_total) +
                ", ok=" + std::to_string(result.days_ok) +
                ", failed=" + std::to_string(result.days_failed) +
                ", fault_windows=" + std::to_string(result.fault_window_count) +
                ", fault_epochs=" + std::to_string(result.fault_epoch_count) +
                ", suspect_windows=" + std::to_string(result.suspect_window_count) +
                ", suspect_epochs=" + std::to_string(result.suspect_epoch_count) +
                ", oc_suspect_windows=" + std::to_string(result.oc_suspect_window_count) +
                ", oc_suspect_epochs=" + std::to_string(result.oc_suspect_epoch_count));
    return result;
}

BatchResult run_batch(const config::Config& config, const std::filesystem::path& config_path,
                      logging::Logger& logger) {
    BatchResult result;
    result.run_id = make_run_id();
    result.run_dir = config.storage.output_dir / "runs" / result.run_id;
    io::ensure_directory(result.run_dir);
    const auto batch_log = result.run_dir / "batch.log";
    io::write_text(batch_log, "");
    logger.set_file(batch_log);
    const std::string started_at = time::now_utc_iso8601();
    bool success = false;

    try {
        logger.info("starting batch; run_id=" + result.run_id);
        logger.info("batch range: " + time::format_date(config.batch.start_date) + " .. " +
                    time::format_date(config.batch.end_date) + ", download=" + config.batch.download +
                    ", resume=" + (config.batch.resume ? "true" : "false") +
                    ", station_stage=" + (config.batch.station_stage ? "true" : "false"));
        std::filesystem::copy_file(config_path, result.run_dir / "config.yaml",
                                   std::filesystem::copy_options::overwrite_existing);

        const std::string signature = processing_signature(config);
        const auto dates = enumerate_dates(config.batch.start_date, config.batch.end_date);
        const auto ledger = ledger_path(config);
        io::ensure_directory(config.batch.db_dir);

        bool resume_enabled = config.batch.resume;
        std::map<std::string, BatchDayRecord> records;
        if (resume_enabled) {
            bool signature_mismatch = false;
            records = read_ledger(ledger, signature, signature_mismatch, logger);
            if (signature_mismatch) {
                records.clear();
                resume_enabled = false;
                io::write_text(ledger, "");
                logger.warn("resume disabled for this run because the processing signature changed");
            }
        } else {
            io::write_text(ledger, "");
        }

        const auto converter = config::make_time_converter(config.time);
        for (std::size_t index = 0; index < dates.size(); ++index) {
            const auto& date = dates[index];
            const std::string key = time::format_date(date);
            const std::string progress = "[" + std::to_string(index + 1) + "/" +
                                         std::to_string(dates.size()) + "] " + key;

            if (resume_enabled) {
                const auto it = records.find(key);
                if (it != records.end() && it->second.status == "ok" &&
                    !orbit_diff_files(config, date).empty()) {
                    ++result.reused_days;
                    logger.info(progress + " reused (completed by an earlier batch run)");
                    continue;
                }
            }

            config::Config day = config;
            day.date.utc_date = date;
            day.download.precise.include_clock = config.batch.download_clock;
            BatchDayRecord record;
            record.date = date;
            try {
                bool products_ready = false;
                if (config.batch.download == "never") {
                    products_ready = has_processed_products(day, date);
                    record.module1_status = products_ready ? "not_required" : "missing";
                    if (!products_ready) {
                        record.note = "processed products are missing and batch.download=never";
                    }
                } else if (config.batch.download == "auto" && has_processed_products(day, date)) {
                    products_ready = true;
                    record.module1_status = "reused";
                    logger.info(progress + " module 1 skipped: processed products already cached");
                } else {
                    const auto module1 = run_module1(day, config_path, logger);
                    logger.set_file(batch_log);
                    products_ready = module1.success;
                    record.module1_status = module1.success ? "downloaded" : "failed";
                    if (!module1.success) record.note = module1_failure_note(module1);
                }

                if (!products_ready) {
                    record.status = config.batch.download == "never" ? "no_products" : "failed";
                    logger.error(progress + " products unavailable: " + record.note);
                } else {
                    const auto module2 = run_module2(day, config_path, logger);
                    logger.set_file(batch_log);
                    record.module2_status = module2.success ? "computed" : "failed";
                    if (!module2.success) {
                        record.status = "failed";
                        record.note = "module 2 failed; see " + io::relative_path_text(module2.run_dir);
                    } else {
                        const auto scan = scan_day(day, date, converter);
                        record.status = "ok";
                        record.prn_files = scan.prn_files;
                        record.valid_rows = scan.valid_rows;
                        record.invalid_rows = scan.invalid_rows;
                        record.epochs_with_sisaoe = scan.epochs_with_sisaoe;
                        record.fault_epoch_count = scan.fault_epoch_count;
                        record.fault_window_count = scan.fault_window_count;
                        record.prns_with_fault = scan.prns_with_fault;
                        record.suspect_epoch_count = scan.suspect_epoch_count;
                        record.suspect_window_count = scan.suspect_window_count;
                        record.oc_suspect_epoch_count = scan.oc_suspect_epoch_count;
                        record.oc_suspect_window_count = scan.oc_suspect_window_count;
                        record.max_orbit_plane_error_m = scan.max_orbit_plane_error_m;
                        record.max_error_to_threshold_ratio = scan.max_error_to_threshold_ratio;
                        record.max_error_to_sisaoe_ratio = scan.max_error_to_sisaoe_ratio;
                        record.max_radial_abs_m = scan.max_radial_abs_m;
                        record.max_radial_to_sisaoc_ratio = scan.max_radial_to_sisaoc_ratio;
                        record.worst_prn = scan.worst_prn;
                        if (config.batch.station_stage && scan.fault_window_count > 0) {
                            std::set<std::string> prns_with_windows;
                            for (const auto& prn : scan.prns) {
                                if (prn.fault_window_count > 0) prns_with_windows.insert(prn.prn);
                            }
                            std::string station_status;
                            for (const auto& prn : prns_with_windows) {
                                config::Config prn_config = day;
                                prn_config.satellite.prn = prn;
                                const auto module3 = run_module3_station_stage(prn_config, config_path, logger);
                                logger.set_file(batch_log);
                                if (!station_status.empty()) station_status += "; ";
                                station_status += prn + ":" + (module3.success ? "ok" : "failed");
                            }
                            record.station_stage = station_status;
                        } else if (!config.batch.station_stage) {
                            record.station_stage = "disabled";
                        } else {
                            record.station_stage = "not_triggered";
                        }
                        logger.info(progress + " ok: prn_files=" + std::to_string(record.prn_files) +
                                    ", valid=" + std::to_string(record.valid_rows) +
                                    ", windows=" + std::to_string(record.fault_window_count) +
                                    ", fault_epochs=" + std::to_string(record.fault_epoch_count));
                    }
                }
            } catch (const std::exception& error) {
                record.status = "failed";
                record.note = error.what();
                logger.error(progress + " exception: " + error.what());
            }
            record.finished_at_utc = time::now_utc_iso8601();
            records[key] = record;
            io::append_text(ledger, ledger_line(record, signature));

            if (record.status == "ok") {
                ++result.processed_days;
            } else {
                ++result.failed_days;
                if (!config.batch.continue_on_error) {
                    logger.warn("stopping batch after the first failed day because continue_on_error=false");
                    break;
                }
            }
        }

        result.database = build_fault_database(config, records, result.run_id, logger);
        success = result.database.days_ok > 0 && result.database.days_failed == 0 &&
                  result.database.days_without_output == 0;
        logger.info("batch completed: processed=" + std::to_string(result.processed_days) +
                    ", reused=" + std::to_string(result.reused_days) +
                    ", failed=" + std::to_string(result.failed_days));
        logger.info("database: " + io::relative_path_text(result.database.json_path) + ", windows=" +
                    std::to_string(result.database.fault_window_count) + ", fault_epochs=" +
                    std::to_string(result.database.fault_epoch_count));
    } catch (const std::exception& error) {
        logger.error(std::string("batch exception: ") + error.what());
    }

    result.success = success;
    write_batch_run_metadata(result.run_dir / "run.json", result, config, config_path, started_at, success);
    return result;
}

}  // namespace sis_eval::app
