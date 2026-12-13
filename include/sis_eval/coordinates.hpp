#pragma once

#include <string>
#include <vector>

namespace sis_eval::coordinates {

struct Vec3 {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;

    [[nodiscard]] Vec3 operator+(const Vec3& other) const noexcept;
    [[nodiscard]] Vec3 operator-(const Vec3& other) const noexcept;
    [[nodiscard]] Vec3 operator*(double scalar) const noexcept;
    [[nodiscard]] double dot(const Vec3& other) const noexcept;
    [[nodiscard]] Vec3 cross(const Vec3& other) const noexcept;
    [[nodiscard]] double norm() const noexcept;
    [[nodiscard]] Vec3 normalized(const std::string& context = "vector") const;
};

struct Geodetic {
    double latitude_deg = 0.0;
    double longitude_deg = 0.0;
    double height_m = 0.0;
};

struct Enu {
    double east_m = 0.0;
    double north_m = 0.0;
    double up_m = 0.0;
};

struct AzimuthElevation {
    double azimuth_deg = 0.0;
    double elevation_deg = 0.0;
    double range_m = 0.0;
    Vec3 line_of_sight_ecef;
};

[[nodiscard]] Vec3 geodetic_to_ecef(const Geodetic& geodetic);
[[nodiscard]] Geodetic ecef_to_geodetic(const Vec3& ecef);
[[nodiscard]] Enu ecef_delta_to_enu(const Vec3& delta_ecef, const Geodetic& receiver);
[[nodiscard]] AzimuthElevation azimuth_elevation(const Vec3& satellite_ecef, const Vec3& receiver_ecef, const Geodetic& receiver_geodetic);
[[nodiscard]] Vec3 los_unit_vector(const Vec3& satellite_ecef, const Vec3& receiver_ecef);

struct RadialAlongCross {
    double radial_m = 0.0;
    double along_track_m = 0.0;
    double cross_track_m = 0.0;
};

[[nodiscard]] Vec3 helmert_transform(const Vec3& position, const std::vector<double>& params);

[[nodiscard]] RadialAlongCross radial_along_cross(const Vec3& error_ecef, const Vec3& precise_position_ecef,
                                                  const Vec3& precise_velocity_ecef);

}  // namespace sis_eval::coordinates

