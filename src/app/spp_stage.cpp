#include "sis_eval/spp_stage.hpp"

#include "sis_eval/bds_orbit.hpp"
#include "sis_eval/file_util.hpp"
#include "sis_eval/rinex_nav.hpp"
#include "sis_eval/rinex_obs.hpp"
#include "sis_eval/spp.hpp"
#include "sis_eval/station.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <iomanip>
#include <limits>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>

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
    return "spp_" + stamp + "_" + std::to_string(GetCurrentProcessId()) + "_" +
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

std::filesystem::path find_broadcast_navigation(const config::Config& config,
                                                const time::CivilDate& date) {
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
    throw std::runtime_error("broadcast navigation input is missing from processed cache");
}

std::vector<std::filesystem::path> cached_observation_files(const config::Config& config) {
    std::ostringstream doy;
    doy << std::setfill('0') << std::setw(3) << time::day_of_year(config.date.utc_date);
    const auto root =
        config.storage.observation_dir / std::to_string(config.date.utc_date.year) / doy.str();
    if (!std::filesystem::exists(root)) {
        throw std::runtime_error("cached observation directory is missing: " +
                                 io::path_to_utf8(root));
    }
    std::vector<std::filesystem::path> files;
    for (const auto& station_entry : std::filesystem::directory_iterator(root)) {
        if (!station_entry.is_directory()) continue;
        const std::string station_id = station_entry.path().filename().string();
        if (!config.station.spp.station_filter.empty() &&
            std::find(config.station.spp.station_filter.begin(),
                      config.station.spp.station_filter.end(),
                      station_id) == config.station.spp.station_filter.end()) {
            continue;
        }
        for (const auto& file : std::filesystem::directory_iterator(station_entry.path())) {
            if (!file.is_regular_file()) continue;
            const std::string name = lower(file.path().filename().string());
            if (name.ends_with(".crx.gz") || name.ends_with(".rnx.gz") ||
                name.ends_with(".crx") || name.ends_with(".rnx") || name.ends_with(".obs")) {
                files.push_back(file.path());
            }
        }
    }
    std::sort(files.begin(), files.end());
    if (files.empty()) {
        throw std::runtime_error("no cached CRINEX/RINEX OBS files matched the SPP station filter");
    }
    return files;
}

struct SuspectEvent {
    std::string layer;
    std::string event_id;
    time::CivilDate date;
    std::string prn;
    int window_index = 0;
    std::int64_t start_bdt_seconds = 0;
    std::int64_t end_bdt_seconds = 0;
    double screening_ratio = 0.0;
};

std::vector<std::string> parse_csv_line(const std::string& line) {
    std::vector<std::string> fields;
    std::string current;
    bool quoted = false;
    for (std::size_t i = 0; i < line.size(); ++i) {
        const char ch = line[i];
        if (ch == '"') {
            if (quoted && i + 1 < line.size() && line[i + 1] == '"') {
                current.push_back('"');
                ++i;
            } else {
                quoted = !quoted;
            }
        } else if (ch == ',' && !quoted) {
            fields.push_back(current);
            current.clear();
        } else {
            current.push_back(ch);
        }
    }
    fields.push_back(current);
    return fields;
}

std::map<std::string, std::size_t> header_map(const std::vector<std::string>& header) {
    std::map<std::string, std::size_t> result;
    for (std::size_t i = 0; i < header.size(); ++i) result[header[i]] = i;
    return result;
}

std::vector<SuspectEvent> load_suspect_events(const config::Config& config) {
    std::vector<SuspectEvent> events;
    const std::map<std::string, std::pair<std::string, std::string>> layer_files{
        {"sisaoe_suspect", {"_suspect_windows_", "max_error_to_threshold_ratio"}},
        {"sisaoc_suspect", {"_oc_suspect_windows_", "max_radial_to_threshold_ratio"}},
    };
    const std::string year = std::to_string(config.batch.start_date.year);
    for (const auto& layer : config.station.spp.event_layers) {
        const auto file_it = layer_files.find(layer);
        if (file_it == layer_files.end()) continue;
        const auto path = config.batch.db_dir /
                          (config.batch.db_prefix + file_it->second.first + year + ".csv");
        if (!std::filesystem::exists(path)) {
            throw std::runtime_error("suspect window input is missing: " + io::path_to_utf8(path));
        }
        const auto lines = [&] {
            std::vector<std::string> result;
            std::istringstream stream(io::read_text(path));
            std::string line;
            while (std::getline(stream, line)) {
                if (!line.empty() && line.back() == '\r') line.pop_back();
                if (!line.empty()) result.push_back(line);
            }
            return result;
        }();
        if (lines.size() < 2) continue;
        const auto columns = header_map(parse_csv_line(lines.front()));
        const auto require_column = [&](const std::string& name) -> std::size_t {
            const auto it = columns.find(name);
            if (it == columns.end()) {
                throw std::runtime_error("suspect CSV is missing column " + name);
            }
            return it->second;
        };
        const auto date_column = require_column("date_utc");
        const auto prn_column = require_column("prn");
        const auto window_column = require_column("window_index");
        const auto start_column = require_column("start_bdt_seconds");
        const auto end_column = require_column("end_bdt_seconds");
        const auto metric_column = require_column(file_it->second.second);
        const auto event_column = require_column("event_id");
        for (std::size_t i = 1; i < lines.size(); ++i) {
            const auto fields = parse_csv_line(lines[i]);
            if (fields.size() <= metric_column) continue;
            SuspectEvent event;
            event.layer = layer;
            event.event_id = fields[event_column];
            event.date = time::parse_date(fields[date_column], layer + ".date_utc");
            event.prn = fields[prn_column];
            event.window_index = std::stoi(fields[window_column]);
            event.start_bdt_seconds = std::stoll(fields[start_column]);
            event.end_bdt_seconds = std::stoll(fields[end_column]);
            event.screening_ratio = std::stod(fields[metric_column]);
            events.push_back(std::move(event));
        }
    }
    std::sort(events.begin(), events.end(), [](const auto& left, const auto& right) {
        if (left.date.year != right.date.year) return left.date.year < right.date.year;
        if (left.date.month != right.date.month) return left.date.month < right.date.month;
        if (left.date.day != right.date.day) return left.date.day < right.date.day;
        if (left.prn != right.prn) return left.prn < right.prn;
        if (left.layer != right.layer) return left.layer < right.layer;
        return left.window_index < right.window_index;
    });
    if (config.station.spp.event_limit > 0 &&
        events.size() > static_cast<std::size_t>(config.station.spp.event_limit)) {
        events.resize(static_cast<std::size_t>(config.station.spp.event_limit));
    }
    return events;
}

