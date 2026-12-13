#pragma once

#include "sis_eval/coordinates.hpp"
#include "sis_eval/time.hpp"

#include <cstdint>
#include <filesystem>
#include <string>
#include <unordered_map>
#include <vector>

namespace sis_eval::ephemeris {

struct Sp3Sample {
    std::int64_t bdt_seconds = 0;
    int gpst_week = 0;
    double gpst_sow = 0.0;
    coordinates::Vec3 position_m;
    double clock_us = 0.0;
};

struct Sp3Data {
    char version = '?';
    std::string coordinate_frame = "unknown";
    std::string time_scale = "GPST";
    int week = 0;
    double first_sow = 0.0;
    double interval_s = 0.0;
    std::unordered_map<std::string, std::vector<Sp3Sample>> satellites;
};

[[nodiscard]] Sp3Data parse_sp3(const std::filesystem::path& path, const time::TimeConverter& converter);

struct InterpolationResult {
    bool valid = false;
    coordinates::Vec3 position_m;
    coordinates::Vec3 velocity_mps;
    std::string error;
    double max_gap_s = 0.0;
};

[[nodiscard]] InterpolationResult interpolate_sp3_lagrange(const std::vector<Sp3Sample>& samples,
                                                           std::int64_t target_bdt_seconds,
                                                           int order,
                                                           double max_gap_s);

}  // namespace sis_eval::ephemeris
