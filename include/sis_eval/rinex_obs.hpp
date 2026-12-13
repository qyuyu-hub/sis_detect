#pragma once

#include "sis_eval/time.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace sis_eval::observation {

struct ObservationValue {
    bool present = false;
    double value = 0.0;
    char lli = ' ';
    char ssi = ' ';
};

struct SatelliteObservation {
    std::string prn;
    std::vector<ObservationValue> values;
};

struct ObservationEpoch {
    time::CivilDateTime time_as_recorded;
    std::string time_system;
    std::int64_t bdt_seconds = 0;
    int flag = 0;
    std::vector<SatelliteObservation> satellites;
};

struct RinexObservationHeader {
    double version = 0.0;
    std::string file_type;
    std::string marker_name;
    std::string marker_number;
    std::string receiver;
    std::string antenna;
    std::string time_system;
    bool has_approx_position = false;
    double approx_x_m = 0.0;
    double approx_y_m = 0.0;
    double approx_z_m = 0.0;
    std::map<char, std::vector<std::string>> obs_types;
};

struct RinexObservationData {
    RinexObservationHeader header;
    std::vector<ObservationEpoch> epochs;
    std::size_t ignored_event_count = 0;
    std::size_t malformed_epoch_count = 0;
    std::size_t skipped_outside_window_count = 0;
};

// Accepts plain RINEX OBS, plain Hatanaka CRINEX, gzip-compressed OBS, or
// gzip-compressed CRINEX. Only RINEX 3/4 observation files are supported.
[[nodiscard]] std::string materialize_observation_text(const std::filesystem::path& path);

// Decodes CRINEX 3.x to ordinary RINEX 3/4 observation text.
[[nodiscard]] std::string decode_crinex(const std::string& compact_text);

[[nodiscard]] RinexObservationData parse_rinex_observation(
    const std::filesystem::path& path,
    const time::TimeConverter& converter,
    bool has_time_window = false,
    std::int64_t start_bdt_seconds = 0,
    std::int64_t end_bdt_seconds = 0);

[[nodiscard]] const ObservationValue* find_observation(
    const RinexObservationData& data,
    const SatelliteObservation& satellite,
    const std::string& observation_type);

}  // namespace sis_eval::observation
