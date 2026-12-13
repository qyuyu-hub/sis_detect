#include "sis_eval/module2.hpp"

#include "sis_eval/anomaly.hpp"
#include "sis_eval/bds_orbit.hpp"
#include "sis_eval/coordinates.hpp"
#include "sis_eval/file_util.hpp"
#include "sis_eval/json.hpp"
#include "sis_eval/rinex_nav.hpp"
#include "sis_eval/sp3.hpp"
#include "sis_eval/version.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <filesystem>
#include <iomanip>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>

#include <windows.h>

namespace sis_eval::app {
namespace {

struct InputProducts {
    std::filesystem::path broadcast;
    std::filesystem::path orbit;
};

struct CsvRow {
    std::int64_t bdt_seconds = 0;
    std::string epoch_utc;
    std::int64_t bdt_week = 0;
    double bdt_sow = 0.0;
    std::string prn;
    bool valid = false;
    std::string error_note;
    std::optional<double> brdc_x;
    std::optional<double> brdc_y;
    std::optional<double> brdc_z;
    std::optional<double> prec_x;
    std::optional<double> prec_y;
    std::optional<double> prec_z;
    std::optional<double> dx;
    std::optional<double> dy;
    std::optional<double> dz;
    std::optional<double> radial;
    std::optional<double> along;
    std::optional<double> cross;
    std::optional<double> error_3d;
    std::optional<double> orbit_plane_error_m;
    std::optional<double> sisa_oe_m;
    std::optional<double> sisai_oe_threshold_m;
    std::optional<bool> sisai_oe_exceeded;
    std::optional<double> sisai_oe;
    std::optional<double> sisai_ocb;
    std::optional<double> sisai_oc1;
    std::optional<double> sisai_oc2;
    std::optional<double> dt_since_top_s;
    std::optional<double> sisa_oc_m;
    std::optional<double> sisa_m;
    std::string sisai_oc_terms;
    std::optional<double> sismai;
    std::optional<int> health;
    std::optional<int> integrity_flags;
    std::optional<int> dif;
    std::optional<int> sif;
    std::optional<int> aif;
    std::string brdc_frame;
    std::string prec_frame;
    std::string frame_alignment;
    std::string time_scale = "BDT";
    std::string interpolation_method;
    int interpolation_order = 0;
};

std::string make_run_id() {
    std::string stamp = time::now_utc_iso8601();
    stamp.erase(std::remove_if(stamp.begin(), stamp.end(), [](char ch) {
                    return ch == '-' || ch == ':' || ch == 'T' || ch == 'Z';
                }), stamp.end());
    return "module2_" + stamp + "_" + std::to_string(GetCurrentProcessId()) + "_" +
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

std::string lower(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(),
                   [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    return value;
}

bool has_extension(const std::filesystem::path& path, const std::string& extension) {
    return lower(path.extension().string()) == lower(extension);
}

std::filesystem::path first_product(const std::filesystem::path& directory, const std::string& extension) {
    if (!std::filesystem::exists(directory)) return {};
    std::vector<std::filesystem::path> files;
    for (const auto& entry : std::filesystem::directory_iterator(directory)) {
        if (entry.is_regular_file() && has_extension(entry.path(), extension)) {
            files.push_back(entry.path());
        }
    }
    std::sort(files.begin(), files.end());
    return files.empty() ? std::filesystem::path{} : files.front();
}

InputProducts load_input_products(const config::Config& config) {
    InputProducts products;
    const std::filesystem::path manifest_path =
        config.storage.manifest_dir / (time::year_doy_text(config.date.utc_date) + ".json");
    if (std::filesystem::exists(manifest_path)) {
        const std::string text = io::read_text(manifest_path);
        const json::Value root = json::parse(text);
        const auto& files = root.require("files", "manifest").as_array("manifest.files");
        for (const auto& item : files) {
            const bool valid = item.find("valid") != nullptr && item.find("valid")->as_bool("manifest.valid");
            if (!valid) continue;
            const std::string type = item.require("product_type", "manifest file").as_string("manifest.product_type");
            if (item.find("extracted_path") == nullptr) continue;
            const std::filesystem::path extracted =
                item.find("extracted_path")->as_string("manifest.extracted_path");
            if (type == "broadcast" && products.broadcast.empty()) products.broadcast = extracted;
            if (type == "precise_orbit" && products.orbit.empty()) products.orbit = extracted;
        }
    }
    const std::filesystem::path root = config.storage.processed_dir / std::to_string(config.date.utc_date.year);
    std::ostringstream doy;
    doy << std::setfill('0') << std::setw(3) << time::day_of_year(config.date.utc_date);
    if (products.broadcast.empty()) products.broadcast = first_product(root / doy.str() / "broadcast", ".rnx");
    if (products.orbit.empty()) products.orbit = first_product(root / doy.str() / "precise", ".sp3");
    if (products.broadcast.empty() || products.orbit.empty() || !std::filesystem::exists(products.broadcast) ||
        !std::filesystem::exists(products.orbit)) {
        throw std::runtime_error(
            "module 2 input is missing; run module 1 for date " + time::format_date(config.date.utc_date));
    }
    return products;
}

std::string csv_cell(const std::string& value) {
    if (value.find_first_of(",\"\r\n") == std::string::npos) return value;
    std::string escaped = "\"";
    for (const char ch : value) {
        if (ch == '"') escaped += "\"\"";
        else escaped += ch;
    }
    escaped += '"';
    return escaped;
}

std::string number(double value, int precision = 6) {
    std::ostringstream out;
    out << std::fixed << std::setprecision(precision) << value;
    return out.str();
}

std::string optional_number(const std::optional<double>& value, int precision = 6) {
    return value.has_value() ? number(*value, precision) : std::string{};
}

std::string optional_int(const std::optional<int>& value) {
    return value.has_value() ? std::to_string(*value) : std::string{};
}

std::string csv_line(const CsvRow& row) {
    std::ostringstream out;
    out << csv_cell(row.epoch_utc) << ',' << row.bdt_week << ',' << number(row.bdt_sow, 3) << ','
        << csv_cell(row.prn) << ',' << optional_number(row.brdc_x) << ',' << optional_number(row.brdc_y) << ','
        << optional_number(row.brdc_z) << ',' << optional_number(row.prec_x) << ',' << optional_number(row.prec_y)
        << ',' << optional_number(row.prec_z) << ',' << optional_number(row.dx) << ',' << optional_number(row.dy)
        << ',' << optional_number(row.dz) << ',' << optional_number(row.radial) << ','
        << optional_number(row.along) << ',' << optional_number(row.cross) << ','
        << optional_number(row.error_3d) << ',' << optional_number(row.orbit_plane_error_m) << ','
        << optional_number(row.sisa_oe_m) << ',' << optional_number(row.sisai_oe_threshold_m) << ','
        << (row.sisai_oe_exceeded.has_value() ? (*row.sisai_oe_exceeded ? "true" : "false") : "") << ','
        << optional_number(row.sisai_oe) << ',' << optional_number(row.sisai_ocb) << ','
        << optional_number(row.sisai_oc1) << ',' << optional_number(row.sisai_oc2) << ','
        << csv_cell(row.time_scale) << ','
        << csv_cell(row.prec_frame) << ',' << (row.valid ? "true" : "false") << ','
        << csv_cell(row.error_note) << ',' << csv_cell(row.brdc_frame) << ',' << csv_cell(row.prec_frame) << ','
        << csv_cell(row.frame_alignment) << ',' << csv_cell(row.interpolation_method) << ','
        << row.interpolation_order << ',' << optional_number(row.dt_since_top_s, 3) << ','
        << optional_number(row.sisa_oc_m) << ',' << optional_number(row.sisa_m) << ','
        << csv_cell(row.sisai_oc_terms) << ',' << optional_number(row.sismai, 0) << ','
        << optional_int(row.health) << ',' << optional_int(row.integrity_flags) << ','
        << optional_int(row.dif) << ',' << optional_int(row.sif) << ',' << optional_int(row.aif) << '\n';
    return out.str();
}

const char* csv_header() {
    return "epoch_utc,bdt_week,bdt_sow,prn,brdc_x_m,brdc_y_m,brdc_z_m,prec_x_m,prec_y_m,prec_z_m,"
           "dx_m,dy_m,dz_m,radial_m,along_track_m,cross_track_m,position_error_3d_m,orbit_plane_error_m,"
           "sisa_oe_m,sisai_oe_threshold_m,sisai_oe_exceeded,sisai_oe,sisai_ocb,sisai_oc1,sisai_oc2,"
           "time_scale,coordinate_frame,valid,error_note,brdc_frame,prec_frame,frame_alignment,"
           "interpolation_method,interpolation_order,dt_since_top_s,sisa_oc_m,sisa_m,sisai_oc_terms,"
           "sismai,health,integrity_flags,dif,sif,aif\n";
}

void write_run_metadata(const std::filesystem::path& path, const std::string& run_id,
                        const std::filesystem::path& config_path, const InputProducts& inputs,
                        const Module2Result& result) {
    std::ostringstream out;
    out << "{\n";
    out << "  \"run_id\": " << quote(run_id) << ",\n";
    out << "  \"application\": " << quote(std::string(kApplicationName)) << ",\n";
    out << "  \"application_version\": " << quote(std::string(kApplicationVersion)) << ",\n";
    out << "  \"module\": 2,\n";
    out << "  \"status\": " << quote(result.success ? "success" : "failed") << ",\n";
    out << "  \"config_source\": " << quote(io::relative_path_text(config_path)) << ",\n";
    out << "  \"config_snapshot\": \"config.yaml\",\n";
    out << "  \"config_sha256\": " << quote(std::filesystem::exists(config_path) ? io::sha256_hex(config_path) : "") << ",\n";
    out << "  \"broadcast_input\": " << quote(io::relative_path_text(inputs.broadcast)) << ",\n";
    out << "  \"precise_orbit_input\": " << quote(io::relative_path_text(inputs.orbit)) << ",\n";
    out << "  \"broadcast_sha256\": " << quote(std::filesystem::exists(inputs.broadcast) ? io::sha256_hex(inputs.broadcast) : "") << ",\n";
    out << "  \"precise_orbit_sha256\": " << quote(std::filesystem::exists(inputs.orbit) ? io::sha256_hex(inputs.orbit) : "") << ",\n";
    out << "  \"source_records\": " << result.source_records << ",\n";
    out << "  \"output_rows\": " << result.output_rows << ",\n";
    out << "  \"valid_rows\": " << result.valid_rows << ",\n";
    out << "  \"invalid_rows\": " << result.invalid_rows << ",\n";
    out << "  \"outputs\": [";
    for (std::size_t i = 0; i < result.outputs.size(); ++i) {
        if (i != 0) out << ", ";
        out << quote(io::relative_path_text(result.outputs[i]));
    }
    out << "]\n";
    out << "}\n";
    io::write_text(path, out.str());
}

}  // namespace

Module2Result run_module2(const config::Config& config, const std::filesystem::path& config_path,
                          logging::Logger& logger) {
    Module2Result result;
    result.run_id = make_run_id();
    result.run_dir = config.storage.output_dir / "runs" / result.run_id;
    io::ensure_directory(result.run_dir);
    logger.set_file(result.run_dir / "module2.log");
    InputProducts inputs;
    try {
        logger.info("starting module 2; run_id=" + result.run_id);
        inputs = load_input_products(config);
        logger.info("broadcast input: " + io::path_to_utf8(inputs.broadcast));
        logger.info("precise orbit input: " + io::path_to_utf8(inputs.orbit));
        std::filesystem::copy_file(config_path, result.run_dir / "config.yaml",
                                   std::filesystem::copy_options::overwrite_existing);

        const time::TimeConverter converter = config::make_time_converter(config.time);
        const ephemeris::RinexNavData nav =
            ephemeris::parse_rinex_nav(inputs.broadcast, config.download.broadcast.message_type);
        const ephemeris::Sp3Data sp3 = ephemeris::parse_sp3(inputs.orbit, converter);
        result.source_records = nav.records.size();
        if (nav.records.empty()) {
            throw std::runtime_error("no BDS ephemeris records matched broadcast.message_type=" +
                                         config.download.broadcast.message_type);
        }
        logger.info("RINEX NAV: records=" + std::to_string(nav.records.size()) +
                    ", duplicates=" + std::to_string(nav.duplicate_records) +
                    ", unhealthy=" + std::to_string(nav.unhealthy_records) +
                    ", malformed=" + std::to_string(nav.malformed_records));
        logger.info("SP3: version=" + std::string(1, sp3.version) + ", frame=" + sp3.coordinate_frame +
                    ", interval_sec=" + number(sp3.interval_s, 1));

        if (config.processing.precise_interpolation != "lagrange") {
            throw std::runtime_error("only lagrange precise interpolation is implemented");
        }
        const std::int64_t utc_day_start =
            time::unix_seconds_utc(time::CivilDateTime{config.date.utc_date, 0, 0, 0.0});
        const std::int64_t utc_day_end = utc_day_start + 86400;

        std::set<std::string> selected_prns;
        if (!config.satellite.prn_filter.empty()) {
            selected_prns.insert(config.satellite.prn_filter.begin(), config.satellite.prn_filter.end());
        } else {
            for (const auto& record : nav.records) selected_prns.insert(record.prn);
        }

        io::ensure_directory(config.output.orbit_diff_dir);
        const std::int64_t bdt_day_start = converter.bdt_seconds_from_utc(
            time::CivilDateTime{config.date.utc_date, 0, 0, 0.0});
        const std::int64_t bdt_day_end = bdt_day_start + 86400;
        for (const std::string& prn : selected_prns) {
            std::vector<const ephemeris::BdsEphemeris*> prn_records;
            for (const auto& record : nav.records) {
                if (record.prn == prn) prn_records.push_back(&record);
            }
            if (prn_records.empty()) continue;

            struct Job {
                std::int64_t target_bdt = 0;
                const ephemeris::BdsEphemeris* ephemeris = nullptr;
            };
            std::vector<Job> jobs;
            if (config.processing.sample_interval_sec == 0) {
                for (const auto* record : prn_records) {
                    const std::int64_t target = ephemeris::bdt_seconds(*record);
                    const time::CivilDateTime utc = converter.utc_from_bdt_seconds(target);
                    const std::int64_t utc_seconds = time::unix_seconds_utc(utc);
                    if (utc_seconds >= utc_day_start && utc_seconds < utc_day_end) {
                        jobs.push_back(Job{target, record});
                    }
                }
            } else {
                for (std::int64_t target = bdt_day_start; target < bdt_day_end;
                     target += config.processing.sample_interval_sec) {
                    const ephemeris::BdsEphemeris* selected = nullptr;
                    for (const auto* record : prn_records) {
                        if (ephemeris::bdt_seconds(*record) <= target) selected = record;
                        else break;
                    }
                    if (selected != nullptr && target - ephemeris::bdt_seconds(*selected) >
                                               config.processing.max_broadcast_age_sec) {
                        selected = nullptr;
                    }
                    jobs.push_back(Job{target, selected});
                }
            }
            if (jobs.empty()) continue;

            std::vector<CsvRow> rows;
            rows.reserve(jobs.size());
            const auto satellite_it = sp3.satellites.find(prn);
            for (const Job& job : jobs) {
                CsvRow row;
                row.bdt_seconds = job.target_bdt;
                const time::CivilDateTime utc = converter.utc_from_bdt_seconds(row.bdt_seconds);
                row.epoch_utc = time::format_utc(utc, 3);
                const time::WeekSecond bdt = converter.bdt_week_second_from_seconds(row.bdt_seconds);
                row.bdt_week = bdt.week;
                row.bdt_sow = bdt.sow;
                row.prn = prn;
                row.brdc_frame = "BDCS";
                row.prec_frame = sp3.coordinate_frame.empty() ? "unknown" : sp3.coordinate_frame;
                row.frame_alignment = config.coordinates.apply_helmert ? "helmert_broadcast_to_precise" : "identity";
                row.interpolation_method = config.processing.precise_interpolation;
                row.interpolation_order = config.processing.interpolation_order;

                if (job.ephemeris == nullptr) {
                    row.error_note = "no broadcast ephemeris within configured maximum age";
                    rows.push_back(row);
                    continue;
                }
                row.sisai_oe = job.ephemeris->sisai_oe;
                row.sisai_ocb = job.ephemeris->sisai_ocb;
                row.sisai_oc1 = job.ephemeris->sisai_oc1;
                row.sisai_oc2 = job.ephemeris->sisai_oc2;
                row.sismai = job.ephemeris->sismai;
                row.health = job.ephemeris->health;
                row.integrity_flags = job.ephemeris->integrity_flags;
                row.dif = (job.ephemeris->integrity_flags >> 2) & 1;
                row.sif = (job.ephemeris->integrity_flags >> 1) & 1;
                row.aif = job.ephemeris->integrity_flags & 1;
                const double dt_since_top = anomaly::dt_since_top_s(
                    job.ephemeris->week, job.ephemeris->t_op, row.bdt_seconds);
                row.dt_since_top_s = dt_since_top;
                try {
                    row.sisa_oe_m = anomaly::sisa_index_upper_bound_m(job.ephemeris->sisai_oe);
                    row.sisai_oe_threshold_m =
                        config.processing.sisai_threshold_factor * *row.sisa_oe_m;
                } catch (const std::exception&) {
                    row.sisa_oe_m.reset();
                    row.sisai_oe_threshold_m.reset();
                }
                const auto oc_envelope = anomaly::sisa_oc_envelope(
                    job.ephemeris->sisai_ocb, job.ephemeris->sisai_oc1, job.ephemeris->sisai_oc2,
                    dt_since_top, config.processing.sisa_oc1_constant_n);
                if (oc_envelope.available) {
                    row.sisa_oc_m = oc_envelope.sisa_oc_m;
                    if (oc_envelope.oc1_available && oc_envelope.oc2_available) {
                        row.sisai_oc_terms = "oc1+oc2";
                    } else if (oc_envelope.oc1_available) {
                        row.sisai_oc_terms = "oc1";
                    } else if (oc_envelope.oc2_available) {
                        row.sisai_oc_terms = "oc2";
                    } else {
                        row.sisai_oc_terms = "ocb_only";
                    }
                    if (row.sisa_oe_m.has_value()) {
                        try {
                            row.sisa_m = anomaly::combined_sisa_m(*row.sisa_oe_m, oc_envelope.sisa_oc_m,
                                                                  job.ephemeris->sat_type);
                        } catch (const std::exception&) {
                            row.sisa_m.reset();
                        }
                    }
                } else {
                    row.sisai_oc_terms = "unavailable";
                }
                const auto broadcast = ephemeris::broadcast_orbit_state(*job.ephemeris, row.bdt_seconds);
                if (!broadcast.valid) {
                    row.error_note = broadcast.error;
                    rows.push_back(row);
                    continue;
                }
                if (satellite_it == sp3.satellites.end()) {
                    row.error_note = "target PRN is absent from SP3";
                    rows.push_back(row);
                    continue;
                }
                const auto precise = ephemeris::interpolate_sp3_lagrange(
                    satellite_it->second, row.bdt_seconds, config.processing.interpolation_order,
                    config.processing.max_interpolation_gap_sec);
                if (!precise.valid) {
                    row.error_note = precise.error;
                    rows.push_back(row);
                    continue;
                }
                if (row.prec_frame == "unknown") {
                    row.error_note = "SP3 coordinate frame is unknown";
                    rows.push_back(row);
                    continue;
                }

                coordinates::Vec3 brdc = broadcast.position_m;
                if (config.coordinates.apply_helmert) {
                    brdc = coordinates::helmert_transform(brdc, config.coordinates.helmert_params);
                }
                const coordinates::Vec3 delta = brdc - precise.position_m;
                const auto rac = coordinates::radial_along_cross(delta, precise.position_m, precise.velocity_mps);
                row.brdc_x = brdc.x;
                row.brdc_y = brdc.y;
                row.brdc_z = brdc.z;
                row.prec_x = precise.position_m.x;
                row.prec_y = precise.position_m.y;
                row.prec_z = precise.position_m.z;
                row.dx = delta.x;
                row.dy = delta.y;
                row.dz = delta.z;
                row.radial = rac.radial_m;
                row.along = rac.along_track_m;
                row.cross = rac.cross_track_m;
                row.error_3d = delta.norm();
                row.orbit_plane_error_m = anomaly::orbit_plane_error_m(row.along.value(), row.cross.value());
                if (row.sisai_oe_threshold_m.has_value()) {
                    row.sisai_oe_exceeded = *row.orbit_plane_error_m > *row.sisai_oe_threshold_m;
                }
                row.valid = true;
                rows.push_back(row);
            }
            const std::filesystem::path output =
                config.output.orbit_diff_dir / ("orbit_diff_" + time::format_date(config.date.utc_date) + "_" + prn + ".csv");
            std::string text = csv_header();
            for (const auto& row : rows) {
                text += csv_line(row);
                ++result.output_rows;
                if (row.valid) ++result.valid_rows;
                else ++result.invalid_rows;
            }
            io::write_text(output, text);
            result.outputs.push_back(output);
            logger.info("wrote " + io::path_to_utf8(output) + ": rows=" + std::to_string(rows.size()));
        }
        if (result.outputs.empty()) {
            throw std::runtime_error("module 2 produced no output; no selected BDS records matched the configured date");
        }
        result.success = true;
        logger.info("module 2 completed: files=" + std::to_string(result.outputs.size()) +
                    ", rows=" + std::to_string(result.output_rows) +
                    ", valid=" + std::to_string(result.valid_rows) +
                    ", invalid=" + std::to_string(result.invalid_rows));
    } catch (const std::exception& error) {
        result.success = false;
        logger.error(std::string("module 2 exception: ") + error.what());
    }
    write_run_metadata(result.run_dir / "run.json", result.run_id, config_path, inputs, result);
    return result;
}

}  // namespace sis_eval::app


