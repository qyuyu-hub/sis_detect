#include "sis_eval/coordinates.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace sis_eval::coordinates {
namespace {
constexpr double kPi = 3.141592653589793238462643383279502884;
constexpr double kDegToRad = kPi / 180.0;
constexpr double kRadToDeg = 180.0 / kPi;
constexpr double kWgs84A = 6378137.0;
constexpr double kWgs84F = 1.0 / 298.257223563;
constexpr double kWgs84E2 = kWgs84F * (2.0 - kWgs84F);

}  // namespace

Vec3 Vec3::operator+(const Vec3& other) const noexcept {
    return Vec3{x + other.x, y + other.y, z + other.z};
}

Vec3 Vec3::operator-(const Vec3& other) const noexcept {
    return Vec3{x - other.x, y - other.y, z - other.z};
}

Vec3 Vec3::operator*(double scalar) const noexcept {
    return Vec3{x * scalar, y * scalar, z * scalar};
}

double Vec3::dot(const Vec3& other) const noexcept {
    return x * other.x + y * other.y + z * other.z;
}

Vec3 Vec3::cross(const Vec3& other) const noexcept {
    return Vec3{y * other.z - z * other.y, z * other.x - x * other.z, x * other.y - y * other.x};
}

double Vec3::norm() const noexcept {
    return std::sqrt(dot(*this));
}

Vec3 Vec3::normalized(const std::string& context) const {
    const double length = norm();
    if (length <= 0.0 || !std::isfinite(length)) {
        throw std::runtime_error(context + ": cannot normalize a zero or non-finite vector");
    }
    return (*this) * (1.0 / length);
}

Vec3 geodetic_to_ecef(const Geodetic& geodetic) {
    if (geodetic.latitude_deg < -90.0 || geodetic.latitude_deg > 90.0 || geodetic.longitude_deg < -180.0 ||
        geodetic.longitude_deg > 180.0) {
        throw std::runtime_error("geodetic_to_ecef: latitude/longitude out of range");
    }
    const double lat = geodetic.latitude_deg * kDegToRad;
    const double lon = geodetic.longitude_deg * kDegToRad;
    const double sin_lat = std::sin(lat);
    const double cos_lat = std::cos(lat);
    const double n = kWgs84A / std::sqrt(1.0 - kWgs84E2 * sin_lat * sin_lat);
    return Vec3{(n + geodetic.height_m) * cos_lat * std::cos(lon),
                (n + geodetic.height_m) * cos_lat * std::sin(lon),
                (n * (1.0 - kWgs84E2) + geodetic.height_m) * sin_lat};
}

Geodetic ecef_to_geodetic(const Vec3& ecef) {
    const double p = std::hypot(ecef.x, ecef.y);
    if (p < 1e-9) {
        const double sign = ecef.z >= 0.0 ? 1.0 : -1.0;
        return Geodetic{sign * 90.0, 0.0, std::abs(ecef.z) - kWgs84A * (1.0 - kWgs84F)};
    }
    const double lon = std::atan2(ecef.y, ecef.x);
    double lat = std::atan2(ecef.z, p * (1.0 - kWgs84E2));
    double height = 0.0;
    for (int i = 0; i < 12; ++i) {
        const double sin_lat = std::sin(lat);
        const double n = kWgs84A / std::sqrt(1.0 - kWgs84E2 * sin_lat * sin_lat);
        height = p / std::cos(lat) - n;
        const double next = std::atan2(ecef.z, p * (1.0 - kWgs84E2 * n / (n + height)));
        if (std::abs(next - lat) < 1e-14) {
            lat = next;
            break;
        }
        lat = next;
    }
    return Geodetic{lat * kRadToDeg, lon * kRadToDeg, height};
}

Enu ecef_delta_to_enu(const Vec3& delta_ecef, const Geodetic& receiver) {
    const double lat = receiver.latitude_deg * kDegToRad;
    const double lon = receiver.longitude_deg * kDegToRad;
    const double sin_lat = std::sin(lat);
    const double cos_lat = std::cos(lat);
    const double sin_lon = std::sin(lon);
    const double cos_lon = std::cos(lon);
    return Enu{-sin_lon * delta_ecef.x + cos_lon * delta_ecef.y,
               -sin_lat * cos_lon * delta_ecef.x - sin_lat * sin_lon * delta_ecef.y + cos_lat * delta_ecef.z,
               cos_lat * cos_lon * delta_ecef.x + cos_lat * sin_lon * delta_ecef.y + sin_lat * delta_ecef.z};
}

Vec3 los_unit_vector(const Vec3& satellite_ecef, const Vec3& receiver_ecef) {
    return (satellite_ecef - receiver_ecef).normalized("LOS");
}

AzimuthElevation azimuth_elevation(const Vec3& satellite_ecef, const Vec3& receiver_ecef, const Geodetic& receiver_geodetic) {
    const Vec3 delta = satellite_ecef - receiver_ecef;
    const Enu enu = ecef_delta_to_enu(delta, receiver_geodetic);
    const double horizontal = std::hypot(enu.east_m, enu.north_m);
    double azimuth = std::atan2(enu.east_m, enu.north_m) * kRadToDeg;
    if (azimuth < 0.0) {
        azimuth += 360.0;
    }
    const double elevation = std::atan2(enu.up_m, horizontal) * kRadToDeg;
    return AzimuthElevation{azimuth, elevation, delta.norm(), delta.normalized("azimuth_elevation LOS")};
}

Vec3 helmert_transform(const Vec3& position, const std::vector<double>& params) {
    if (params.size() != 7) {
        throw std::runtime_error("helmert_transform: expected 7 parameters");
    }
    const double arcsec_to_rad = kPi / (180.0 * 3600.0);
    const double rx = params[3] * arcsec_to_rad;
    const double ry = params[4] * arcsec_to_rad;
    const double rz = params[5] * arcsec_to_rad;
    const double scale = 1.0 + params[6] * 1.0e-6;
    return Vec3{params[0] + scale * (position.x - rz * position.y + ry * position.z),
                params[1] + scale * (rz * position.x + position.y - rx * position.z),
                params[2] + scale * (-ry * position.x + rx * position.y + position.z)};
}
RadialAlongCross radial_along_cross(const Vec3& error_ecef, const Vec3& precise_position_ecef,
                                    const Vec3& precise_velocity_ecef) {
    const Vec3 radial = precise_position_ecef.normalized("radial_along_cross radial");
    const Vec3 cross = precise_position_ecef.cross(precise_velocity_ecef).normalized("radial_along_cross cross");
    const Vec3 along = cross.cross(radial).normalized("radial_along_cross along");
    return RadialAlongCross{error_ecef.dot(radial), error_ecef.dot(along), error_ecef.dot(cross)};
}

}  // namespace sis_eval::coordinates



