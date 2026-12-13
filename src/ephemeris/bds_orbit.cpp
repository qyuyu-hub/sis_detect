#include "sis_eval/bds_orbit.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <stdexcept>

namespace sis_eval::ephemeris {
namespace {
constexpr double kPi = 3.141592653589793238462643383279502884;
constexpr double kMu = 3.986004418e14;
constexpr double kOmegaEarth = 7.2921150e-5;
constexpr double kSecondsPerWeek = 604800.0;
constexpr double kGeoRotation = 5.0 * kPi / 180.0;
constexpr double kVelocityStepSeconds = 0.5;
constexpr double kRelativityF = -4.442807633e-10;

struct OrbitTerms {
    double semi_major_axis = 0.0;
    double mean_motion = 0.0;
    double mean_anomaly = 0.0;
};

OrbitTerms orbit_terms(const BdsEphemeris& eph, double tk) {
    OrbitTerms terms;
    terms.semi_major_axis = eph.sqrt_a * eph.sqrt_a;
    const double n0 = std::sqrt(kMu / (terms.semi_major_axis * terms.semi_major_axis * terms.semi_major_axis));
    terms.semi_major_axis += eph.a_dot * tk;
    terms.mean_motion = n0 + eph.delta_n + 0.5 * eph.delta_n_dot * tk;
    terms.mean_anomaly = eph.m0 + terms.mean_motion * tk;
    return terms;
}

double toc_bdt_seconds_double(const BdsEphemeris& ephemeris) {
    const time::CivilDateTime epoch{time::CivilDate{2006, 1, 1}, 0, 0, 0.0};
    const time::CivilDateTime midnight{ephemeris.toc.date, 0, 0, 0.0};
    const double seconds_of_day =
        static_cast<double>(ephemeris.toc.hour) * 3600.0 +
        static_cast<double>(ephemeris.toc.minute) * 60.0 + ephemeris.toc.second;
    return static_cast<double>(time::unix_seconds_utc(midnight) - time::unix_seconds_utc(epoch)) +
           seconds_of_day;
}

coordinates::Vec3 position_raw(const BdsEphemeris& eph, double tk) {
    const OrbitTerms terms = orbit_terms(eph, tk);
    const double a = terms.semi_major_axis;
    double eccentric_anomaly = terms.mean_anomaly;
    for (int iteration = 0; iteration < 20; ++iteration) {
        const double next = terms.mean_anomaly + eph.eccentricity * std::sin(eccentric_anomaly);
        if (std::abs(next - eccentric_anomaly) < 1e-14) {
            eccentric_anomaly = next;
            break;
        }
        eccentric_anomaly = next;
    }
    const double sin_e = std::sin(eccentric_anomaly);
    const double cos_e = std::cos(eccentric_anomaly);
    const double true_anomaly = std::atan2(std::sqrt(1.0 - eph.eccentricity * eph.eccentricity) * sin_e,
                                           cos_e - eph.eccentricity);
    const double phi = true_anomaly + eph.omega;
    const double sin_2phi = std::sin(2.0 * phi);
    const double cos_2phi = std::cos(2.0 * phi);
    const double u = phi + eph.cus * sin_2phi + eph.cuc * cos_2phi;
    const double r = a * (1.0 - eph.eccentricity * cos_e) + eph.crs * sin_2phi + eph.crc * cos_2phi;
    const double inclination = eph.i0 + eph.idot * tk + eph.cis * sin_2phi + eph.cic * cos_2phi;
    const double x_orbital = r * std::cos(u);
    const double y_orbital = r * std::sin(u);
    const double omega = eph.omega0 + (eph.omega_dot - kOmegaEarth) * tk - kOmegaEarth * eph.toe_s;
    const double cos_omega = std::cos(omega);
    const double sin_omega = std::sin(omega);
    const double cos_i = std::cos(inclination);
    const double sin_i = std::sin(inclination);
    return coordinates::Vec3{x_orbital * cos_omega - y_orbital * cos_i * sin_omega,
                             x_orbital * sin_omega + y_orbital * cos_i * cos_omega,
                             y_orbital * sin_i};
}

}  // namespace

BroadcastOrbitState broadcast_orbit_state(const BdsEphemeris& ephemeris,
                                          std::int64_t target_bdt_seconds) {
    return broadcast_orbit_state_at(ephemeris, static_cast<double>(target_bdt_seconds));
}

BroadcastOrbitState broadcast_orbit_state_at(const BdsEphemeris& ephemeris,
                                             double target_bdt_seconds) {
    BroadcastOrbitState result;
    try {
        if (ephemeris.health != 0) {
            result.error = "broadcast ephemeris is marked unhealthy";
            return result;
        }
        if (ephemeris.sqrt_a <= 0.0 || ephemeris.eccentricity < 0.0 || ephemeris.eccentricity >= 1.0) {
            result.error = "broadcast ephemeris parameters are invalid";
            return result;
        }
        double tk = target_bdt_seconds - static_cast<double>(bdt_seconds(ephemeris));
        if (tk > kSecondsPerWeek / 2.0) tk -= kSecondsPerWeek;
        if (tk < -kSecondsPerWeek / 2.0) tk += kSecondsPerWeek;
        const OrbitTerms terms = orbit_terms(ephemeris, tk);
        double eccentric_anomaly = terms.mean_anomaly;
        for (int iteration = 0; iteration < 30; ++iteration) {
            const double next = terms.mean_anomaly + ephemeris.eccentricity * std::sin(eccentric_anomaly);
            if (std::abs(next - eccentric_anomaly) < 1e-14) {
                eccentric_anomaly = next;
                break;
            }
            eccentric_anomaly = next;
        }
        result.eccentric_anomaly_rad = eccentric_anomaly;
        result.position_m = position_raw(ephemeris, tk);
        const coordinates::Vec3 before = position_raw(ephemeris, tk - kVelocityStepSeconds);
        const coordinates::Vec3 after = position_raw(ephemeris, tk + kVelocityStepSeconds);
        result.velocity_mps = (after - before) * (1.0 / (2.0 * kVelocityStepSeconds));
        if (!std::isfinite(result.position_m.norm()) || result.position_m.norm() < 1.0e6) {
            result.error = "broadcast orbit produced an invalid ECEF position";
            return result;
        }
        result.valid = true;
    } catch (const std::exception& error) {
        result.error = error.what();
    }
    return result;
}

BroadcastClockState broadcast_clock_state(const BdsEphemeris& ephemeris,
                                          std::int64_t target_bdt_seconds) {
    return broadcast_clock_state_at(ephemeris, static_cast<double>(target_bdt_seconds));
}

BroadcastClockState broadcast_clock_state_at(const BdsEphemeris& ephemeris,
                                             double target_bdt_seconds) {
    BroadcastClockState result;
    try {
        if (ephemeris.health != 0) {
            result.error = "broadcast ephemeris is marked unhealthy";
            return result;
        }
        if (ephemeris.sqrt_a <= 0.0 || ephemeris.eccentricity < 0.0 ||
            ephemeris.eccentricity >= 1.0) {
            result.error = "broadcast clock parameters are invalid";
            return result;
        }
        double dt = target_bdt_seconds - toc_bdt_seconds_double(ephemeris);
        if (dt > kSecondsPerWeek / 2.0) dt -= kSecondsPerWeek;
        if (dt < -kSecondsPerWeek / 2.0) dt += kSecondsPerWeek;
        const OrbitTerms terms = orbit_terms(ephemeris, dt);
        double eccentric_anomaly = terms.mean_anomaly;
        for (int iteration = 0; iteration < 30; ++iteration) {
            const double next = terms.mean_anomaly + ephemeris.eccentricity * std::sin(eccentric_anomaly);
            if (std::abs(next - eccentric_anomaly) < 1e-14) {
                eccentric_anomaly = next;
                break;
            }
            eccentric_anomaly = next;
        }
        const double relativity =
            kRelativityF * ephemeris.eccentricity * ephemeris.sqrt_a * std::sin(eccentric_anomaly);
        result.eccentric_anomaly_rad = eccentric_anomaly;
        result.clock_bias_s = ephemeris.af0 + ephemeris.af1 * dt + ephemeris.af2 * dt * dt + relativity;
        if (!std::isfinite(result.clock_bias_s)) {
            result.error = "broadcast clock produced a non-finite value";
            return result;
        }
        result.valid = true;
    } catch (const std::exception& error) {
        result.error = error.what();
    }
    return result;
}

}  // namespace sis_eval::ephemeris







