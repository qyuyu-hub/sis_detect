#pragma once

#include "sis_eval/coordinates.hpp"
#include "sis_eval/rinex_nav.hpp"

#include <cstdint>
#include <string>

namespace sis_eval::ephemeris {

struct BroadcastOrbitState {
    bool valid = false;
    coordinates::Vec3 position_m;
    coordinates::Vec3 velocity_mps;
    std::string error;
    double eccentric_anomaly_rad = 0.0;
};

struct BroadcastClockState {
    bool valid = false;
    double clock_bias_s = 0.0;
    std::string error;
    double eccentric_anomaly_rad = 0.0;
};

[[nodiscard]] BroadcastOrbitState broadcast_orbit_state(const BdsEphemeris& ephemeris,
                                                        std::int64_t target_bdt_seconds);
[[nodiscard]] BroadcastOrbitState broadcast_orbit_state_at(const BdsEphemeris& ephemeris,
                                                           double target_bdt_seconds);
[[nodiscard]] BroadcastClockState broadcast_clock_state(const BdsEphemeris& ephemeris,
                                                        std::int64_t target_bdt_seconds);
[[nodiscard]] BroadcastClockState broadcast_clock_state_at(const BdsEphemeris& ephemeris,
                                                           double target_bdt_seconds);

}  // namespace sis_eval::ephemeris