const ephemeris::BdsEphemeris* select_target_ephemeris(
    const std::vector<ephemeris::BdsEphemeris>& records,
    const std::string& prn,
    std::int64_t target_bdt_seconds,
    int max_age_sec) {
    const ephemeris::BdsEphemeris* best = nullptr;
    std::int64_t best_delta = std::numeric_limits<std::int64_t>::max();
    for (const auto& record : records) {
        if (record.prn != prn || record.health != 0) continue;
        const std::int64_t delta =
            std::abs(target_bdt_seconds - ephemeris::bdt_seconds(record));
        if (delta <= max_age_sec && delta < best_delta) {
            best = &record;
            best_delta = delta;
        }
    }
    return best;
}

std::vector<ephemeris::Sp3Sample> broadcast_visibility_samples(
    const ephemeris::BdsEphemeris& target,
    std::int64_t start_bdt_seconds,
    std::int64_t end_bdt_seconds,
    int interval_sec) {
    std::vector<ephemeris::Sp3Sample> samples;
    const std::int64_t padding = interval_sec;
    for (std::int64_t time = start_bdt_seconds - padding;
         time <= end_bdt_seconds + padding; time += interval_sec) {
        const auto state = ephemeris::broadcast_orbit_state(target, time);
        if (!state.valid) continue;
        ephemeris::Sp3Sample sample;
        sample.bdt_seconds = time;
        sample.position_m = state.position_m;
        samples.push_back(sample);
    }
    return samples;
}

