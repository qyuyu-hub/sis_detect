#include "sis_eval/module3.hpp"

#include "sis_eval/anomaly.hpp"
#include "sis_eval/file_util.hpp"
#include "sis_eval/json.hpp"
#include "sis_eval/rinex_nav.hpp"
#include "sis_eval/rinex_obs.hpp"
#include "sis_eval/spp.hpp"
#include "sis_eval/sp3.hpp"
#include "sis_eval/version.hpp"

#include <algorithm>
#include <cctype>
#include <atomic>
#include <cmath>
#include <filesystem>
#include <iomanip>
#include <map>
#include <sstream>

#include <windows.h>

namespace sis_eval::app {
namespace {

std::string lower(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(),
                   [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    return value;
}

std::string make_run_id() {
    std::string stamp = time::now_utc_iso8601();
    stamp.erase(std::remove_if(stamp.begin(), stamp.end(), [](char ch) {
                    return ch == '-' || ch == ':' || ch == 'T' || ch == 'Z';
                }), stamp.end());
    return "module3_" + stamp + "_" + std::to_string(GetCurrentProcessId()) + "_" +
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
    for (const char ch : value) escaped += ch == '"' ? "\"\"" : std::string(1, ch);
    escaped += '"';
    return escaped;
}

std::string number(double value, int precision) {
    std::ostringstream out;
    out << std::fixed << std::setprecision(precision) << value;
    return out.str();
}

std::filesystem::path find_precise_orbit(const config::Config& config, const time::CivilDate& date) {
    const auto manifest_path = config.storage.manifest_dir / (time::year_doy_text(date) + ".json");
    if (std::filesystem::exists(manifest_path)) {
        const auto root = json::parse(io::read_text(manifest_path));
        for (const auto& item : root.require("files", "manifest").as_array("manifest.files")) {
            if (item.find("valid") == nullptr || !item.find("valid")->as_bool("valid")) continue;
            if (item.find("product_type") == nullptr ||
                item.find("product_type")->as_string("product_type") != "precise_orbit") continue;
            if (item.find("extracted_path") != nullptr) {
                const std::filesystem::path path = item.find("extracted_path")->as_string("extracted_path");
                if (std::filesystem::exists(path)) return path;
            }
        }
    }
    std::ostringstream doy;
    doy << std::setfill('0') << std::setw(3) << time::day_of_year(date);
    const auto directory = config.storage.processed_dir / std::to_string(date.year) / doy.str() / "precise";
    if (std::filesystem::exists(directory)) {
        for (const auto& entry : std::filesystem::directory_iterator(directory)) {
            if (entry.is_regular_file() && lower(entry.path().extension().string()) == ".sp3") return entry.path();
        }
    }
    throw std::runtime_error("precise orbit input is missing; run module 1 first");
}

std::filesystem::path find_broadcast_navigation(const config::Config& config,
                                                const time::CivilDate& date) {
    const auto manifest_path = config.storage.manifest_dir / (time::year_doy_text(date) + ".json");
    if (std::filesystem::exists(manifest_path)) {
        const auto root = json::parse(io::read_text(manifest_path));
        for (const auto& item : root.require("files", "manifest").as_array("manifest.files")) {
            if (item.find("valid") == nullptr || !item.find("valid")->as_bool("valid")) continue;
            if (item.find("product_type") == nullptr ||
                item.find("product_type")->as_string("product_type") != "broadcast") {
                continue;
            }
            if (item.find("extracted_path") != nullptr) {
                const std::filesystem::path path =
                    item.find("extracted_path")->as_string("extracted_path");
                if (std::filesystem::exists(path)) return path;
            }
        }
    }
    std::ostringstream doy;
    doy << std::setfill('0') << std::setw(3) << time::day_of_year(date);
    const auto directory =
        config.storage.processed_dir / std::to_string(date.year) / doy.str() / "broadcast";
    if (std::filesystem::exists(directory)) {
        for (const auto& entry : std::filesystem::directory_iterator(directory)) {
            if (entry.is_regular_file() && lower(entry.path().extension().string()) == ".rnx") {
                return entry.path();
            }
        }
    }
    throw std::runtime_error("broadcast navigation input is missing; run module 1 first");
}

void write_spp_csv(const std::filesystem::path& epoch_path,
                   const std::filesystem::path& satellite_path,
                   const std::vector<spp::StationSppSeries>& series) {
    std::ostringstream epochs;
    epochs << "date_utc,station_id,epoch_utc,bdt_seconds,spp_mode,excluded_prn,valid,iterations,"
              "satellite_count,receiver_x_m,receiver_y_m,receiver_z_m,latitude_deg,longitude_deg,"
              "height_m,receiver_clock_bias_m,residual_rms_m,gdop,pdop,hdop,vdop,"
              "reference_x_m,reference_y_m,reference_z_m,error\n";
    std::ostringstream satellites;
    satellites << "date_utc,station_id,epoch_utc,bdt_seconds,spp_mode,excluded_prn,prn,code,"
                  "pseudorange_m,satellite_clock_bias_s,elevation_deg,troposphere_m,residual_m,"
                  "ionosphere_free\n";
    for (const auto& station_series : series) {
        for (const auto& epoch : station_series.epochs) {
            const std::string date = time::format_date(epoch.epoch_utc.date);
            const std::string epoch_text = time::format_utc(epoch.epoch_utc, 3);
            for (const auto& mode : epoch.modes) {
                const auto& solution = mode.solution;
                epochs << csv_cell(date) << ',' << csv_cell(epoch.station_id) << ','
                       << csv_cell(epoch_text) << ',' << epoch.bdt_seconds << ','
                       << csv_cell(mode.mode) << ',' << csv_cell(mode.excluded_prn) << ','
                       << (solution.valid ? "true" : "false") << ',' << solution.iterations << ','
                       << solution.satellite_count << ',';
                if (solution.valid) {
                    const auto& geodetic = solution.receiver_geodetic;
                    epochs << number(solution.receiver_ecef_m.x, 4) << ','
                           << number(solution.receiver_ecef_m.y, 4) << ','
                           << number(solution.receiver_ecef_m.z, 4) << ','
                           << number(geodetic.latitude_deg, 9) << ','
                           << number(geodetic.longitude_deg, 9) << ','
                           << number(geodetic.height_m, 4) << ','
                           << number(solution.receiver_clock_bias_m, 4) << ','
                           << number(solution.residual_rms_m, 4) << ','
                           << number(solution.gdop, 6) << ',' << number(solution.pdop, 6) << ','
                           << number(solution.hdop, 6) << ',' << number(solution.vdop, 6) << ',';
                } else {
                    epochs << ",,,,,,,,,,,,";
                }
                epochs << number(epoch.station_reference_ecef_m.x, 4) << ','
                       << number(epoch.station_reference_ecef_m.y, 4) << ','
                       << number(epoch.station_reference_ecef_m.z, 4) << ','
                       << csv_cell(solution.error) << '\n';
                for (const auto& residual : solution.residuals) {
                    satellites << csv_cell(date) << ',' << csv_cell(epoch.station_id) << ','
                               << csv_cell(epoch_text) << ',' << epoch.bdt_seconds << ','
                               << csv_cell(mode.mode) << ',' << csv_cell(mode.excluded_prn) << ','
                               << csv_cell(residual.prn) << ',' << csv_cell(residual.code) << ','
                               << number(residual.pseudorange_m, 4) << ','
                               << number(residual.satellite_clock_bias_s, 12) << ','
                               << number(residual.elevation_deg, 6) << ','
                               << number(residual.troposphere_m, 4) << ','
                               << number(residual.residual_m, 4) << ','
                               << (residual.ionosphere_free ? "true" : "false") << '\n';
                }
            }
        }
    }
    io::write_text(epoch_path, epochs.str());
    io::write_text(satellite_path, satellites.str());
}

struct WindowSelection {
    anomaly::FaultWindow window;
    std::vector<station::VisibilityStats> all;
    std::vector<station::VisibilityStats> selected;
};

void write_fault_windows_csv(const std::filesystem::path& path,
                             const std::vector<anomaly::FaultWindow>& windows,
                             const time::TimeConverter& converter) {
    std::ostringstream out;
    out << "window_id,start_utc,end_utc,start_bdt_seconds,end_bdt_seconds,fault_epoch_count,"
           "max_orbit_plane_error_m,mean_orbit_plane_error_m,peak_utc\n";
    for (const auto& window : windows) {
        out << window.id << ','
            << csv_cell(time::format_utc(converter.utc_from_bdt_seconds(window.start_bdt_seconds), 3)) << ','
            << csv_cell(time::format_utc(converter.utc_from_bdt_seconds(window.end_bdt_seconds), 3)) << ','
            << window.start_bdt_seconds << ',' << window.end_bdt_seconds << ',' << window.fault_epoch_count << ','
            << number(window.max_orbit_plane_error_m, 6) << ','
            << number(window.mean_orbit_plane_error_m, 6) << ','
            << csv_cell(time::format_utc(converter.utc_from_bdt_seconds(window.peak_bdt_seconds), 3)) << '\n';
    }
    io::write_text(path, out.str());
}

void write_selection_csv(const std::filesystem::path& path,
                         const std::vector<WindowSelection>& selections,
                         const time::TimeConverter& converter,
                         const std::map<std::string, station::ObservationCandidate>& candidates,
                         const std::map<std::string, station::ObservationDownload>& downloads) {
    std::ostringstream out;
    out << "fault_window_id,fault_window_start_utc,fault_window_end_utc,"
           "station_id,station_name,latitude_deg,longitude_deg,height_m,receiver_name,satellite_systems,"
           "visible_start_utc,visible_end_utc,visible_duration_sec,min_elevation_deg,max_elevation_deg,"
           "mean_elevation_deg,azimuth_span_deg,visible_epochs,observation_available,observation_filename,"
           "download_status,selected,selection_reason\n";
    for (const auto& selection : selections) {
        std::map<std::string, std::string> reasons;
        for (const auto& item : selection.selected) reasons[item.station.id] = item.reason;
        const std::string window_start =
            time::format_utc(converter.utc_from_bdt_seconds(selection.window.start_bdt_seconds), 3);
        const std::string window_end =
            time::format_utc(converter.utc_from_bdt_seconds(selection.window.end_bdt_seconds), 3);
        for (const auto& item : selection.all) {
            const bool selected_flag = reasons.contains(item.station.id);
            const auto candidate_it = candidates.find(item.station.id);
            const auto download_it = downloads.find(item.station.id);
            const bool observation_available = candidate_it != candidates.end();
            const std::string observation_filename =
                observation_available ? candidate_it->second.filename : std::string();
            const std::string download_status =
                download_it != downloads.end() ? download_it->second.status : std::string();
            out << selection.window.id << ',' << csv_cell(window_start) << ',' << csv_cell(window_end) << ','
                << csv_cell(item.station.id) << ',' << csv_cell(item.station.name) << ','
                << number(item.station.latitude_deg, 6) << ',' << number(item.station.longitude_deg, 6) << ','
                << number(item.station.height_m, 3) << ',' << csv_cell(item.station.receiver_name) << ','
                << csv_cell(item.station.satellite_systems) << ',';
            if (item.visible_epochs > 0) {
                out << csv_cell(time::format_utc(converter.utc_from_bdt_seconds(item.visible_start_bdt), 3)) << ','
                    << csv_cell(time::format_utc(converter.utc_from_bdt_seconds(item.visible_end_bdt), 3)) << ','
                    << number(item.visible_duration_s, 3) << ',' << number(item.min_elevation_deg, 3) << ','
                    << number(item.max_elevation_deg, 3) << ',' << number(item.mean_elevation_deg, 3) << ','
                    << number(item.azimuth_span_deg, 3) << ',' << item.visible_epochs;
            } else {
                out << ",,,,,,,0";
            }
            out << ',' << (observation_available ? "true" : "false") << ',' << csv_cell(observation_filename) << ','
                << csv_cell(download_status) << ',' << (selected_flag ? "true" : "false") << ','
                << csv_cell(reasons.contains(item.station.id) ? reasons[item.station.id] : item.reason) << '\n';
        }
    }
    io::write_text(path, out.str());
}

void write_station_catalog_metadata(const std::filesystem::path& path, const std::string& run_id,
                                    const time::CivilDate& date, const station::StationCatalog& catalog,
                                    const std::filesystem::path& raw_snapshot, std::size_t bds_count) {
    std::ostringstream out;
    out << "{\n  \"schema_version\": 1,\n";
    out << "  \"run_id\": " << quote(run_id) << ",\n";
    out << "  \"date_utc\": " << quote(time::format_date(date)) << ",\n";
    out << "  \"source_url\": " << quote(catalog.source_url) << ",\n";
    out << "  \"retrieved_at_utc\": " << quote(catalog.retrieved_at_utc) << ",\n";
    out << "  \"raw_snapshot\": " << quote(io::relative_path_text(raw_snapshot)) << ",\n";
    out << "  \"raw_sha256\": " << quote(io::sha256_hex(raw_snapshot)) << ",\n";
    out << "  \"total_stations\": " << catalog.stations.size() << ",\n";
    out << "  \"bds_capable_stations\": " << bds_count << "\n}\n";
    io::write_text(path, out.str());
}

void write_station_manifest(const std::filesystem::path& path, const std::string& run_id,
                            const time::CivilDate& date, const std::string& prn,
                            const std::vector<WindowSelection>& windows,
                            const std::vector<station::VisibilityStats>& selected,
                            const std::vector<station::ObservationDownload>& downloads,
                            std::size_t catalog_count, std::size_t bds_count, std::size_t visible_count,
                            std::size_t observation_available_count, bool success) {
    std::ostringstream out;
    out << "{\n  \"schema_version\": 1,\n";
    out << "  \"run_id\": " << quote(run_id) << ",\n";
    out << "  \"date_utc\": " << quote(time::format_date(date)) << ",\n";
    out << "  \"prn\": " << quote(prn) << ",\n";
    out << "  \"stage\": \"fault_window_station_selection_and_observation_download\",\n";
    out << "  \"status\": " << quote(success ? "success" : "failed") << ",\n";
    out << "  \"catalog_station_count\": " << catalog_count << ",\n";
    out << "  \"bds_station_count\": " << bds_count << ",\n";
    out << "  \"visible_station_count\": " << visible_count << ",\n";
    out << "  \"observation_available_count\": " << observation_available_count << ",\n";
    out << "  \"fault_window_count\": " << windows.size() << ",\n";
    out << "  \"fault_epoch_count\": ";
    std::size_t fault_epochs = 0;
    for (const auto& window : windows) fault_epochs += window.window.fault_epoch_count;
    out << fault_epochs << ",\n";
    out << "  \"fault_windows\": [\n";
    for (std::size_t i = 0; i < windows.size(); ++i) {
        const auto& item = windows[i];
        out << "    {\"window_id\":" << item.window.id
            << ",\"start_bdt_seconds\":" << item.window.start_bdt_seconds
            << ",\"end_bdt_seconds\":" << item.window.end_bdt_seconds
            << ",\"fault_epoch_count\":" << item.window.fault_epoch_count
            << ",\"max_orbit_plane_error_m\":" << number(item.window.max_orbit_plane_error_m, 6)
            << ",\"mean_orbit_plane_error_m\":" << number(item.window.mean_orbit_plane_error_m, 6)
            << ",\"selected_station_ids\":[";
        for (std::size_t j = 0; j < item.selected.size(); ++j) {
            if (j != 0) out << ',';
            out << quote(item.selected[j].station.id);
        }
        out << "]}";
        if (i + 1 != windows.size()) out << ',';
        out << '\n';
    }
    out << "  ],\n";
    out << "  \"stations\": [\n";
    for (std::size_t i = 0; i < selected.size(); ++i) {
        const auto& item = selected[i];
        out << "    {\"station_id\":" << quote(item.station.id)
            << ",\"latitude_deg\":" << number(item.station.latitude_deg, 6)
            << ",\"longitude_deg\":" << number(item.station.longitude_deg, 6)
            << ",\"height_m\":" << number(item.station.height_m, 3)
            << ",\"visible_duration_sec\":" << number(item.visible_duration_s, 3)
            << ",\"min_elevation_deg\":" << number(item.min_elevation_deg, 3) << '}';
        if (i + 1 != selected.size()) out << ',';
        out << '\n';
    }
    out << "  ],\n  \"files\": [\n";
    for (std::size_t i = 0; i < downloads.size(); ++i) {
        const auto& item = downloads[i];
        out << "    {\"station_id\":" << quote(item.candidate.station.id)
            << ",\"candidate_id\":" << item.candidate.id
            << ",\"filename\":" << quote(item.candidate.filename)
            << ",\"reported_size_bytes\":" << item.candidate.reported_size
            << ",\"download_url\":" << quote(item.download_url)
            << ",\"local_path\":" << quote(io::relative_path_text(item.local_path))
            << ",\"status\":" << quote(item.status)
            << ",\"valid\":" << (item.valid ? "true" : "false")
            << ",\"cache_hit\":" << (item.cache_hit ? "true" : "false")
            << ",\"bytes\":" << item.bytes
            << ",\"sha256\":" << quote(item.sha256)
            << ",\"error\":" << quote(item.error) << '}';
        if (i + 1 != downloads.size()) out << ',';
        out << '\n';
    }
    out << "  ]\n}\n";
    io::write_text(path, out.str());
}

void write_run_metadata(const std::filesystem::path& path, const std::string& run_id,
                        const std::filesystem::path& config_path, const Module3Result& result) {
    std::ostringstream out;
    out << "{\n  \"run_id\":" << quote(run_id) << ",\n";
    out << "  \"module\":3,\n";
    out << "  \"stage\":\"fault_window_station_selection_download_and_spp\",\n";
    out << "  \"status\":" << quote(result.success ? "success" : "failed") << ",\n";
    out << "  \"config_snapshot\":\"config.yaml\",\n";
    out << "  \"config_sha256\":" << quote(std::filesystem::exists(config_path) ? io::sha256_hex(config_path) : "") << ",\n";
    out << "  \"station_catalog\":" << quote(io::relative_path_text(result.station_catalog_path)) << ",\n";
    out << "  \"station_catalog_metadata\":"
        << quote(io::relative_path_text(result.station_catalog_metadata_path)) << ",\n";
    out << "  \"fault_windows\":" << quote(io::relative_path_text(result.fault_windows_path)) << ",\n";
    out << "  \"selection_csv\":" << quote(io::relative_path_text(result.selection_path)) << ",\n";
    out << "  \"station_manifest\":" << quote(io::relative_path_text(result.station_manifest_path)) << ",\n";
    out << "  \"spp_epochs\":" << quote(io::relative_path_text(result.spp_epoch_path)) << ",\n";
    out << "  \"spp_satellites\":" << quote(io::relative_path_text(result.spp_satellite_path)) << ",\n";
    out << "  \"catalog_station_count\":" << result.catalog_station_count << ",\n";
    out << "  \"bds_station_count\":" << result.bds_station_count << ",\n";
    out << "  \"visible_station_count\":" << result.visible_station_count << ",\n";
    out << "  \"observation_available_count\":" << result.observation_available_count << ",\n";
    out << "  \"fault_window_count\":" << result.fault_window_count << ",\n";
    out << "  \"fault_epoch_count\":" << result.fault_epoch_count << ",\n";
    out << "  \"selected_count\":" << result.selected_stations.size() << ",\n";
    out << "  \"downloaded_count\":" << result.downloaded_count << ",\n";
    out << "  \"failed_count\":" << result.failed_count << ",\n";
    out << "  \"spp_epoch_count\":" << result.spp_epoch_count << ",\n";
    out << "  \"spp_valid_count\":" << result.spp_valid_count << ",\n";
    out << "  \"spp_failed_count\":" << result.spp_failed_count << ",\n";
    out << "  \"spp_comparison_implemented\":false,\n";
    out << "  \"spp_confirmation_implemented\":false,\n";
    out << "  \"iure_implemented\":false\n}\n";
    io::write_text(path, out.str());
}

}  // namespace

Module3Result run_module3_station_stage(const config::Config& config, const std::filesystem::path& config_path,
                                         logging::Logger& logger) {
    Module3Result result;
    result.run_id = make_run_id();
    result.run_dir = config.storage.output_dir / "runs" / result.run_id;
    io::ensure_directory(result.run_dir);
    logger.set_file(result.run_dir / "module3_station.log");
    try {
        logger.info("starting module 3 station stage; run_id=" + result.run_id);
        std::filesystem::copy_file(config_path, result.run_dir / "config.yaml",
                                   std::filesystem::copy_options::overwrite_existing);
        const auto converter = config::make_time_converter(config.time);
        const auto orbit_diff_path =
            config.output.orbit_diff_dir /
            ("orbit_diff_" + time::format_date(config.date.utc_date) + "_" + config.satellite.prn + ".csv");
        if (!std::filesystem::exists(orbit_diff_path)) {
            throw std::runtime_error("module 2 orbit diff input is missing: " + io::path_to_utf8(orbit_diff_path));
        }
        const auto fault_samples = anomaly::load_orbit_sisai_samples(orbit_diff_path);
        const auto fault_windows = anomaly::detect_fault_windows(fault_samples);
        result.fault_window_count = fault_windows.size();
        for (const auto& window : fault_windows) result.fault_epoch_count += window.fault_epoch_count;
        result.fault_windows_path =
            config.output.station_selection_dir /
            ("fault_windows_" + time::format_date(config.date.utc_date) + "_" + config.satellite.prn + ".csv");
        result.selection_path = config.output.station_selection_dir /
                                ("station_selection_" + time::format_date(config.date.utc_date) + "_" +
                                 config.satellite.prn + ".csv");
        result.station_manifest_path = config.storage.manifest_dir /
                                       ("stations_" + time::year_doy_text(config.date.utc_date) + ".json");
        io::ensure_directory(result.fault_windows_path.parent_path());
        write_fault_windows_csv(result.fault_windows_path, fault_windows, converter);
        logger.info("orbit SISAI input: " + io::path_to_utf8(orbit_diff_path));
        logger.info("fault windows=" + std::to_string(result.fault_window_count) +
                    ", fault epochs=" + std::to_string(result.fault_epoch_count));

        if (fault_windows.empty()) {
            write_selection_csv(result.selection_path, {}, converter, {}, {});
            write_station_manifest(result.station_manifest_path, result.run_id, config.date.utc_date,
                                   config.satellite.prn, {}, {}, {}, result.catalog_station_count,
                                   result.bds_station_count, result.visible_station_count,
                                   result.observation_available_count, true);
            std::error_code copy_error;
            std::filesystem::copy_file(result.station_manifest_path, result.run_dir / "station_manifest.json",
                                       std::filesystem::copy_options::overwrite_existing, copy_error);
            result.success = true;
            write_run_metadata(result.run_dir / "run.json", result.run_id, config_path, result);
            logger.info("no epoch exceeds the SISAI threshold; station validation skipped");
            return result;
        }

        const auto orbit_path = find_precise_orbit(config, config.date.utc_date);
        const auto sp3 = ephemeris::parse_sp3(orbit_path, converter);
        const auto satellite_it = sp3.satellites.find(config.satellite.prn);
        if (satellite_it == sp3.satellites.end()) {
            throw std::runtime_error("target PRN " + config.satellite.prn + " is absent from SP3");
        }
        logger.info("precise orbit input: " + io::path_to_utf8(orbit_path));

        const net::HttpClient http(config.source);
        const auto catalog = station::fetch_station_catalog(http, config.station.list_url);
        result.catalog_station_count = catalog.stations.size();
        result.station_catalog_path =
            config.storage.station_dir /
            ("sites_" + time::format_date(config.date.utc_date) + ".config.js");
        result.station_catalog_metadata_path =
            config.storage.station_dir /
            ("catalog_" + time::format_date(config.date.utc_date) + ".json");
        io::ensure_directory(config.storage.station_dir);
        io::write_text(result.station_catalog_path, catalog.raw_text);
        logger.info("station catalog: total=" + std::to_string(result.catalog_station_count));

        auto stations = catalog.stations;
        if (config.station.require_bds_capability) {
            stations.erase(std::remove_if(stations.begin(), stations.end(), [](const station::Station& item) {
                               return !item.supports_bds;
                           }), stations.end());
        }
        result.bds_station_count = stations.size();
        write_station_catalog_metadata(result.station_catalog_metadata_path, result.run_id, config.date.utc_date,
                                       catalog, result.station_catalog_path, result.bds_station_count);
        logger.info("BDS-capable stations=" + std::to_string(result.bds_station_count));

        double sp3_interval_s = 0.0;
        if (satellite_it->second.size() >= 2) {
            std::vector<double> gaps;
            for (std::size_t i = 1; i < satellite_it->second.size(); ++i) {
                const auto gap = satellite_it->second[i].bdt_seconds - satellite_it->second[i - 1].bdt_seconds;
                if (gap > 0) gaps.push_back(static_cast<double>(gap));
            }
            if (!gaps.empty()) {
                std::sort(gaps.begin(), gaps.end());
                sp3_interval_s = gaps[gaps.size() / 2];
            }
        }
        const double validation_half_width_s = std::max(1.0, sp3_interval_s / 2.0);

        std::vector<WindowSelection> window_selections;
        std::map<std::string, station::VisibilityStats> union_visible;
        for (const auto& window : fault_windows) {
            const auto validation_start =
                window.start_bdt_seconds - static_cast<std::int64_t>(std::llround(validation_half_width_s));
            const auto validation_end =
                window.end_bdt_seconds + static_cast<std::int64_t>(std::llround(validation_half_width_s));
            std::vector<ephemeris::Sp3Sample> window_samples;
            for (const auto& sample : satellite_it->second) {
                if (sample.bdt_seconds >= validation_start && sample.bdt_seconds <= validation_end) {
                    window_samples.push_back(sample);
                }
            }
            if (window_samples.empty()) {
                throw std::runtime_error("no SP3 sample covers fault window " + std::to_string(window.id));
            }
            auto window_visibility = station::evaluate_visibility(
                stations, window_samples, converter, config.date.utc_date, config.station.min_elevation_deg);
            for (const auto& item : station::rank_visible_stations(window_visibility)) {
                union_visible[item.station.id] = item;
            }
            window_selections.push_back(WindowSelection{window, std::move(window_visibility), {}});
        }

        std::vector<station::VisibilityStats> union_ranked;
        for (auto& item : union_visible) union_ranked.push_back(item.second);
        union_ranked = station::rank_visible_stations(union_ranked);
        result.visible_station_count = union_ranked.size();
        logger.info("stations visible during fault windows=" + std::to_string(result.visible_station_count));

        std::map<std::string, station::ObservationCandidate> candidate_by_station;
        if (!union_ranked.empty()) {
            const auto candidates = station::fetch_observation_candidates(
                http, config.station.observation_index_url, union_ranked, config.date.utc_date,
                config.station.observation_file_type);
            for (const auto& candidate : candidates) candidate_by_station[candidate.station.id] = candidate;
        }
        result.observation_available_count = candidate_by_station.size();
        logger.info("fault-window visible stations with observation files=" +
                    std::to_string(result.observation_available_count));

        bool selection_failed = false;
        std::vector<station::VisibilityStats> selected_union;
        std::map<std::string, std::size_t> selected_index;
        for (auto& selection : window_selections) {
            const auto ranked = station::rank_visible_stations(selection.all);
            std::map<std::string, std::size_t> geometric_rank;
            for (std::size_t i = 0; i < ranked.size(); ++i) geometric_rank[ranked[i].station.id] = i + 1;
            for (const auto& item : ranked) {
                if (selection.selected.size() >= static_cast<std::size_t>(config.station.max_station_count)) break;
                const auto candidate_it = candidate_by_station.find(item.station.id);
                if (candidate_it == candidate_by_station.end()) continue;
                auto selected_item = item;
                selected_item.reason = "selected; fault_window=" + std::to_string(selection.window.id) +
                                       "; geometric_rank=" + std::to_string(geometric_rank.at(item.station.id)) +
                                       "; observation_file=" + candidate_it->second.filename;
                selection.selected.push_back(std::move(selected_item));
            }
            if (static_cast<int>(selection.selected.size()) < config.station.min_station_count) {
                selection_failed = true;
            }

            std::map<std::string, std::string> selection_reason;
            for (const auto& item : selection.selected) selection_reason[item.station.id] = item.reason;
            for (auto& item : selection.all) {
                if (!item.eligible) continue;
                const auto rank_it = geometric_rank.find(item.station.id);
                const std::string rank_text =
                    rank_it != geometric_rank.end() ? std::to_string(rank_it->second) : std::string("unknown");
                const auto candidate_it = candidate_by_station.find(item.station.id);
                if (candidate_it == candidate_by_station.end()) {
                    item.reason = "visible during fault window " + std::to_string(selection.window.id) +
                                  "; geometric_rank=" + rank_text + "; not selected: no observation file";
                    continue;
                }
                const auto selected_it = selection_reason.find(item.station.id);
                item.reason = selected_it != selection_reason.end()
                                  ? selected_it->second
                                  : "visible during fault window " + std::to_string(selection.window.id) +
                                        "; geometric_rank=" + rank_text +
                                        "; not selected: beyond max_station_count";
            }
            for (const auto& item : selection.selected) {
                const auto it = selected_index.find(item.station.id);
                if (it == selected_index.end()) {
                    selected_index[item.station.id] = selected_union.size();
                    selected_union.push_back(item);
                } else {
                    selected_union[it->second].reason += "; fault_window=" +
                                                         std::to_string(selection.window.id);
                }
            }
        }
        result.selected_stations = selected_union;

        std::map<std::string, station::ObservationDownload> download_by_station;
        write_selection_csv(result.selection_path, window_selections, converter, candidate_by_station,
                            download_by_station);
        logger.info("selected downloadable stations=" + std::to_string(selected_union.size()) +
                    ", selection=" + io::path_to_utf8(result.selection_path));

        if (selection_failed) {
            write_station_manifest(result.station_manifest_path, result.run_id, config.date.utc_date,
                                   config.satellite.prn, window_selections, selected_union, result.observations,
                                   result.catalog_station_count, result.bds_station_count,
                                   result.visible_station_count, result.observation_available_count, false);
            std::error_code copy_error;
            std::filesystem::copy_file(result.station_manifest_path, result.run_dir / "station_manifest.json",
                                       std::filesystem::copy_options::overwrite_existing, copy_error);
            write_run_metadata(result.run_dir / "run.json", result.run_id, config_path, result);
            logger.error("insufficient fault-window stations with observation files; required " +
                         std::to_string(config.station.min_station_count) + " per window");
            return result;
        }

        for (const auto& item : selected_union) {
            const auto it = candidate_by_station.find(item.station.id);
            if (it == candidate_by_station.end()) continue;
            auto download = station::download_observation(config, http, it->second, config.date.utc_date);
            logger.info("observation download " + item.station.id + ": " + download.status +
                        (download.error.empty() ? "" : " (" + download.error + ")"));
            download_by_station[item.station.id] = download;
            result.observations.push_back(std::move(download));
        }
        for (const auto& item : result.observations) {
            if (item.valid) ++result.downloaded_count;
            else ++result.failed_count;
        }
        write_selection_csv(result.selection_path, window_selections, converter, candidate_by_station,
                            download_by_station);

        if (config.station.spp.enabled && result.downloaded_count > 0) {
            result.spp_epoch_path =
                config.output.spp_dir /
                ("spp_epochs_" + time::format_date(config.date.utc_date) + "_" +
                 config.satellite.prn + ".csv");
            result.spp_satellite_path =
                config.output.spp_dir /
                ("spp_satellites_" + time::format_date(config.date.utc_date) + "_" +
                 config.satellite.prn + ".csv");
            io::ensure_directory(config.output.spp_dir);
            const auto broadcast_path = find_broadcast_navigation(config, config.date.utc_date);
            const auto cnav1 = ephemeris::parse_rinex_nav(broadcast_path, "CNV1");
            const auto cnav2 = ephemeris::parse_rinex_nav(broadcast_path, "CNV2");
            logger.info("SPP broadcast input: " + io::path_to_utf8(broadcast_path));

            std::int64_t window_start = fault_windows.front().start_bdt_seconds;
            std::int64_t window_end = fault_windows.front().end_bdt_seconds;
            for (const auto& window : fault_windows) {
                window_start = std::min(window_start, window.start_bdt_seconds);
                window_end = std::max(window_end, window.end_bdt_seconds);
            }

            std::vector<spp::StationSppSeries> spp_series;
            for (const auto& download : result.observations) {
                if (!download.valid) continue;
                try {
                    const auto observations = observation::parse_rinex_observation(
                        download.local_path, converter, true, window_start, window_end);
                    const auto selected_it = std::find_if(
                        selected_union.begin(), selected_union.end(), [&](const auto& item) {
                            return item.station.id == download.candidate.station.id;
                        });
                    coordinates::Vec3 reference = coordinates::geodetic_to_ecef(
                        coordinates::Geodetic{download.candidate.station.latitude_deg,
                                              download.candidate.station.longitude_deg,
                                              download.candidate.station.height_m});
                    if (observations.header.has_approx_position) {
                        reference = coordinates::Vec3{observations.header.approx_x_m,
                                                      observations.header.approx_y_m,
                                                      observations.header.approx_z_m};
                    } else if (selected_it != selected_union.end()) {
                        const auto& station_item = selected_it->station;
                        reference = coordinates::geodetic_to_ecef(
                            coordinates::Geodetic{station_item.latitude_deg,
                                                  station_item.longitude_deg,
                                                  station_item.height_m});
                    }
                    auto series = spp::compute_station_spp(
                        observations, cnav1.records, cnav2.records,
                        download.candidate.station.id, reference, converter,
                        config.station.spp, config.station,
                        config.processing.max_broadcast_age_sec,
                        std::vector<std::string>{config.satellite.prn});
                    result.spp_epoch_count += series.epochs.size();
                    result.spp_valid_count += series.valid_solution_count;
                    result.spp_failed_count += series.failed_solution_count;
                    logger.info("SPP station " + download.candidate.station.id +
                                ": epochs=" + std::to_string(series.epochs.size()) +
                                ", valid=" + std::to_string(series.valid_solution_count) +
                                ", failed=" + std::to_string(series.failed_solution_count));
                    spp_series.push_back(std::move(series));
                } catch (const std::exception& error) {
                    ++result.spp_failed_count;
                    logger.warn("SPP station " + download.candidate.station.id +
                                " failed: " + error.what());
                }
            }
            write_spp_csv(result.spp_epoch_path, result.spp_satellite_path, spp_series);
            logger.info("SPP outputs: " + io::path_to_utf8(result.spp_epoch_path) + ", " +
                        io::path_to_utf8(result.spp_satellite_path));
        }

        result.success = result.failed_count == 0 && result.downloaded_count == selected_union.size() &&
                         !selection_failed &&
                         (!config.station.spp.enabled || result.downloaded_count == 0 ||
                          result.spp_valid_count > 0);
        write_station_manifest(result.station_manifest_path, result.run_id, config.date.utc_date,
                               config.satellite.prn, window_selections, selected_union, result.observations,
                               result.catalog_station_count, result.bds_station_count,
                               result.visible_station_count, result.observation_available_count, result.success);
        std::error_code copy_error;
        std::filesystem::copy_file(result.station_manifest_path, result.run_dir / "station_manifest.json",
                                   std::filesystem::copy_options::overwrite_existing, copy_error);
        write_run_metadata(result.run_dir / "run.json", result.run_id, config_path, result);
        logger.info("module 3 station stage completed: downloaded=" + std::to_string(result.downloaded_count) +
                    ", failed=" + std::to_string(result.failed_count));
    } catch (const std::exception& error) {
        result.success = false;
        logger.error(std::string("module 3 station stage exception: ") + error.what());
        write_run_metadata(result.run_dir / "run.json", result.run_id, config_path, result);
    }
    return result;
}

}  // namespace sis_eval::app


