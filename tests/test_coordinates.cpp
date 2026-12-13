#include "sis_eval/coordinates.hpp"
#include "test_framework.hpp"

#include <cmath>
#include <iomanip>
#include <iostream>

using namespace sis_eval;

TEST_CASE(coordinates_geodetic_ecef_roundtrip) {
    const coordinates::Geodetic original{39.9, 116.4, 52.0};
    const auto ecef = coordinates::geodetic_to_ecef(original);
    const auto restored = coordinates::ecef_to_geodetic(ecef);
    REQUIRE(std::abs(restored.latitude_deg - original.latitude_deg) < 1e-9);
    REQUIRE(std::abs(restored.longitude_deg - original.longitude_deg) < 1e-9);
    REQUIRE(std::abs(restored.height_m - original.height_m) < 1e-5);
}

TEST_CASE(coordinates_los_and_elevation) {
    const coordinates::Geodetic receiver_geo{0.0, 0.0, 0.0};
    const auto receiver = coordinates::geodetic_to_ecef(receiver_geo);
    const coordinates::Vec3 satellite{receiver.x + 20'200'000.0, receiver.y, receiver.z};
    const auto observation = coordinates::azimuth_elevation(satellite, receiver, receiver_geo);
    REQUIRE(std::abs(observation.elevation_deg - 90.0) < 1e-6);
    REQUIRE(observation.range_m > 20'000'000.0);
    const auto los = coordinates::los_unit_vector(satellite, receiver);
    REQUIRE(std::abs(los.x - 1.0) < 1e-12);
}

TEST_CASE(coordinates_radial_along_cross_decomposition) {
    const coordinates::Vec3 position{26'560'000.0, 0.0, 0.0};
    const coordinates::Vec3 velocity{0.0, 3'000.0, 0.0};
    const coordinates::Vec3 error{10.0, 20.0, -5.0};
    const auto rac = coordinates::radial_along_cross(error, position, velocity);
    REQUIRE(std::abs(rac.radial_m - 10.0) < 1e-9);
    REQUIRE(std::abs(rac.along_track_m - 20.0) < 1e-9);
    REQUIRE(std::abs(rac.cross_track_m - (-5.0)) < 1e-9);
}




