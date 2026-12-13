#include "sis_eval/anomaly.hpp"

#include "sis_eval/file_util.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace sis_eval::anomaly {
namespace {

std::vector<std::string> split_csv_line(const std::string& line) {
    std::vector<std::string> fields;
    std::string value;
    bool quoted = false;
    for (std::size_t i = 0; i < line.size(); ++i) {
        const char ch = line[i];
        if (quoted) {
            if (ch == '"' && i + 1 < line.size() && line[i + 1] == '"') {
                value += '"';
                ++i;
            } else if (ch == '"') {
                quoted = false;
            } else {
                value += ch;
            }
        } else if (ch == '"') {
            quoted = true;
        } else if (ch == ',') {
            fields.push_back(value);
            value.clear();
        } else {
            value += ch;
        }
    }
    fields.push_back(value);
    return fields;
}

std::size_t required_column(const std::vector<std::string>& header, const std::string& name) {
    const auto it = std::find(header.begin(), header.end(), name);
    if (it == header.end()) throw std::runtime_error("orbit diff CSV is missing column: " + name);
    return static_cast<std::size_t>(std::distance(header.begin(), it));
}

std::optional<std::size_t> optional_column(const std::vector<std::string>& header, const std::string& name) {
    const auto it = std::find(header.begin(), header.end(), name);
    if (it == header.end()) return std::nullopt;
    return static_cast<std::size_t>(std::distance(header.begin(), it));
}

std::string cell_at(const std::vector<std::string>& fields, const std::optional<std::size_t>& column) {
    if (!column.has_value() || *column >= fields.size()) return {};
    return fields[*column];
}

double parse_double(const std::string& text, const std::string& column) {
    if (text.empty()) throw std::runtime_error("empty numeric value in column " + column);
    try {
        return std::stod(text);
    } catch (const std::exception&) {
        throw std::runtime_error("invalid numeric value in column " + column + ": " + text);
    }
}

std::int64_t bdt_seconds_from_week_sow(double week, double sow) {
    return static_cast<std::int64_t>(std::llround(week * 604800.0 + sow));
}

}  // namespace

double orbit_plane_error_m(double along_track_m, double cross_track_m) {
    return std::sqrt(along_track_m * along_track_m + cross_track_m * cross_track_m);
}

double sisa_index_upper_bound_m(double sisai_index) {
    // Jian et al. (2026), Table 2: SISAIoe / SISAIocb index to SISA upper bound.
    static constexpr double table[] = {
        0.00,  // index -16: no prediction, rejected below
        0.01, 0.02, 0.03, 0.04, 0.06, 0.08, 0.11, 0.15,
        0.21, 0.30, 0.43, 0.60, 0.85, 1.20, 1.70, 2.40,
        3.40, 4.85, 6.85, 9.65, 13.65, 24.00, 48.00, 96.00,
        192.00, 384.00, 768.00, 1536.00, 3072.00, 6144.00,
        0.00   // index 15: >6144 m, no finite upper bound
    };
    const long index = std::lround(sisai_index);
    if (std::abs(sisai_index - static_cast<double>(index)) > 1e-9 || index < -16 || index > 15) {
        throw std::runtime_error("SISAI index is outside -16..15: " + std::to_string(sisai_index));
    }
    if (index == -16) throw std::runtime_error("SISAI index -16 has no accuracy prediction");
    if (index == 15) throw std::runtime_error("SISAI index 15 only defines SISA > 6144 m");
    return table[index + 16];
}

double sisa_oc1_m(double sisai_oc1_index, int constant_n) {
    const long index = std::lround(sisai_oc1_index);
    if (std::abs(sisai_oc1_index - static_cast<double>(index)) > 1e-9 || index < 0 || index > 7) {
        throw std::runtime_error("SISAIoc1 index is outside 0..7: " + std::to_string(sisai_oc1_index));
    }
    if (constant_n < 1 || constant_n > 14) {
        throw std::runtime_error("SISAoc1 conversion constant N is outside 1..14");
    }
    return std::pow(2.0, -static_cast<double>(index + constant_n));
}

double sisa_oc2_m(double sisai_oc2_index) {
    const long index = std::lround(sisai_oc2_index);
    if (std::abs(sisai_oc2_index - static_cast<double>(index)) > 1e-9 || index < 0 || index > 7) {
        throw std::runtime_error("SISAIoc2 index is outside 0..7: " + std::to_string(sisai_oc2_index));
    }
    return std::pow(2.0, -static_cast<double>(index + 28));
}