observation::RinexObservationData subset_epochs(
    const observation::RinexObservationData& source,
    std::int64_t start_bdt_seconds,
    std::int64_t end_bdt_seconds) {
    auto result = source;
    result.epochs.clear();
    for (const auto& epoch : source.epochs) {
        if (epoch.bdt_seconds >= start_bdt_seconds && epoch.bdt_seconds <= end_bdt_seconds) {
            result.epochs.push_back(epoch);
        }
    }
    return result;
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

struct EventStationRow {
    SuspectEvent event;
    std::string station_id;
    std::string status;
    std::string observation_file;
    std::string download_status;
    int geometric_rank = 0;
    double min_elevation_deg = 0.0;
    double max_elevation_deg = 0.0;
    double visible_duration_sec = 0.0;
};

struct EventEpochRow {
    SuspectEvent event;
    std::string station_id;
    time::CivilDateTime epoch_utc;
    std::int64_t bdt_seconds = 0;
    coordinates::Vec3 reference_ecef_m;
    coordinates::Geodetic reference_geodetic;
    spp::SppSolution include_target;
    spp::SppSolution exclude_target;
    double include_error_3d_m = 0.0;
    double exclude_error_3d_m = 0.0;
    double include_horizontal_error_m = 0.0;
    double exclude_horizontal_error_m = 0.0;
    double include_vertical_error_m = 0.0;
    double exclude_vertical_error_m = 0.0;
    double position_difference_3d_m = 0.0;
    double clock_difference_m = 0.0;
    bool data_snooping_tested = false;
    double target_residual_m = 0.0;
    double target_leverage = 0.0;
    double target_t_statistic = 0.0;
    double t_critical = 0.0;
    bool target_rejected = false;
};

struct EventSummaryRow {
    SuspectEvent event;
    std::string station_id;
    std::string status;
    std::size_t epoch_count = 0;
    std::size_t valid_pair_count = 0;
    double mean_include_error_3d_m = 0.0;
    double mean_exclude_error_3d_m = 0.0;
    double mean_error_improvement_m = 0.0;
    double mean_position_difference_3d_m = 0.0;
    double max_position_difference_3d_m = 0.0;
    double mean_clock_difference_m = 0.0;
    double mean_include_residual_rms_m = 0.0;
    double mean_exclude_residual_rms_m = 0.0;
    std::size_t data_snooping_tested_epochs = 0;
    std::size_t data_snooping_rejected_epochs = 0;
    double data_snooping_rejection_ratio = 0.0;
    double max_abs_target_t = 0.0;
    double mean_abs_target_t = 0.0;
    double mean_rejected_position_difference_3d_m = 0.0;
    std::string data_snooping_status;
};

struct EventOutputs {
    std::vector<EventStationRow> stations;
    std::vector<EventEpochRow> epochs;
    std::vector<EventSummaryRow> summaries;
    std::set<std::string> successful_events;
};

std::string event_key(const SuspectEvent& event) {
    return event.layer + ":" + event.event_id + ":" + std::to_string(event.window_index);
}

void write_fault_db_outputs(const SppStageResult& result,
                            const EventOutputs& outputs) {
    std::ostringstream stations;
    stations << "event_layer,event_id,window_index,date_utc,prn,screening_ratio,station_id,status,"
                "geometric_rank,min_elevation_deg,max_elevation_deg,visible_duration_sec,"
                "observation_file,download_status\n";
    for (const auto& row : outputs.stations) {
        stations << csv_cell(row.event.layer) << ',' << csv_cell(row.event.event_id) << ','
                 << row.event.window_index << ',' << csv_cell(time::format_date(row.event.date)) << ','
                 << csv_cell(row.event.prn) << ',' << number(row.event.screening_ratio, 6) << ','
                 << csv_cell(row.station_id) << ',' << csv_cell(row.status) << ','
                 << row.geometric_rank << ',' << number(row.min_elevation_deg, 6) << ','
                 << number(row.max_elevation_deg, 6) << ','
                 << number(row.visible_duration_sec, 3) << ','
                 << csv_cell(row.observation_file) << ',' << csv_cell(row.download_status) << '\n';
    }

    std::ostringstream epochs;
    epochs << "event_layer,event_id,window_index,date_utc,suspect_prn,screening_ratio,station_id,"
              "epoch_utc,bdt_seconds,include_valid,exclude_valid,include_satellite_count,"
              "exclude_satellite_count,include_residual_rms_m,exclude_residual_rms_m,"
              "data_snooping_tested,target_residual_m,target_leverage,"
              "target_t_statistic,t_critical,target_rejected,"
              "include_error_3d_m,exclude_error_3d_m,"
              "include_horizontal_error_m,exclude_horizontal_error_m,include_vertical_error_m,"
              "exclude_vertical_error_m,position_difference_3d_m,clock_difference_m,"
              "reference_x_m,reference_y_m,reference_z_m,include_x_m,include_y_m,include_z_m,"
              "exclude_x_m,exclude_y_m,exclude_z_m,include_error,exclude_error\n";
    for (const auto& row : outputs.epochs) {
        epochs << csv_cell(row.event.layer) << ',' << csv_cell(row.event.event_id) << ','
               << row.event.window_index << ',' << csv_cell(time::format_date(row.event.date)) << ','
               << csv_cell(row.event.prn) << ',' << number(row.event.screening_ratio, 6) << ','
               << csv_cell(row.station_id) << ','
               << csv_cell(time::format_utc(row.epoch_utc, 3)) << ',' << row.bdt_seconds << ','
               << (row.include_target.valid ? "true" : "false") << ','
               << (row.exclude_target.valid ? "true" : "false") << ','
               << row.include_target.satellite_count << ',' << row.exclude_target.satellite_count << ',';
        epochs << (row.include_target.valid
                       ? number(row.include_target.residual_rms_m, 4)
                       : "")
               << ','
               << (row.exclude_target.valid
                       ? number(row.exclude_target.residual_rms_m, 4)
                       : "")
               << ',';
        epochs << (row.data_snooping_tested ? "true" : "false") << ',';
        if (row.data_snooping_tested) {
            epochs << number(row.target_residual_m, 4) << ','
                   << number(row.target_leverage, 8) << ','
                   << number(row.target_t_statistic, 6) << ','
                   << number(row.t_critical, 6) << ','
                   << (row.target_rejected ? "true" : "false") << ',';
        } else {
            epochs << ",,,,,";
        }
        epochs << (row.include_target.valid ? number(row.include_error_3d_m, 4) : "")
               << (row.include_target.valid ? "," : ",")
               << (row.exclude_target.valid ? number(row.exclude_error_3d_m, 4) : "")
               << (row.exclude_target.valid ? "," : ",")
               << (row.include_target.valid ? number(row.include_horizontal_error_m, 4) : "")
               << (row.include_target.valid ? "," : ",")
               << (row.exclude_target.valid ? number(row.exclude_horizontal_error_m, 4) : "")
               << (row.exclude_target.valid ? "," : ",")
               << (row.include_target.valid ? number(row.include_vertical_error_m, 4) : "")
               << (row.include_target.valid ? "," : ",")
               << (row.exclude_target.valid ? number(row.exclude_vertical_error_m, 4) : "")
               << ',';
        if (row.include_target.valid && row.exclude_target.valid) {
            epochs << number(row.position_difference_3d_m, 4) << ','
                   << number(row.clock_difference_m, 4) << ',';
        } else {
            epochs << ",,";
        }
        epochs << number(row.reference_ecef_m.x, 4) << ','
               << number(row.reference_ecef_m.y, 4) << ','
               << number(row.reference_ecef_m.z, 4) << ',';
        if (row.include_target.valid) {
            epochs << number(row.include_target.receiver_ecef_m.x, 4) << ','
                   << number(row.include_target.receiver_ecef_m.y, 4) << ','
                   << number(row.include_target.receiver_ecef_m.z, 4) << ',';
        } else {
            epochs << ",,,";
        }
        if (row.exclude_target.valid) {
            epochs << number(row.exclude_target.receiver_ecef_m.x, 4) << ','
                   << number(row.exclude_target.receiver_ecef_m.y, 4) << ','
                   << number(row.exclude_target.receiver_ecef_m.z, 4) << ',';
        } else {
            epochs << ",,,";
        }
        epochs << csv_cell(row.include_target.error) << ','
               << csv_cell(row.exclude_target.error) << '\n';
    }

    std::ostringstream summary;
    summary << "event_layer,event_id,window_index,date_utc,suspect_prn,screening_ratio,station_id,"
               "status,epoch_count,valid_pair_count,mean_include_error_3d_m,"
               "mean_exclude_error_3d_m,mean_error_improvement_m,mean_position_difference_3d_m,"
               "max_position_difference_3d_m,mean_clock_difference_m,"
               "mean_include_residual_rms_m,mean_exclude_residual_rms_m,"
               "data_snooping_status,data_snooping_tested_epochs,"
               "data_snooping_rejected_epochs,data_snooping_rejection_ratio,"
               "max_abs_target_t,mean_abs_target_t,"
               "mean_rejected_position_difference_3d_m\n";
    for (const auto& row : outputs.summaries) {
        summary << csv_cell(row.event.layer) << ',' << csv_cell(row.event.event_id) << ','
                << row.event.window_index << ',' << csv_cell(time::format_date(row.event.date)) << ','
                << csv_cell(row.event.prn) << ',' << number(row.event.screening_ratio, 6) << ','
                << csv_cell(row.station_id) << ',' << csv_cell(row.status) << ','
                << row.epoch_count << ',' << row.valid_pair_count << ','
                << number(row.mean_include_error_3d_m, 4) << ','
                << number(row.mean_exclude_error_3d_m, 4) << ','
                << number(row.mean_error_improvement_m, 4) << ','
                << number(row.mean_position_difference_3d_m, 4) << ','
                << number(row.max_position_difference_3d_m, 4) << ','
                << number(row.mean_clock_difference_m, 4) << ','
                << number(row.mean_include_residual_rms_m, 4) << ','
                << number(row.mean_exclude_residual_rms_m, 4) << ','
                << csv_cell(row.data_snooping_status) << ','
                << row.data_snooping_tested_epochs << ','
                << row.data_snooping_rejected_epochs << ','
                << number(row.data_snooping_rejection_ratio, 6) << ','
                << number(row.max_abs_target_t, 6) << ','
                << number(row.mean_abs_target_t, 6) << ','
                << number(row.mean_rejected_position_difference_3d_m, 4) << '\n';
    }

    io::write_text(result.stations_csv, stations.str());
    io::write_text(result.epochs_csv, epochs.str());
    io::write_text(result.summary_csv, summary.str());
}

void write_run_metadata(const std::filesystem::path& path,
                        const std::filesystem::path& config_path,
                        const SppStageResult& result) {
    std::ostringstream out;
    out << "{\n";
    out << "  \"run_id\":" << quote(result.run_id) << ",\n";
    out << "  \"module\":\"spp\",\n";
    out << "  \"status\":" << quote(result.success ? "success" : "failed") << ",\n";
    out << "  \"config_snapshot\":\"config.yaml\",\n";
    out << "  \"config_sha256\":"
        << quote(std::filesystem::exists(config_path) ? io::sha256_hex(config_path) : "") << ",\n";
    out << "  \"epochs_csv\":" << quote(io::relative_path_text(result.epochs_csv)) << ",\n";
    out << "  \"satellites_csv\":" << quote(io::relative_path_text(result.satellites_csv)) << ",\n";
    out << "  \"summary_csv\":" << quote(io::relative_path_text(result.summary_csv)) << ",\n";
    out << "  \"stations_csv\":" << quote(io::relative_path_text(result.stations_csv)) << ",\n";
    out << "  \"station_count\":" << result.station_count << ",\n";
    out << "  \"epoch_count\":" << result.epoch_count << ",\n";
    out << "  \"event_count\":" << result.event_count << ",\n";
    out << "  \"successful_event_count\":" << result.successful_event_count << ",\n";
    out << "  \"valid_solution_count\":" << result.valid_solution_count << ",\n";
    out << "  \"failed_solution_count\":" << result.failed_solution_count << ",\n";
    out << "  \"comparison_implemented\":true,\n";
    out << "  \"fault_confirmation_implemented\":false\n";
    out << "}\n";
    io::write_text(path, out.str());
}

struct CoordinateComparison {
    double error_3d_m = 0.0;
    double horizontal_m = 0.0;
    double vertical_m = 0.0;
};

CoordinateComparison compare_solution(const spp::SppSolution& solution,
                                      const coordinates::Vec3& reference) {
    CoordinateComparison result;
    if (!solution.valid) return result;
    const auto reference_geodetic = coordinates::ecef_to_geodetic(reference);
    const auto delta = solution.receiver_ecef_m - reference;
    const auto enu = coordinates::ecef_delta_to_enu(delta, reference_geodetic);
    result.error_3d_m = delta.norm();
    result.horizontal_m = std::hypot(enu.east_m, enu.north_m);
    result.vertical_m = std::abs(enu.up_m);
    return result;
}

void run_fault_db_spp(const config::Config& config,
                      logging::Logger& logger,
                      SppStageResult& result) {
    const auto events = load_suspect_events(config);
    result.event_count = events.size();
    logger.info("loaded suspect events=" + std::to_string(events.size()));

    const std::string year = std::to_string(config.batch.start_date.year);
    const std::string prefix = "spp_fault_db_suspects_" + year;
    result.stations_csv = config.output.spp_dir / (prefix + "_stations.csv");
    result.epochs_csv = config.output.spp_dir / (prefix + "_epochs.csv");
    result.summary_csv = config.output.spp_dir / (prefix + "_summary.csv");
    io::ensure_directory(config.output.spp_dir);

    const net::HttpClient http(config.source);
    const auto catalog = station::fetch_station_catalog(http, config.station.list_url);
    std::vector<station::Station> bds_stations;
    for (const auto& item : catalog.stations) {
        if (!config.station.require_bds_capability || item.supports_bds) {
            bds_stations.push_back(item);
        }
    }
    logger.info("BDS station catalog=" + std::to_string(bds_stations.size()));

    std::map<std::string, std::vector<SuspectEvent>> events_by_date;
    for (const auto& event : events) {
        events_by_date[time::format_date(event.date)].push_back(event);
    }

    EventOutputs outputs;
    std::set<std::string> processed_station_keys;
    const auto converter = config::make_time_converter(config.time);
    for (const auto& [date_text, date_events] : events_by_date) {
        const auto date = time::parse_date(date_text, "suspect event date");
        logger.info("suspect SPP date " + date_text + ": events=" +
                    std::to_string(date_events.size()));
        std::filesystem::path broadcast_path;
        try {
            broadcast_path = find_broadcast_navigation(config, date);
        } catch (const std::exception& error) {
            logger.warn("suspect SPP date " + date_text + " skipped: " + error.what());
            continue;
        }
        const auto cnav1 = ephemeris::parse_rinex_nav(broadcast_path, "CNV1");
        const auto cnav2 = ephemeris::parse_rinex_nav(broadcast_path, "CNV2");

        std::map<std::string, std::vector<station::VisibilityStats>> visible_by_event;
        std::map<std::string, station::VisibilityStats> union_visible;
        for (const auto& event : date_events) {
            const std::int64_t midpoint =
                event.start_bdt_seconds + (event.end_bdt_seconds - event.start_bdt_seconds) / 2;
            const auto* target =
                select_target_ephemeris(cnav2.records, event.prn, midpoint,
                                        config.processing.max_broadcast_age_sec);
            if (target == nullptr) {
                target = select_target_ephemeris(cnav1.records, event.prn, midpoint,
                                                 config.processing.max_broadcast_age_sec);
            }
            if (target == nullptr) {
                EventStationRow row;
                row.event = event;
                row.status = "no_broadcast_ephemeris";
                outputs.stations.push_back(std::move(row));
                continue;
            }
            const auto samples = broadcast_visibility_samples(
                *target, event.start_bdt_seconds, event.end_bdt_seconds,
                config.station.spp.visibility_interval_sec);
            if (samples.empty()) {
                EventStationRow row;
                row.event = event;
                row.status = "no_broadcast_track";
                outputs.stations.push_back(std::move(row));
                continue;
            }
            auto visibility = station::evaluate_visibility(
                bds_stations, samples, converter, date, config.station.min_elevation_deg);
            visible_by_event[event_key(event)] =
                station::rank_visible_stations(visibility);
            for (const auto& item : visible_by_event[event_key(event)]) {
                union_visible[item.station.id] = item;
            }
        }
        if (union_visible.empty()) continue;

        std::vector<station::VisibilityStats> union_ranked;
        for (auto& [station_id, item] : union_visible) {
            (void)station_id;
            union_ranked.push_back(std::move(item));
        }
        union_ranked = station::rank_visible_stations(union_ranked);
        std::map<std::string, station::ObservationCandidate> candidate_by_station;
        try {
            const auto candidates = station::fetch_observation_candidates(
                http, config.station.observation_index_url, union_ranked, date,
                config.station.observation_file_type);
            for (const auto& candidate : candidates) {
                candidate_by_station[candidate.station.id] = candidate;
            }
        } catch (const std::exception& error) {
            logger.warn("suspect observation catalog failed on " + date_text + ": " +
                        error.what());
        }

        std::map<std::string, std::vector<station::VisibilityStats>> selected_by_event;
        for (const auto& event : date_events) {
            const auto visibility_it = visible_by_event.find(event_key(event));
            if (visibility_it == visible_by_event.end() || visibility_it->second.empty()) {
                EventStationRow row;
                row.event = event;
                row.status = visibility_it == visible_by_event.end()
                                 ? "visibility_unavailable"
                                 : "no_visible_bds_station";
                outputs.stations.push_back(std::move(row));
                continue;
            }
            auto& selected = selected_by_event[event_key(event)];
            for (std::size_t rank = 0; rank < visibility_it->second.size(); ++rank) {
                if (selected.size() >=
                    static_cast<std::size_t>(config.station.max_station_count)) {
                    break;
                }
                const auto& item = visibility_it->second[rank];
                const auto candidate_it = candidate_by_station.find(item.station.id);
                EventStationRow row;
                row.event = event;
                row.station_id = item.station.id;
                row.geometric_rank = static_cast<int>(rank + 1);
                row.min_elevation_deg = item.min_elevation_deg;
                row.max_elevation_deg = item.max_elevation_deg;
                row.visible_duration_sec = item.visible_duration_s;
                if (candidate_it == candidate_by_station.end()) {
                    row.status = "no_observation_file";
                    outputs.stations.push_back(std::move(row));
                    continue;
                }
                row.observation_file = candidate_it->second.filename;
                row.status = "selected";
                selected.push_back(item);
                outputs.stations.push_back(std::move(row));
            }
        }

        std::map<std::string, station::ObservationDownload> downloads;
        for (const auto& [key, selected] : selected_by_event) {
            (void)key;
            for (const auto& item : selected) {
                if (downloads.contains(item.station.id)) continue;
                const auto candidate_it = candidate_by_station.find(item.station.id);
                if (candidate_it == candidate_by_station.end()) continue;
                auto download = station::download_observation(
                    config, http, candidate_it->second, date);
                logger.info("suspect observation " + item.station.id + " " + date_text +
                            ": " + download.status +
                            (download.error.empty() ? "" : " (" + download.error + ")"));
                downloads[item.station.id] = std::move(download);
                processed_station_keys.insert(date_text + "|" + item.station.id);
            }
        }
        for (auto& row : outputs.stations) {
            if (time::format_date(row.event.date) != date_text || row.station_id.empty()) continue;
            const auto download_it = downloads.find(row.station_id);
            if (download_it != downloads.end()) {
                row.download_status = download_it->second.status;
                if (!download_it->second.valid) row.status = "download_failed";
            }
        }

        std::int64_t first_bdt = date_events.front().start_bdt_seconds;
        std::int64_t last_bdt = date_events.front().end_bdt_seconds;
        for (const auto& event : date_events) {
            first_bdt = std::min(first_bdt, event.start_bdt_seconds);
            last_bdt = std::max(last_bdt, event.end_bdt_seconds);
        }
        first_bdt -= config.station.spp.event_padding_sec;
        last_bdt += config.station.spp.event_padding_sec;
        std::map<std::string, observation::RinexObservationData> parsed_by_station;
        for (const auto& [station_id, download] : downloads) {
            if (!download.valid) continue;
            try {
                parsed_by_station[station_id] = observation::parse_rinex_observation(
                    download.local_path, converter, true, first_bdt, last_bdt);
            } catch (const std::exception& error) {
                logger.warn("suspect OBS parse failed for " + station_id + ": " + error.what());
            }
        }

        for (const auto& event : date_events) {
            const auto selected_it = selected_by_event.find(event_key(event));
            if (selected_it == selected_by_event.end()) continue;
            bool event_success = false;
            for (const auto& visibility : selected_it->second) {
                const auto parsed_it = parsed_by_station.find(visibility.station.id);
                if (parsed_it == parsed_by_station.end()) continue;
                const auto& observations = parsed_it->second;
                if (!observations.header.has_approx_position) {
                    logger.warn("suspect SPP station " + visibility.station.id +
                                " has no APPROX POSITION XYZ");
                    continue;
                }
                const auto event_observations = subset_epochs(
                    observations,
                    event.start_bdt_seconds - config.station.spp.event_padding_sec,
                    event.end_bdt_seconds + config.station.spp.event_padding_sec);
                if (event_observations.epochs.empty()) continue;
                const coordinates::Vec3 reference{observations.header.approx_x_m,
                                                  observations.header.approx_y_m,
                                                  observations.header.approx_z_m};
                auto series = spp::compute_station_spp(
                    event_observations, cnav1.records, cnav2.records,
                    visibility.station.id, reference, converter,
                    config.station.spp, config.station,
                    config.processing.max_broadcast_age_sec,
                    std::vector<std::string>{event.prn});
                EventSummaryRow summary;
                summary.event = event;
                summary.station_id = visibility.station.id;
                summary.epoch_count = series.epochs.size();
                summary.status = "no_spp_epoch";
                double sum_include_error = 0.0;
                double sum_exclude_error = 0.0;
                double sum_improvement = 0.0;
                double sum_position_difference = 0.0;
                double sum_clock_difference = 0.0;
                double sum_include_residual_rms = 0.0;
                double sum_exclude_residual_rms = 0.0;
                double sum_abs_target_t = 0.0;
                double sum_rejected_position_difference = 0.0;
                for (const auto& epoch : series.epochs) {
                    if (epoch.modes.size() < 2) continue;
                    EventEpochRow row;
                    row.event = event;
                    row.station_id = visibility.station.id;
                    row.epoch_utc = epoch.epoch_utc;
                    row.bdt_seconds = epoch.bdt_seconds;
                    row.reference_ecef_m = epoch.station_reference_ecef_m;
                    row.reference_geodetic = epoch.station_reference_geodetic;
                    row.include_target = epoch.modes[0].solution;
                    row.exclude_target = epoch.modes[1].solution;
                    if (row.include_target.valid) {
                        const auto comparison =
                            compare_solution(row.include_target, row.reference_ecef_m);
                        row.include_error_3d_m = comparison.error_3d_m;
                        row.include_horizontal_error_m = comparison.horizontal_m;
                        row.include_vertical_error_m = comparison.vertical_m;
                    }
                    if (row.exclude_target.valid) {
                        const auto comparison =
                            compare_solution(row.exclude_target, row.reference_ecef_m);
                        row.exclude_error_3d_m = comparison.error_3d_m;
                        row.exclude_horizontal_error_m = comparison.horizontal_m;
                        row.exclude_vertical_error_m = comparison.vertical_m;
                    }
                    if (row.include_target.valid &&
                        row.include_target.degrees_of_freedom > 0 &&
                        row.include_target.unit_weight_sigma_m > 0.0) {
                        const auto target_it = std::find_if(
                            row.include_target.residuals.begin(),
                            row.include_target.residuals.end(),
                            [&](const auto& residual) {
                                return residual.prn == event.prn;
                            });
                        if (target_it != row.include_target.residuals.end()) {
                            row.data_snooping_tested = true;
                            row.target_residual_m = target_it->residual_m;
                            row.target_leverage = target_it->leverage;
                            row.target_t_statistic = target_it->studentized_residual;
                            row.t_critical = spp::student_t_quantile(
                                1.0 - 0.5 * config.station.spp.data_snooping_alpha,
                                row.include_target.degrees_of_freedom);
                            row.target_rejected =
                                std::abs(row.target_t_statistic) > row.t_critical;
                            ++summary.data_snooping_tested_epochs;
                            sum_abs_target_t += std::abs(row.target_t_statistic);
                            summary.max_abs_target_t =
                                std::max(summary.max_abs_target_t,
                                         std::abs(row.target_t_statistic));
                            if (row.target_rejected) {
                                ++summary.data_snooping_rejected_epochs;
                            }
                        }
                    }
                    if (row.include_target.valid && row.exclude_target.valid) {
                        row.position_difference_3d_m =
                            (row.include_target.receiver_ecef_m -
                             row.exclude_target.receiver_ecef_m).norm();
                        row.clock_difference_m =
                            row.include_target.receiver_clock_bias_m -
                            row.exclude_target.receiver_clock_bias_m;
                        ++summary.valid_pair_count;
                        sum_include_error += row.include_error_3d_m;
                        sum_exclude_error += row.exclude_error_3d_m;
                        sum_improvement +=
                            row.include_error_3d_m - row.exclude_error_3d_m;
                        sum_position_difference += row.position_difference_3d_m;
                        sum_clock_difference += row.clock_difference_m;
                        sum_include_residual_rms += row.include_target.residual_rms_m;
                        sum_exclude_residual_rms += row.exclude_target.residual_rms_m;
                        summary.max_position_difference_3d_m =
                            std::max(summary.max_position_difference_3d_m,
                                     row.position_difference_3d_m);
                        if (row.target_rejected) {
                            sum_rejected_position_difference +=
                                row.position_difference_3d_m;
                        }
                    }
                    outputs.epochs.push_back(std::move(row));
                }
                if (summary.valid_pair_count > 0) {
                    const double count = static_cast<double>(summary.valid_pair_count);
                    summary.status = "computed";
                    summary.mean_include_error_3d_m = sum_include_error / count;
                    summary.mean_exclude_error_3d_m = sum_exclude_error / count;
                    summary.mean_error_improvement_m = sum_improvement / count;
                    summary.mean_position_difference_3d_m = sum_position_difference / count;
                    summary.mean_clock_difference_m = sum_clock_difference / count;
                    summary.mean_include_residual_rms_m = sum_include_residual_rms / count;
                    summary.mean_exclude_residual_rms_m = sum_exclude_residual_rms / count;
                    event_success = true;
                    ++result.valid_solution_count;
                    result.epoch_count += summary.valid_pair_count;
                } else {
                    ++result.failed_solution_count;
                }
                if (summary.data_snooping_tested_epochs > 0) {
                    const double tested =
                        static_cast<double>(summary.data_snooping_tested_epochs);
                    summary.data_snooping_rejection_ratio =
                        static_cast<double>(summary.data_snooping_rejected_epochs) / tested;
                    summary.mean_abs_target_t = sum_abs_target_t / tested;
                    if (summary.data_snooping_rejected_epochs > 0) {
                        summary.mean_rejected_position_difference_3d_m =
                            sum_rejected_position_difference /
                            static_cast<double>(summary.data_snooping_rejected_epochs);
                    }
                    if (summary.data_snooping_tested_epochs <
                        static_cast<std::size_t>(
                            config.station.spp.data_snooping_min_epochs)) {
                        summary.data_snooping_status = "insufficient_epochs";
                    } else if (summary.data_snooping_rejection_ratio >=
                               config.station.spp.data_snooping_rejection_ratio) {
                        summary.data_snooping_status = "target_rejected";
                    } else {
                        summary.data_snooping_status = "not_rejected";
                    }
                } else {
                    summary.data_snooping_status = "target_not_tested";
                }
                outputs.summaries.push_back(std::move(summary));
            }
            if (event_success) outputs.successful_events.insert(event_key(event));
        }
    }

    result.station_count = processed_station_keys.size();
    result.successful_event_count = outputs.successful_events.size();
    write_fault_db_outputs(result, outputs);
    result.success = result.event_count > 0 && result.successful_event_count > 0;
    logger.info("fault_db SPP completed: events=" + std::to_string(result.event_count) +
                ", successful_events=" + std::to_string(result.successful_event_count) +
                ", stations=" + std::to_string(result.station_count));
}

}  // namespace

