#pragma once

#include "sis_eval/config.hpp"
#include "sis_eval/coordinates.hpp"
#include "sis_eval/rinex_nav.hpp"
#include "sis_eval/rinex_obs.hpp"
#include "sis_eval/time.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace sis_eval::spp {

struct SppOptions {
    double min_elevation_deg = 7.0;
    int min_satellites = 5;
    int max_iterations = 12;
    double convergence_threshold_m = 0.001;
};

struct SppMeasurement {
    std::string prn;
    std::string code;
    coordinates::Vec3 satellite_position_m;
    double satellite_clock_bias_s = 0.0;
    double pseudorange_m = 0.0;
    bool ionosphere_free = false;
    double receive_bdt_seconds = 0.0;
    std::function<bool(double, coordinates::Vec3&, double&)> state_at_transmit_time;
};

struct SppResidual {
    std::string prn;
    std::string code;
    double pseudorange_m = 0.0;
    double satellite_clock_bias_s = 0.0;
    double elevation_deg = 0.0;
    double troposphere_m = 0.0;
    double residual_m = 0.0;
    double leverage = 0.0;
    double studentized_residual = 0.0;
    bool ionosphere_free = false;
};

struct SppSolution {
    bool valid = false;
    std::string error;
    coordinates::Vec3 receiver_ecef_m;
    coordinates::Geodetic receiver_geodetic;
    double receiver_clock_bias_m = 0.0;
    int iterations = 0;
    std::size_t satellite_count = 0;
    double residual_rms_m = 0.0;
    double unit_weight_sigma_m = 0.0;
    int degrees_of_freedom = 0;
    double gdop = 0.0;
    double pdop = 0.0;
    double hdop = 0.0;
    double vdop = 0.0;
    std::vector<SppResidual> residuals;
};

[[nodiscard]] double student_t_quantile(double probability, int degrees_of_freedom);

struct SppModeResult {
    std::string mode;
    std::string excluded_prn;
    SppSolution solution;
};

struct StationSppEpoch {
    std::string station_id;
    time::CivilDateTime epoch_utc;
    std::int64_t bdt_seconds = 0;
    coordinates::Vec3 station_reference_ecef_m;
    coordinates::Geodetic station_reference_geodetic;
    std::vector<SppModeResult> modes;
};

struct StationSppSeries {
    std::string station_id;
    coordinates::Vec3 station_reference_ecef_m;
    coordinates::Geodetic station_reference_geodetic;
    std::vector<StationSppEpoch> epochs;
    std::size_t valid_solution_count = 0;
    std::size_t failed_solution_count = 0;
};

[[nodiscard]] SppSolution solve_spp(const std::vector<SppMeasurement>& measurements,
                                    const coordinates::Vec3& initial_receiver_ecef_m,
                                    const SppOptions& options);

[[nodiscard]] StationSppSeries compute_station_spp(
    const observation::RinexObservationData& observations,
    const std::vector<ephemeris::BdsEphemeris>& cnav1_ephemerides,
    const std::vector<ephemeris::BdsEphemeris>& cnav2_ephemerides,
    const std::string& station_id,
    const coordinates::Vec3& station_reference_ecef_m,
    const time::TimeConverter& converter,
    const config::SppConfig& spp_config,
    const config::StationConfig& station_config,
    int max_broadcast_age_sec,
    const std::vector<std::string>& excluded_prns = {});

}  // namespace sis_eval::spp
