#include "sis_eval/spp.hpp"

#include "sis_eval/bds_orbit.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <iomanip>
#include <limits>
#include <map>
#include <optional>
#include <sstream>
#include <stdexcept>

namespace sis_eval::spp {
namespace {

constexpr double kPi = 3.141592653589793238462643383279502884;
constexpr double kDegToRad = kPi / 180.0;
constexpr double kSpeedOfLight = 299792458.0;
constexpr double kOmegaEarth = 7.2921150e-5;
constexpr double kEarthA = 6378137.0;
constexpr double kEarthE2 = 6.69437999014e-3;
constexpr double kB1FrequencyHz = 1575.42e6;
constexpr double kB2aFrequencyHz = 1176.45e6;

using Vector4 = std::array<double, 4>;
using Matrix4 = std::array<std::array<double, 4>, 4>;
using Matrix8 = std::array<std::array<double, 8>, 8>;

bool invert_4x4(const Matrix4& input, Matrix4& inverse) {
    Matrix8 augmented{};
    for (std::size_t row = 0; row < 4; ++row) {
        for (std::size_t column = 0; column < 4; ++column) {
            augmented[row][column] = input[row][column];
        }
        augmented[row][row + 4] = 1.0;
    }
    for (std::size_t pivot = 0; pivot < 4; ++pivot) {
        std::size_t best = pivot;
        for (std::size_t row = pivot + 1; row < 4; ++row) {
            if (std::abs(augmented[row][pivot]) > std::abs(augmented[best][pivot])) best = row;
        }
        if (std::abs(augmented[best][pivot]) < 1e-14) return false;
        if (best != pivot) std::swap(augmented[best], augmented[pivot]);
        const double divisor = augmented[pivot][pivot];
        for (double& value : augmented[pivot]) value /= divisor;
        for (std::size_t row = 0; row < 4; ++row) {
            if (row == pivot) continue;
            const double factor = augmented[row][pivot];
            for (std::size_t column = 0; column < 8; ++column) {
                augmented[row][column] -= factor * augmented[pivot][column];
            }
        }
    }
    for (std::size_t row = 0; row < 4; ++row) {
        for (std::size_t column = 0; column < 4; ++column) {
            inverse[row][column] = augmented[row][column + 4];
        }
    }
    return true;
}

std::string code_band(const std::string& code) {
    if (code == "C1C" || code == "C1D" || code == "C1P" || code == "C1X") return "B1C";
    if (code == "C5D" || code == "C5P" || code == "C5Q" || code == "C5I" ||
        code == "C5X") {
        return "B2a";
    }
    return {};
}

double satellite_tgd(const ephemeris::BdsEphemeris& ephemeris, const std::string& code) {
    const std::string band = code_band(code);
    if (band == "B1C") return ephemeris.tgd_b1cp;
    if (band == "B2a") return ephemeris.tgd_b2ap;
    return 0.0;
}

const ephemeris::BdsEphemeris* best_ephemeris(
    const std::vector<ephemeris::BdsEphemeris>& records,
    const std::string& prn,
    std::int64_t target_bdt_seconds,
    int max_age_sec) {
    const ephemeris::BdsEphemeris* best = nullptr;
    std::int64_t best_delta = std::numeric_limits<std::int64_t>::max();
    for (const auto& ephemeris : records) {
        if (ephemeris.prn != prn || ephemeris.health != 0) continue;
        const std::int64_t delta = std::abs(target_bdt_seconds - ephemeris::bdt_seconds(ephemeris));
        if (delta > max_age_sec || delta >= best_delta) continue;
        best = &ephemeris;
        best_delta = delta;
    }
    return best;
}

struct CodeCandidate {
    std::string code;
    double pseudorange_m = 0.0;
    coordinates::Vec3 position_m;
    double clock_bias_s = 0.0;
    const ephemeris::BdsEphemeris* ephemeris = nullptr;
    double tgd_s = 0.0;
};

std::optional<CodeCandidate> candidate_for_code(
    const observation::RinexObservationData& observations,
    const observation::SatelliteObservation& satellite,
    const std::string& code,
    const ephemeris::BdsEphemeris* ephemeris_record,
    std::int64_t bdt_seconds) {
    const auto* value = observation::find_observation(observations, satellite, code);
    if (value == nullptr || ephemeris_record == nullptr || value->value <= 0.0) return std::nullopt;
    const auto orbit = ephemeris::broadcast_orbit_state(*ephemeris_record, bdt_seconds);
    const auto clock = ephemeris::broadcast_clock_state(*ephemeris_record, bdt_seconds);
    if (!orbit.valid || !clock.valid) return std::nullopt;
    return CodeCandidate{
        code,
        value->value,
        orbit.position_m,
        clock.clock_bias_s - satellite_tgd(*ephemeris_record, code),
        ephemeris_record,
        satellite_tgd(*ephemeris_record, code),
    };
}

double troposphere_delay_m(const coordinates::Geodetic& receiver, double elevation_deg) {
    const double height_km = std::max(0.0, receiver.height_m / 1000.0);
    const double latitude = receiver.latitude_deg * kDegToRad;
    const double pressure_hpa =
        1013.25 * std::pow(std::max(0.0, 1.0 - 0.0225577 * height_km), 5.2559);
    const double zenith_hydrostatic =
        0.0022768 * pressure_hpa /
        (1.0 - 0.00266 * std::cos(2.0 * latitude) - 0.00028 * height_km);
    const double sin_elevation = std::max(0.1, std::sin(elevation_deg * kDegToRad));
    const double mapping = 1.001 / std::sqrt(0.002001 + sin_elevation * sin_elevation);
    return zenith_hydrostatic * mapping;
}

coordinates::Vec3 rotate_for_earth_rotation(const coordinates::Vec3& satellite,
                                            double angle_rad) {
    const double cosine = std::cos(angle_rad);
    const double sine = std::sin(angle_rad);
    return coordinates::Vec3{
        cosine * satellite.x + sine * satellite.y,
        -sine * satellite.x + cosine * satellite.y,
        satellite.z,
    };
}

struct PreparedMeasurement {
    const SppMeasurement* measurement = nullptr;
    coordinates::Vec3 satellite_position_m;
    double satellite_clock_bias_s = 0.0;
    coordinates::AzimuthElevation geometry;
    double troposphere_m = 0.0;
};

bool prepare_measurement(const SppMeasurement& measurement,
                         const coordinates::Vec3& receiver,
                         const coordinates::Geodetic& receiver_geodetic,
                         PreparedMeasurement& prepared) {
    coordinates::Vec3 satellite = measurement.satellite_position_m;
    double satellite_clock = measurement.satellite_clock_bias_s;
    if (measurement.state_at_transmit_time) {
        coordinates::Vec3 initial_satellite;
        double initial_clock = 0.0;
        double transmit_time =
            measurement.receive_bdt_seconds - measurement.pseudorange_m / kSpeedOfLight;
        if (!measurement.state_at_transmit_time(
                transmit_time, initial_satellite, initial_clock)) {
            return false;
        }
        transmit_time -= initial_clock;
        if (!measurement.state_at_transmit_time(
                transmit_time, satellite, satellite_clock)) {
            return false;
        }
    }

    const double preliminary_range = (satellite - receiver).norm();
    if (!(preliminary_range > 1.0) || !std::isfinite(preliminary_range)) return false;
    satellite = rotate_for_earth_rotation(
        satellite, kOmegaEarth * preliminary_range / kSpeedOfLight);
    const coordinates::Vec3 delta = satellite - receiver;
    const double range = delta.norm();
    if (!(range > 1.0) || !std::isfinite(range)) return false;
    prepared.measurement = &measurement;
    prepared.satellite_position_m = satellite;
    prepared.satellite_clock_bias_s = satellite_clock;
    prepared.geometry =
        coordinates::azimuth_elevation(satellite, receiver, receiver_geodetic);
    prepared.troposphere_m =
        troposphere_delay_m(receiver_geodetic, prepared.geometry.elevation_deg);
    return true;
}

bool contains(const std::vector<std::string>& values, const std::string& value) {
    return std::find(values.begin(), values.end(), value) != values.end();
}

double beta_continued_fraction(double a, double b, double x) {
    constexpr int max_iterations = 200;
    constexpr double epsilon = 3.0e-14;
    constexpr double minimum = 1.0e-300;
    const double qab = a + b;
    const double qap = a + 1.0;
    const double qam = a - 1.0;
    double c = 1.0;
    double d = 1.0 - qab * x / qap;
    if (std::abs(d) < minimum) d = minimum;
    d = 1.0 / d;
    double h = d;
    for (int m = 1; m <= max_iterations; ++m) {
        const int m2 = 2 * m;
        double aa = m * (b - m) * x / ((qam + m2) * (a + m2));
        d = 1.0 + aa * d;
        if (std::abs(d) < minimum) d = minimum;
        c = 1.0 + aa / c;
        if (std::abs(c) < minimum) c = minimum;
        d = 1.0 / d;
        h *= d * c;

        aa = -(a + m) * (qab + m) * x / ((a + m2) * (qap + m2));
        d = 1.0 + aa * d;
        if (std::abs(d) < minimum) d = minimum;
        c = 1.0 + aa / c;
        if (std::abs(c) < minimum) c = minimum;
        d = 1.0 / d;
        const double delta = d * c;
        h *= delta;
        if (std::abs(delta - 1.0) < epsilon) break;
    }
    return h;
}

double regularized_incomplete_beta(double a, double b, double x) {
    if (x <= 0.0) return 0.0;
    if (x >= 1.0) return 1.0;
    const double factor =
        std::exp(std::lgamma(a + b) - std::lgamma(a) - std::lgamma(b) +
                 a * std::log(x) + b * std::log1p(-x));
    if (x < (a + 1.0) / (a + b + 2.0)) {
        return factor * beta_continued_fraction(a, b, x) / a;
    }
    return 1.0 - factor * beta_continued_fraction(b, a, 1.0 - x) / b;
}

double student_t_cdf(double value, int degrees_of_freedom) {
    const double nu = static_cast<double>(degrees_of_freedom);
    const double x = nu / (nu + value * value);
    const double tail = 0.5 * regularized_incomplete_beta(0.5 * nu, 0.5, x);
    return value >= 0.0 ? 1.0 - tail : tail;
}

}  // namespace

double student_t_quantile(double probability, int degrees_of_freedom) {
    if (probability <= 0.5 || probability >= 1.0 || degrees_of_freedom < 1) {
        throw std::runtime_error("student_t_quantile requires p in (0.5,1) and positive dof");
    }
    double lower = 0.0;
    double upper = 100.0;
    for (int iteration = 0; iteration < 100; ++iteration) {
        const double middle = 0.5 * (lower + upper);
        if (student_t_cdf(middle, degrees_of_freedom) < probability) {
            lower = middle;
        } else {
            upper = middle;
        }
    }
    return 0.5 * (lower + upper);
}

SppSolution solve_spp(const std::vector<SppMeasurement>& measurements,
                      const coordinates::Vec3& initial_receiver_ecef_m,
                      const SppOptions& options) {
    SppSolution result;
    result.receiver_ecef_m = initial_receiver_ecef_m;
    result.receiver_geodetic = coordinates::ecef_to_geodetic(initial_receiver_ecef_m);
    if (measurements.size() < static_cast<std::size_t>(options.min_satellites)) {
        result.error = "insufficient satellites for SPP";
        return result;
    }

    std::vector<SppMeasurement> used;
    used.reserve(measurements.size());
    for (const auto& measurement : measurements) {
        const auto geometry =
            coordinates::azimuth_elevation(measurement.satellite_position_m,
                                           initial_receiver_ecef_m,
                                           result.receiver_geodetic);
        if (geometry.elevation_deg < options.min_elevation_deg) continue;
        used.push_back(measurement);
    }
    if (used.size() < static_cast<std::size_t>(options.min_satellites)) {
        result.error = "insufficient satellites above the SPP elevation mask";
        return result;
    }

    Matrix4 final_covariance{};
    double receiver_clock_m = 0.0;
    bool converged = false;
    for (int iteration = 0; iteration < options.max_iterations; ++iteration) {
        Matrix4 normal{};
        Vector4 right{};
        std::size_t prepared_count = 0;
        for (const auto& measurement : used) {
            PreparedMeasurement prepared;
            if (!prepare_measurement(measurement, result.receiver_ecef_m,
                                     result.receiver_geodetic, prepared)) {
                continue;
            }
            const coordinates::Vec3 delta =
                prepared.satellite_position_m - result.receiver_ecef_m;
            const double range = delta.norm();
            if (!(range > 1.0) || !std::isfinite(range)) continue;
            ++prepared_count;
            const double predicted =
                range - kSpeedOfLight * prepared.satellite_clock_bias_s +
                prepared.troposphere_m + receiver_clock_m;
            const double residual = measurement.pseudorange_m - predicted;
            const Vector4 row{-delta.x / range, -delta.y / range,
                              -delta.z / range, 1.0};
            for (std::size_t i = 0; i < 4; ++i) {
                right[i] += row[i] * residual;
                for (std::size_t j = 0; j < 4; ++j) normal[i][j] += row[i] * row[j];
            }
        }
        if (prepared_count < static_cast<std::size_t>(options.min_satellites)) {
            result.error = "insufficient satellites with valid transmit-time states";
            return result;
        }
        if (!invert_4x4(normal, final_covariance)) {
            result.error = "SPP normal matrix is singular";
            return result;
        }
        Vector4 correction{};
        for (std::size_t i = 0; i < 4; ++i) {
            for (std::size_t j = 0; j < 4; ++j) correction[i] += final_covariance[i][j] * right[j];
        }
        const coordinates::Vec3 position_correction{
            correction[0], correction[1], correction[2]};
        result.receiver_ecef_m = result.receiver_ecef_m + position_correction;
        receiver_clock_m += correction[3];
        result.receiver_geodetic = coordinates::ecef_to_geodetic(result.receiver_ecef_m);
        result.iterations = iteration + 1;
        if (position_correction.norm() < options.convergence_threshold_m) {
            converged = true;
            break;
        }
    }
    if (!converged) {
        result.error = "SPP did not converge";
    }

    result.receiver_clock_bias_m = receiver_clock_m;
    result.residuals.reserve(used.size());
    std::vector<Vector4> final_rows;
    final_rows.reserve(used.size());
    Matrix4 final_normal{};
    double squared_sum = 0.0;
    for (const auto& measurement : used) {
        PreparedMeasurement prepared;
        if (!prepare_measurement(measurement, result.receiver_ecef_m,
                                 result.receiver_geodetic, prepared)) {
            continue;
        }
        const double range =
            (prepared.satellite_position_m - result.receiver_ecef_m).norm();
        const double predicted =
            range - kSpeedOfLight * prepared.satellite_clock_bias_s +
            prepared.troposphere_m + receiver_clock_m;
        const double residual = measurement.pseudorange_m - predicted;
        const coordinates::Vec3 delta =
            prepared.satellite_position_m - result.receiver_ecef_m;
        const Vector4 row{-delta.x / range, -delta.y / range,
                          -delta.z / range, 1.0};
        final_rows.push_back(row);
        for (std::size_t i = 0; i < 4; ++i) {
            for (std::size_t j = 0; j < 4; ++j) {
                final_normal[i][j] += row[i] * row[j];
            }
        }
        squared_sum += residual * residual;
        result.residuals.push_back(SppResidual{
            measurement.prn,
            measurement.code,
            measurement.pseudorange_m,
            prepared.satellite_clock_bias_s,
            prepared.geometry.elevation_deg,
            prepared.troposphere_m,
            residual,
            0.0,
            0.0,
            measurement.ionosphere_free,
        });
    }
    result.satellite_count = result.residuals.size();
    result.residual_rms_m =
        std::sqrt(squared_sum /
                  static_cast<double>(std::max<std::size_t>(1, result.residuals.size())));
    result.degrees_of_freedom =
        static_cast<int>(result.residuals.size()) - 4;
    if (result.degrees_of_freedom > 0) {
        result.unit_weight_sigma_m =
            std::sqrt(squared_sum / static_cast<double>(result.degrees_of_freedom));
    }
    if (!invert_4x4(final_normal, final_covariance)) {
        result.error = "final SPP normal matrix is singular";
        return result;
    }
    if (result.unit_weight_sigma_m > 0.0) {
        for (std::size_t index = 0; index < final_rows.size(); ++index) {
            double leverage = 0.0;
            for (std::size_t i = 0; i < 4; ++i) {
                for (std::size_t j = 0; j < 4; ++j) {
                    leverage += final_rows[index][i] * final_covariance[i][j] *
                                final_rows[index][j];
                }
            }
            leverage = std::clamp(leverage, 0.0, 1.0);
            const double redundancy = std::max(1.0e-12, 1.0 - leverage);
            result.residuals[index].leverage = leverage;
            result.residuals[index].studentized_residual =
                result.residuals[index].residual_m /
                (result.unit_weight_sigma_m * std::sqrt(redundancy));
        }
    }
    result.gdop = std::sqrt(std::max(0.0, final_covariance[0][0] + final_covariance[1][1] +
                                            final_covariance[2][2] + final_covariance[3][3]));
    result.pdop = std::sqrt(std::max(
        0.0, final_covariance[0][0] + final_covariance[1][1] + final_covariance[2][2]));

    const double lat = result.receiver_geodetic.latitude_deg * kDegToRad;
    const double lon = result.receiver_geodetic.longitude_deg * kDegToRad;
    const coordinates::Vec3 east{-std::sin(lon), std::cos(lon), 0.0};
    const coordinates::Vec3 north{-std::sin(lat) * std::cos(lon),
                                  -std::sin(lat) * std::sin(lon), std::cos(lat)};
    const coordinates::Vec3 up{std::cos(lat) * std::cos(lon),
                               std::cos(lat) * std::sin(lon), std::sin(lat)};
    auto position_variance = [&](const coordinates::Vec3& axis) {
        double value = 0.0;
        const std::array<double, 3> components{axis.x, axis.y, axis.z};
        for (std::size_t i = 0; i < 3; ++i) {
            for (std::size_t j = 0; j < 3; ++j) {
                value += components[i] * final_covariance[i][j] * components[j];
            }
        }
        return value;
    };
    result.hdop = std::sqrt(std::max(0.0, position_variance(east) + position_variance(north)));
    result.vdop = std::sqrt(std::max(0.0, position_variance(up)));
    if (result.error.empty()) {
        result.valid = std::isfinite(result.receiver_ecef_m.norm());
        if (!result.valid) result.error = "SPP produced a non-finite receiver position";
    }
    return result;
}

StationSppSeries compute_station_spp(
    const observation::RinexObservationData& observations,
    const std::vector<ephemeris::BdsEphemeris>& cnav1_ephemerides,
    const std::vector<ephemeris::BdsEphemeris>& cnav2_ephemerides,
    const std::string& station_id,
    const coordinates::Vec3& station_reference_ecef_m,
    const time::TimeConverter& converter,
    const config::SppConfig& spp_config,
    const config::StationConfig& station_config,
    int max_broadcast_age_sec,
    const std::vector<std::string>& excluded_prns) {
    StationSppSeries series;
    series.station_id = station_id;
    series.station_reference_ecef_m = station_reference_ecef_m;
    series.station_reference_geodetic =
        coordinates::ecef_to_geodetic(station_reference_ecef_m);
    const SppOptions solve_options{
        station_config.min_elevation_deg,
        spp_config.min_satellites,
        spp_config.max_iterations,
        spp_config.convergence_threshold_m,
    };

    constexpr double alpha =
        (kB1FrequencyHz * kB1FrequencyHz) /
        (kB1FrequencyHz * kB1FrequencyHz - kB2aFrequencyHz * kB2aFrequencyHz);
    constexpr double beta = -alpha + 1.0;

    for (const auto& epoch : observations.epochs) {
        if (epoch.flag != 0) continue;
        std::vector<SppMeasurement> all_measurements;
        all_measurements.reserve(epoch.satellites.size());
        for (const auto& satellite : epoch.satellites) {
            if (satellite.prn.size() != 3 || satellite.prn[0] != 'C') {
                continue;
            }
            std::vector<CodeCandidate> candidates;
            for (const std::string& code : spp_config.code_priority) {
                const std::string band = code_band(code);
                if (band.empty()) continue;
                const auto& records = band == "B1C" ? cnav1_ephemerides : cnav2_ephemerides;
                const auto* ephemeris_record =
                    best_ephemeris(records, satellite.prn, epoch.bdt_seconds,
                                   max_broadcast_age_sec);
                auto candidate = candidate_for_code(observations, satellite, code,
                                                    ephemeris_record, epoch.bdt_seconds);
                if (candidate.has_value()) candidates.push_back(std::move(*candidate));
            }
            if (candidates.empty()) continue;

            std::optional<CodeCandidate> b1;
            std::optional<CodeCandidate> b2;
            for (const auto& candidate : candidates) {
                if (code_band(candidate.code) == "B1C" && !b1.has_value()) b1 = candidate;
                if (code_band(candidate.code) == "B2a" && !b2.has_value()) b2 = candidate;
            }
            if (spp_config.use_dual_frequency && b1.has_value() && b2.has_value()) {
                SppMeasurement measurement;
                measurement.prn = satellite.prn;
                measurement.code = "B1C/B2a_IF";
                measurement.satellite_position_m = b1->position_m;
                measurement.satellite_clock_bias_s =
                    alpha * b1->clock_bias_s + beta * b2->clock_bias_s;
                measurement.pseudorange_m =
                    alpha * b1->pseudorange_m + beta * b2->pseudorange_m;
                measurement.ionosphere_free = true;
                measurement.receive_bdt_seconds =
                    static_cast<double>(epoch.bdt_seconds);
                const auto* e1 = b1->ephemeris;
                const auto* e2 = b2->ephemeris;
                const double tgd1 = b1->tgd_s;
                const double tgd2 = b2->tgd_s;
                measurement.state_at_transmit_time =
                    [e1, e2, tgd1, tgd2, alpha, beta](
                        double transmit_time, coordinates::Vec3& position,
                        double& clock_bias) {
                        const auto orbit1 =
                            ephemeris::broadcast_orbit_state_at(*e1, transmit_time);
                        const auto orbit2 =
                            ephemeris::broadcast_orbit_state_at(*e2, transmit_time);
                        const auto clock1 =
                            ephemeris::broadcast_clock_state_at(*e1, transmit_time);
                        const auto clock2 =
                            ephemeris::broadcast_clock_state_at(*e2, transmit_time);
                        if (!orbit1.valid || !orbit2.valid || !clock1.valid || !clock2.valid) {
                            return false;
                        }
                        position = orbit1.position_m;
                        clock_bias =
                            alpha * (clock1.clock_bias_s - tgd1) +
                            beta * (clock2.clock_bias_s - tgd2);
                        return true;
                    };
                all_measurements.push_back(std::move(measurement));
            } else {
                const CodeCandidate& selected = candidates.front();
                SppMeasurement measurement;
                measurement.prn = satellite.prn;
                measurement.code = selected.code;
                measurement.satellite_position_m = selected.position_m;
                measurement.satellite_clock_bias_s = selected.clock_bias_s;
                measurement.pseudorange_m = selected.pseudorange_m;
                measurement.ionosphere_free = false;
                measurement.receive_bdt_seconds =
                    static_cast<double>(epoch.bdt_seconds);
                const auto* e = selected.ephemeris;
                const double tgd = selected.tgd_s;
                measurement.state_at_transmit_time =
                    [e, tgd](double transmit_time, coordinates::Vec3& position,
                             double& clock_bias) {
                        const auto orbit =
                            ephemeris::broadcast_orbit_state_at(*e, transmit_time);
                        const auto clock =
                            ephemeris::broadcast_clock_state_at(*e, transmit_time);
                        if (!orbit.valid || !clock.valid) return false;
                        position = orbit.position_m;
                        clock_bias = clock.clock_bias_s - tgd;
                        return true;
                    };
                all_measurements.push_back(std::move(measurement));
            }
        }
        if (all_measurements.empty()) continue;

        StationSppEpoch row;
        row.station_id = station_id;
        row.epoch_utc = converter.utc_from_bdt_seconds(epoch.bdt_seconds);
        row.bdt_seconds = epoch.bdt_seconds;
        row.station_reference_ecef_m = station_reference_ecef_m;
        row.station_reference_geodetic = series.station_reference_geodetic;

        row.modes.push_back(SppModeResult{
            "include_target",
            {},
            solve_spp(all_measurements, station_reference_ecef_m, solve_options),
        });
        std::vector<SppMeasurement> without_target;
        without_target.reserve(all_measurements.size());
        for (const auto& measurement : all_measurements) {
            if (!contains(excluded_prns, measurement.prn)) without_target.push_back(measurement);
        }
        row.modes.push_back(SppModeResult{
            "exclude_target",
            excluded_prns.empty() ? std::string() : excluded_prns.front(),
            solve_spp(without_target, station_reference_ecef_m, solve_options),
        });
        for (const auto& mode : row.modes) {
            if (mode.solution.valid) ++series.valid_solution_count;
            else ++series.failed_solution_count;
        }
        series.epochs.push_back(std::move(row));
    }
    return series;
}

}  // namespace sis_eval::spp
