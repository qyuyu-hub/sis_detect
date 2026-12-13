#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace sis_eval::anomaly {

struct OrbitSisaiSample {
    std::int64_t bdt_seconds = 0;
    double radial_m = 0.0;
    double along_track_m = 0.0;
    double cross_track_m = 0.0;
    double orbit_plane_error_m = 0.0;
    double sisa_oe_m = 0.0;
    double threshold_m = 0.0;
    bool exceeds_threshold = false;
};

struct OrbitDiffRow {
    std::int64_t bdt_seconds = 0;
    std::int64_t bdt_week = 0;
    double bdt_sow = 0.0;
    std::string epoch_utc;
    std::string prn;
    bool valid = false;
    std::string error_note;
    double radial_m = 0.0;
    double along_track_m = 0.0;
    double cross_track_m = 0.0;
    double orbit_plane_error_m = 0.0;
    double sisai_oe = 0.0;
    bool has_sisai_oe = false;
    double sisai_ocb = 0.0;
    bool has_sisai_ocb = false;
    double sisai_oc1 = 0.0;
    bool has_sisai_oc1 = false;
    double sisai_oc2 = 0.0;
    bool has_sisai_oc2 = false;
    double sisa_oe_m = 0.0;
    double threshold_m = 0.0;
    bool has_threshold = false;
    bool exceeds_threshold = false;
    double dt_since_top_s = 0.0;
    bool has_dt_since_top = false;
    double sisa_oc_m = 0.0;
    bool has_sisa_oc = false;
    double sisa_m = 0.0;
    bool has_sisa = false;
    std::string sisai_oc_terms;
    double sismai = 0.0;
    bool has_sismai = false;
    int health = 0;
    int integrity_flags = 0;
    bool has_integrity = false;
    int dif = 0;
    int sif = 0;
    int aif = 0;
};

struct FaultWindow {
    std::size_t id = 0;
    std::int64_t start_bdt_seconds = 0;
    std::int64_t end_bdt_seconds = 0;
    std::size_t fault_epoch_count = 0;
    double max_orbit_plane_error_m = 0.0;
    double mean_orbit_plane_error_m = 0.0;
    std::int64_t peak_bdt_seconds = 0;
};

struct OcEnvelope {
    bool available = false;
    double dt_since_top_s = 0.0;
    double sisa_ocb_m = 0.0;
    double sisa_oc1_m = 0.0;
    double sisa_oc2_m = 0.0;
    double sisa_oc_m = 0.0;
    bool oc1_available = false;
    bool oc2_available = false;
};

[[nodiscard]] double orbit_plane_error_m(double along_track_m, double cross_track_m);
[[nodiscard]] double sisa_index_upper_bound_m(double sisai_index);
[[nodiscard]] double sisa_oc1_m(double sisai_oc1_index, int constant_n = 14);
[[nodiscard]] double sisa_oc2_m(double sisai_oc2_index);
[[nodiscard]] double sisa_oc_m(double sisa_ocb_m, double sisa_oc1_m, double sisa_oc2_m,
                              double elapsed_since_top_s);
[[nodiscard]] double combined_sisa_m(double sisa_oe_m, double sisa_oc_m, int sat_type);

// dt = t - t_op, wrapped to the nearest week and clamped at zero; t_op is the CNAV
// propagation reference time (RINEX 'top', seconds of the satellite week).
[[nodiscard]] double dt_since_top_s(std::int64_t ephemeris_week, double top_sow,
                                   std::int64_t target_bdt_seconds);

// Converts SISAIocb/SISAIoc1/SISAIoc2 into the time-dependent SISAoc envelope.
// Negative SISAIoc1/SISAIoc2 values are the RINEX "unavailable" marker (-1) and are treated
// as a zero contribution with oc1_available/oc2_available = false.
[[nodiscard]] OcEnvelope sisa_oc_envelope(double sisai_ocb, double sisai_oc1, double sisai_oc2,
                                          double dt_since_top_seconds, int constant_n = 14);

[[nodiscard]] std::vector<OrbitDiffRow> load_orbit_diff_rows(
    const std::filesystem::path& orbit_diff_csv);

[[nodiscard]] std::vector<OrbitSisaiSample> load_orbit_sisai_samples(
    const std::filesystem::path& orbit_diff_csv);

[[nodiscard]] std::vector<FaultWindow> detect_fault_windows(
    const std::vector<OrbitSisaiSample>& samples);

}  // namespace sis_eval::anomaly