double sisa_oc_m(double sisa_ocb_m, double sisa_oc1_m, double sisa_oc2_m,
                 double elapsed_since_top_s) {
    if (elapsed_since_top_s <= 93'600.0) {
        return sisa_ocb_m + sisa_oc1_m * elapsed_since_top_s;
    }
    return sisa_ocb_m + sisa_oc1_m * elapsed_since_top_s +
           0.5 * sisa_oc2_m * (elapsed_since_top_s - 93'600.0) *
               (elapsed_since_top_s - 93'600.0);
}

double combined_sisa_m(double sisa_oe_m, double sisa_oc_m, int sat_type) {
    constexpr double deg_to_rad = 3.14159265358979323846 / 180.0;
    if (sat_type == 3) {
        return std::hypot(sisa_oe_m * std::sin(13.2 * deg_to_rad), sisa_oc_m);
    }
    if (sat_type == 2) {
        return std::hypot(sisa_oe_m * std::sin(8.5 * deg_to_rad), sisa_oc_m);
    }
    throw std::runtime_error("combined SISA conversion is defined for MEO/IGSO only");
}

double dt_since_top_s(std::int64_t ephemeris_week, double top_sow, std::int64_t target_bdt_seconds) {
    const double top_bdt_seconds = static_cast<double>(ephemeris_week) * 604800.0 + top_sow;
    double dt = static_cast<double>(target_bdt_seconds) - top_bdt_seconds;
    if (dt > 302400.0) dt -= 604800.0;
    if (dt < -302400.0) dt += 604800.0;
    return std::max(0.0, dt);
}

OcEnvelope sisa_oc_envelope(double sisai_ocb, double sisai_oc1, double sisai_oc2,
                            double dt_since_top_seconds, int constant_n) {
    OcEnvelope envelope;
    envelope.dt_since_top_s = std::max(0.0, dt_since_top_seconds);
    try {
        envelope.sisa_ocb_m = sisa_index_upper_bound_m(sisai_ocb);
    } catch (const std::exception&) {
        return envelope;
    }
    envelope.available = true;
    if (sisai_oc1 >= 0.0) {
        envelope.sisa_oc1_m = sisa_oc1_m(sisai_oc1, constant_n);
        envelope.oc1_available = true;
    }
    if (sisai_oc2 >= 0.0) {
        envelope.sisa_oc2_m = sisa_oc2_m(sisai_oc2);
        envelope.oc2_available = true;
    }
    envelope.sisa_oc_m =
        sisa_oc_m(envelope.sisa_ocb_m, envelope.sisa_oc1_m, envelope.sisa_oc2_m, envelope.dt_since_top_s);
    return envelope;
}

std::vector<OrbitDiffRow> load_orbit_diff_rows(const std::filesystem::path& orbit_diff_csv) {
    std::ifstream input(orbit_diff_csv, std::ios::binary);
    if (!input) throw std::runtime_error("cannot open orbit diff CSV: " + orbit_diff_csv.string());

    std::string line;
    if (!std::getline(input, line)) throw std::runtime_error("orbit diff CSV is empty: " + orbit_diff_csv.string());
    if (!line.empty() && line.back() == '\r') line.pop_back();
    const auto header = split_csv_line(line);
    const std::size_t epoch_col = required_column(header, "epoch_utc");
    const std::size_t week_col = required_column(header, "bdt_week");
    const std::size_t sow_col = required_column(header, "bdt_sow");
    const auto prn_col = optional_column(header, "prn");
    const std::size_t radial_col = required_column(header, "radial_m");
    const std::size_t along_col = required_column(header, "along_track_m");
    const std::size_t cross_col = required_column(header, "cross_track_m");
    const std::size_t accuracy_col = required_column(header, "sisa_oe_m");
    const std::size_t threshold_col = required_column(header, "sisai_oe_threshold_m");
    const auto sisai_index_col = optional_column(header, "sisai_oe");
    const auto sisai_ocb_col = optional_column(header, "sisai_ocb");
    const auto sisai_oc1_col = optional_column(header, "sisai_oc1");
    const auto sisai_oc2_col = optional_column(header, "sisai_oc2");
    const std::size_t valid_col = required_column(header, "valid");
    const auto note_col = optional_column(header, "error_note");
    const auto dt_col = optional_column(header, "dt_since_top_s");
    const auto sisa_oc_col = optional_column(header, "sisa_oc_m");
    const auto sisa_col = optional_column(header, "sisa_m");
    const auto oc_terms_col = optional_column(header, "sisai_oc_terms");
    const auto sismai_col = optional_column(header, "sismai");
    const auto health_col = optional_column(header, "health");
    const auto integrity_col = optional_column(header, "integrity_flags");
    const auto dif_col = optional_column(header, "dif");
    const auto sif_col = optional_column(header, "sif");
    const auto aif_col = optional_column(header, "aif");
    const std::size_t column_count =
        std::max({epoch_col, week_col, sow_col, radial_col, along_col, cross_col, accuracy_col,
                  threshold_col, valid_col});

    std::vector<OrbitDiffRow> rows;
    std::size_t line_number = 1;
    while (std::getline(input, line)) {
        ++line_number;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        const auto fields = split_csv_line(line);
        if (fields.size() <= column_count) {
            throw std::runtime_error("orbit diff CSV line " + std::to_string(line_number) + " has too few fields: " +
                                     orbit_diff_csv.string());
        }
        OrbitDiffRow row;
        row.epoch_utc = fields[epoch_col];
        row.prn = cell_at(fields, prn_col);
        row.bdt_week = static_cast<std::int64_t>(std::llround(parse_double(fields[week_col], "bdt_week")));
        row.bdt_sow = parse_double(fields[sow_col], "bdt_sow");
        row.bdt_seconds = bdt_seconds_from_week_sow(static_cast<double>(row.bdt_week), row.bdt_sow);
        row.error_note = cell_at(fields, note_col);
        row.valid = fields[valid_col] == "true";
        row.sisai_oc_terms = cell_at(fields, oc_terms_col);
        const std::string dt_text = cell_at(fields, dt_col);
        if (!dt_text.empty()) {
            row.dt_since_top_s = parse_double(dt_text, "dt_since_top_s");
            row.has_dt_since_top = true;
        }
        const std::string sisa_oc_text = cell_at(fields, sisa_oc_col);
        if (!sisa_oc_text.empty()) {
            row.sisa_oc_m = parse_double(sisa_oc_text, "sisa_oc_m");
            row.has_sisa_oc = row.sisa_oc_m > 0.0;
        }
        const std::string sisa_text = cell_at(fields, sisa_col);
        if (!sisa_text.empty()) {
            row.sisa_m = parse_double(sisa_text, "sisa_m");
            row.has_sisa = row.sisa_m > 0.0;
        }
        const std::string sismai_text = cell_at(fields, sismai_col);
        if (!sismai_text.empty()) {
            row.sismai = parse_double(sismai_text, "sismai");
            row.has_sismai = true;
        }
        const std::string health_text = cell_at(fields, health_col);
        if (!health_text.empty()) {
            row.health = static_cast<int>(std::llround(parse_double(health_text, "health")));
            row.has_integrity = true;
        }
        const std::string integrity_text = cell_at(fields, integrity_col);
        if (!integrity_text.empty()) {
            row.integrity_flags =
                static_cast<int>(std::llround(parse_double(integrity_text, "integrity_flags")));
            row.has_integrity = true;
        }
        const std::string dif_text = cell_at(fields, dif_col);
        if (!dif_text.empty()) row.dif = static_cast<int>(std::llround(parse_double(dif_text, "dif")));
        const std::string sif_text = cell_at(fields, sif_col);
        if (!sif_text.empty()) row.sif = static_cast<int>(std::llround(parse_double(sif_text, "sif")));
        const std::string aif_text = cell_at(fields, aif_col);
        if (!aif_text.empty()) row.aif = static_cast<int>(std::llround(parse_double(aif_text, "aif")));
        const std::string sisai_text = cell_at(fields, sisai_index_col);
        if (!sisai_text.empty()) {
            row.sisai_oe = parse_double(sisai_text, "sisai_oe");
            row.has_sisai_oe = true;
        }
        const std::string ocb_text = cell_at(fields, sisai_ocb_col);
        if (!ocb_text.empty()) {
            row.sisai_ocb = parse_double(ocb_text, "sisai_ocb");
            row.has_sisai_ocb = true;
        }
        const std::string oc1_text = cell_at(fields, sisai_oc1_col);
        if (!oc1_text.empty()) {
            row.sisai_oc1 = parse_double(oc1_text, "sisai_oc1");
            row.has_sisai_oc1 = true;
        }
        const std::string oc2_text = cell_at(fields, sisai_oc2_col);
        if (!oc2_text.empty()) {
            row.sisai_oc2 = parse_double(oc2_text, "sisai_oc2");
            row.has_sisai_oc2 = true;
        }
        if (!fields[accuracy_col].empty() && !fields[threshold_col].empty()) {
            row.sisa_oe_m = parse_double(fields[accuracy_col], "sisa_oe_m");
            row.threshold_m = parse_double(fields[threshold_col], "sisai_oe_threshold_m");
            row.has_threshold = true;
        }
        if (!row.valid) {
            rows.push_back(row);
            continue;
        }
        row.radial_m = parse_double(fields[radial_col], "radial_m");
        row.along_track_m = parse_double(fields[along_col], "along_track_m");
        row.cross_track_m = parse_double(fields[cross_col], "cross_track_m");
        row.orbit_plane_error_m = orbit_plane_error_m(row.along_track_m, row.cross_track_m);
        row.exceeds_threshold = row.has_threshold && row.orbit_plane_error_m > row.threshold_m;
        rows.push_back(row);
    }
    return rows;
}

std::vector<OrbitSisaiSample> load_orbit_sisai_samples(const std::filesystem::path& orbit_diff_csv) {
    const auto rows = load_orbit_diff_rows(orbit_diff_csv);
    std::vector<OrbitSisaiSample> samples;
    samples.reserve(rows.size());
    for (const auto& row : rows) {
        if (!row.valid || !row.has_threshold) continue;
        OrbitSisaiSample sample;
        sample.bdt_seconds = row.bdt_seconds;
        sample.radial_m = row.radial_m;
        sample.along_track_m = row.along_track_m;
        sample.cross_track_m = row.cross_track_m;
        sample.orbit_plane_error_m = row.orbit_plane_error_m;
        sample.sisa_oe_m = row.sisa_oe_m;
        sample.threshold_m = row.threshold_m;
        sample.exceeds_threshold = row.exceeds_threshold;
        samples.push_back(sample);
    }
    std::sort(samples.begin(), samples.end(), [](const OrbitSisaiSample& left, const OrbitSisaiSample& right) {
        return left.bdt_seconds < right.bdt_seconds;
    });
    if (samples.empty()) {
        throw std::runtime_error("orbit diff CSV contains no valid rows with decoded SISAoe: " +
                                 orbit_diff_csv.string());
    }
    return samples;
}

std::vector<FaultWindow> detect_fault_windows(const std::vector<OrbitSisaiSample>& samples) {
    std::vector<double> gaps;
    for (std::size_t i = 1; i < samples.size(); ++i) {
        const auto gap = samples[i].bdt_seconds - samples[i - 1].bdt_seconds;
        if (gap > 0) gaps.push_back(static_cast<double>(gap));
    }
    double merge_gap_s = 1.0;
    if (!gaps.empty()) {
        std::sort(gaps.begin(), gaps.end());
        merge_gap_s = std::max(1.0, gaps[gaps.size() / 2] * 1.5);
    }

    std::vector<FaultWindow> windows;
    FaultWindow current;
    double sisai_sum = 0.0;
    bool active = false;
    auto finish = [&]() {
        if (!active) return;
        current.id = windows.size() + 1;
        current.mean_orbit_plane_error_m = sisai_sum / static_cast<double>(current.fault_epoch_count);
        windows.push_back(current);
        current = FaultWindow{};
        sisai_sum = 0.0;
        active = false;
    };

    for (const auto& sample : samples) {
        const bool exceeded = sample.exceeds_threshold;
        if (!exceeded) {
            finish();
            continue;
        }
        if (active && static_cast<double>(sample.bdt_seconds - current.end_bdt_seconds) > merge_gap_s) {
            finish();
        }
        if (!active) {
            current.start_bdt_seconds = sample.bdt_seconds;
            current.peak_bdt_seconds = sample.bdt_seconds;
        current.max_orbit_plane_error_m = sample.orbit_plane_error_m;
            active = true;
        }
        current.end_bdt_seconds = sample.bdt_seconds;
        ++current.fault_epoch_count;
        sisai_sum += sample.orbit_plane_error_m;
        if (sample.orbit_plane_error_m > current.max_orbit_plane_error_m) {
            current.max_orbit_plane_error_m = sample.orbit_plane_error_m;
            current.peak_bdt_seconds = sample.bdt_seconds;
        }
    }
    finish();
    return windows;
}

}  // namespace sis_eval::anomaly
