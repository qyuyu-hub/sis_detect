#include "sis_eval/config.hpp"
#include "sis_eval/file_util.hpp"
#include "sis_eval/rinex_obs.hpp"
#include "sis_eval/spp.hpp"
#include "test_framework.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <string>
#include <vector>

using namespace sis_eval;

namespace {

constexpr double kPi = 3.141592653589793238462643383279502884;
constexpr double kSpeedOfLight = 299792458.0;
constexpr double kOmegaEarth = 7.2921150e-5;

double test_troposphere(const coordinates::Geodetic& receiver, double elevation_deg) {
    const double height_km = std::max(0.0, receiver.height_m / 1000.0);
    const double latitude = receiver.latitude_deg * kPi / 180.0;
    const double pressure_hpa =
        1013.25 * std::pow(std::max(0.0, 1.0 - 0.0225577 * height_km), 5.2559);
    const double zenith =
        0.0022768 * pressure_hpa /
        (1.0 - 0.00266 * std::cos(2.0 * latitude) - 0.00028 * height_km);
    const double sine = std::max(0.1, std::sin(elevation_deg * kPi / 180.0));
    return zenith * (1.001 / std::sqrt(0.002001 + sine * sine));
}

coordinates::Vec3 earth_rotation_rotated(const coordinates::Vec3& satellite,
                                         const coordinates::Vec3& receiver) {
    const double angle = kOmegaEarth * (satellite - receiver).norm() / kSpeedOfLight;
    const double cosine = std::cos(angle);
    const double sine = std::sin(angle);
    return coordinates::Vec3{
        cosine * satellite.x + sine * satellite.y,
        -sine * satellite.x + cosine * satellite.y,
        satellite.z,
    };
}

}  // namespace

TEST_CASE(crinex_3_decodes_initial_and_differenced_observation_values) {
    const std::string compact =
        "3.0                 COMPACT RINEX FORMAT                    CRINEX VERS   / TYPE\n"
        "RNX2CRX ver.4.1.0                                        CRINEX PROG / DATE\n"
        "     3.04           OBSERVATION DATA    M                   RINEX VERSION / TYPE\n"
        "TEST                                                        MARKER NAME\n"
        "  2919785.7120 -5383745.0670  1774604.6920                  APPROX POSITION XYZ\n"
        "C    4 C1C L1C D1C S1C                                      SYS / # / OBS TYPES\n"
        "  2024     1     7     0     0    0.0000000     GPS         TIME OF FIRST OBS\n"
        "                                                            END OF HEADER\n"
        "> 2024 01 07 00 00  0.0000000  0  1      C30\n"
        "\n"
        "3&28200000000 3&148000000000 3&1000000 3&40000\n"
        "> 2024 01 07 00 00 30.0000000  0  1      C30\n"
        "\n"
        "1000 -500 20 -10\n";

    const std::string decoded = observation::decode_crinex(compact);
    REQUIRE(decoded.find("28200000.000") != std::string::npos);
    REQUIRE(decoded.find("28200001.000") != std::string::npos);

    std::filesystem::remove_all("build/test_spp");
    io::ensure_directory("build/test_spp");
    io::write_text("build/test_spp/minimal.rnx", decoded);
    const auto config = config::load_config("tests/fixtures/config_module2_local.yaml");
    const auto converter = config::make_time_converter(config.time);
    const auto observations =
        observation::parse_rinex_observation("build/test_spp/minimal.rnx", converter);
    REQUIRE(observations.epochs.size() == 2);
    REQUIRE(observations.epochs.front().satellites.size() == 1);
    const auto& first = observations.epochs.front().satellites.front();
    const auto* pseudorange =
        observation::find_observation(observations, first, "C1C");
    REQUIRE(pseudorange != nullptr);
    REQUIRE(std::abs(pseudorange->value - 28200000.0) < 1e-6);
    const auto& second = observations.epochs.back().satellites.front();
    const auto* next_range =
        observation::find_observation(observations, second, "C1C");
    REQUIRE(next_range != nullptr);
    REQUIRE(std::abs(next_range->value - 28200001.0) < 1e-6);
}

TEST_CASE(spp_recovers_synthetic_receiver_position_and_clock) {
    const coordinates::Vec3 expected_receiver{-2'200'000.0, 4'500'000.0, 3'900'000.0};
    const coordinates::Geodetic expected_geodetic =
        coordinates::ecef_to_geodetic(expected_receiver);
    const std::vector<coordinates::Vec3> satellite_positions{
        expected_receiver + coordinates::Vec3{18'000'000.0, 4'000'000.0, 20'000'000.0},
        expected_receiver + coordinates::Vec3{-18'000'000.0, 10'000'000.0, 19'000'000.0},
        expected_receiver + coordinates::Vec3{7'000'000.0, -18'000'000.0, 21'000'000.0},
        expected_receiver + coordinates::Vec3{-8'000'000.0, -18'000'000.0, 20'000'000.0},
        expected_receiver + coordinates::Vec3{20'000'000.0, -7'000'000.0, 18'000'000.0},
        expected_receiver + coordinates::Vec3{-20'000'000.0, -5'000'000.0, 19'000'000.0},
        expected_receiver + coordinates::Vec3{3'000'000.0, 20'000'000.0, 20'000'000.0},
        expected_receiver + coordinates::Vec3{2'000'000.0, -21'000'000.0, 19'000'000.0},
    };
    constexpr double receiver_clock_m = 12.5;
    std::vector<spp::SppMeasurement> measurements;
    for (std::size_t index = 0; index < satellite_positions.size(); ++index) {
        const auto& satellite = satellite_positions[index];
        const auto rotated = earth_rotation_rotated(satellite, expected_receiver);
        const auto geometry =
            coordinates::azimuth_elevation(rotated, expected_receiver, expected_geodetic);
        const double clock_bias_s = index % 2 == 0 ? 1.25e-4 : -8.0e-5;
        spp::SppMeasurement measurement;
        measurement.prn = "C" + std::to_string(20 + index);
        measurement.code = "C5Q";
        measurement.satellite_position_m = satellite;
        measurement.satellite_clock_bias_s = clock_bias_s;
        measurement.pseudorange_m =
            geometry.range_m - kSpeedOfLight * clock_bias_s +
            test_troposphere(expected_geodetic, geometry.elevation_deg) + receiver_clock_m;
        measurement.ionosphere_free = false;
        measurements.push_back(std::move(measurement));
    }

    spp::SppOptions options;
    options.min_elevation_deg = 0.0;
    options.min_satellites = 5;
    const auto solution =
        spp::solve_spp(measurements,
                       expected_receiver + coordinates::Vec3{100.0, -80.0, 60.0},
                       options);
    REQUIRE(solution.valid);
    REQUIRE(solution.satellite_count >= static_cast<std::size_t>(options.min_satellites));
    REQUIRE(solution.satellite_count <= measurements.size());
    REQUIRE((solution.receiver_ecef_m - expected_receiver).norm() < 1e-3);
    const double clock_error = std::abs(solution.receiver_clock_bias_m - receiver_clock_m);
    REQUIRE(clock_error < 1e-2);
    REQUIRE(solution.residual_rms_m < 1e-2);
}

TEST_CASE(student_t_quantile_matches_common_two_sided_critical_values) {
    REQUIRE(std::abs(spp::student_t_quantile(0.95, 10) - 1.812461) < 2e-6);
    REQUIRE(std::abs(spp::student_t_quantile(0.975, 10) - 2.228139) < 2e-6);
}
