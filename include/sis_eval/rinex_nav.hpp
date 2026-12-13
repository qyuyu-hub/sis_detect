#pragma once

#include "sis_eval/time.hpp"

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace sis_eval::ephemeris {

enum class BroadcastEphemerisFormat { Cnav1, Cnav2 };


struct BdsEphemeris {
    std::string prn;
    BroadcastEphemerisFormat format = BroadcastEphemerisFormat::Cnav2;
    time::CivilDateTime toc;
    int week = 0;
    int health = 0;
    double toe_s = 0.0;
    double af0 = 0.0;
    double af1 = 0.0;
    double af2 = 0.0;
    double a_dot = 0.0;
    double delta_n_dot = 0.0;
    int sat_type = 0;
    double t_op = 0.0;
    double sisai_oe = 0.0;
    double sisai_ocb = 0.0;
    double sisai_oc1 = 0.0;
    double sisai_oc2 = 0.0;
    double crs = 0.0;
    double delta_n = 0.0;
    double m0 = 0.0;
    double cuc = 0.0;
    double eccentricity = 0.0;
    double cus = 0.0;
    double sqrt_a = 0.0;
    double cic = 0.0;
    double omega0 = 0.0;
    double cis = 0.0;
    double i0 = 0.0;
    double crc = 0.0;
    double omega = 0.0;
    double omega_dot = 0.0;
    double idot = 0.0;
    double isc_b1cd = 0.0;
    double tgd_b1cp = 0.0;
    double tgd_b2ap = 0.0;
    double isc_b2ad = 0.0;
    double sismai = 0.0;
    int integrity_flags = 0;
    int iodc = 0;
    double transmission_time = 0.0;
    int iode = 0;
    int source_line = 0;
};

struct RinexNavData {
    double version = 0.0;
    std::string file_type;
    std::string system_type;
    std::vector<BdsEphemeris> records;
    int total_bds_records = 0;
    int duplicate_records = 0;
    int unhealthy_records = 0;
    int malformed_records = 0;
    bool has_cnav1 = false;
    bool has_cnav2 = false;
    std::vector<std::string> issues;
};

[[nodiscard]] RinexNavData parse_rinex_nav(const std::filesystem::path& path,
                                                            const std::string& required_message_type = "CNV2");
[[nodiscard]] const char* broadcast_format_name(BroadcastEphemerisFormat format);
[[nodiscard]] std::int64_t bdt_seconds(const BdsEphemeris& ephemeris);

}  // namespace sis_eval::ephemeris