SppStageResult run_spp_stage(const config::Config& config,
                             const std::filesystem::path& config_path,
                             logging::Logger& logger) {
    SppStageResult result;
    result.run_id = make_run_id();
    result.run_dir = config.storage.output_dir / "runs" / result.run_id;
    io::ensure_directory(result.run_dir);
    logger.set_file(result.run_dir / "spp.log");
    try {
        if (!config.station.spp.enabled) {
            throw std::runtime_error("station.spp.enabled is false");
        }
        std::filesystem::copy_file(config_path, result.run_dir / "config.yaml",
                                   std::filesystem::copy_options::overwrite_existing);
        if (config.station.spp.source == "fault_db") {
            run_fault_db_spp(config, logger, result);
            write_run_metadata(result.run_dir / "run.json", config_path, result);
            logger.info("fault_db SPP outputs: " + io::path_to_utf8(result.epochs_csv) +
                        ", " + io::path_to_utf8(result.summary_csv));
            return result;
        }
        const auto converter = config::make_time_converter(config.time);
        const auto start_bdt = converter.bdt_seconds_from_utc(
            time::CivilDateTime{config.date.utc_date, 0, 0, 0.0});
        const auto end_bdt = converter.bdt_seconds_from_utc(
            time::CivilDateTime{time::add_days(config.date.utc_date, 1), 0, 0, 0.0}) - 1;
        const auto broadcast_path = find_broadcast_navigation(config, config.date.utc_date);
        const auto cnav1 = ephemeris::parse_rinex_nav(broadcast_path, "CNV1");
        const auto cnav2 = ephemeris::parse_rinex_nav(broadcast_path, "CNV2");
        logger.info("SPP broadcast input: " + io::path_to_utf8(broadcast_path));

        const auto files = cached_observation_files(config);
        result.epochs_csv =
            config.output.spp_dir /
            ("spp_epochs_" + time::format_date(config.date.utc_date) + "_" +
             config.satellite.prn + ".csv");
        result.satellites_csv =
            config.output.spp_dir /
            ("spp_satellites_" + time::format_date(config.date.utc_date) + "_" +
             config.satellite.prn + ".csv");
        io::ensure_directory(config.output.spp_dir);

        std::vector<spp::StationSppSeries> all_series;
        for (const auto& file : files) {
            try {
                const auto observations =
                    observation::parse_rinex_observation(
                        file, converter, true, start_bdt, end_bdt);
                if (!observations.header.has_approx_position) {
                    logger.warn("SPP skipped " + io::path_to_utf8(file) +
                                ": OBS header has no APPROX POSITION XYZ");
                    continue;
                }
                const std::string station_id = file.parent_path().filename().string();
                const coordinates::Vec3 reference{observations.header.approx_x_m,
                                                  observations.header.approx_y_m,
                                                  observations.header.approx_z_m};
                auto series = spp::compute_station_spp(
                    observations, cnav1.records, cnav2.records, station_id, reference,
                    converter, config.station.spp, config.station,
                    config.processing.max_broadcast_age_sec,
                    std::vector<std::string>{config.satellite.prn});
                ++result.station_count;
                result.epoch_count += series.epochs.size();
                result.valid_solution_count += series.valid_solution_count;
                result.failed_solution_count += series.failed_solution_count;
                logger.info("SPP " + station_id + ": epochs=" +
                            std::to_string(series.epochs.size()) + ", valid=" +
                            std::to_string(series.valid_solution_count) + ", failed=" +
                            std::to_string(series.failed_solution_count));
                all_series.push_back(std::move(series));
            } catch (const std::exception& error) {
                logger.warn("SPP failed for " + io::path_to_utf8(file) + ": " + error.what());
            }
        }
        write_spp_csv(result.epochs_csv, result.satellites_csv, all_series);
        result.success = result.station_count > 0 && result.valid_solution_count > 0;
        write_run_metadata(result.run_dir / "run.json", config_path, result);
        logger.info("SPP stage completed: stations=" + std::to_string(result.station_count) +
                    ", epochs=" + std::to_string(result.epoch_count) +
                    ", valid=" + std::to_string(result.valid_solution_count));
    } catch (const std::exception& error) {
        result.success = false;
        logger.error(std::string("SPP stage exception: ") + error.what());
        write_run_metadata(result.run_dir / "run.json", config_path, result);
    }
    return result;
}

}  // namespace sis_eval::app
