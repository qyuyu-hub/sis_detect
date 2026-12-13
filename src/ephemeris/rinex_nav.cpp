#include "sis_eval/rinex_nav.hpp"

#include "sis_eval/file_util.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <set>
#include <sstream>
#include <stdexcept>

namespace sis_eval::ephemeris {
namespace {

std::string trim(std::string_view value) {
    std::size_t begin = 0;
    while (begin < value.size() && std::isspace(static_cast<unsigned char>(value[begin]))) ++begin;
    std::size_t end = value.size();
    while (end > begin && std::isspace(static_cast<unsigned char>(value[end - 1]))) --end;
    return std::string(value.substr(begin, end - begin));
}

std::string upper(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(),
                   [](unsigned char ch) { return static_cast<char>(std::toupper(ch)); });
    return value;
}

double parse_double_at(const std::string& line, std::size_t offset, std::size_t width, int line_number) {
    if (line.size() <= offset) {
        throw std::runtime_error("RINEX line " + std::to_string(line_number) + " is too short");
    }
    std::string field = line.substr(offset, std::min(width, line.size() - offset));
    std::replace(field.begin(), field.end(), 'D', 'E');
    std::replace(field.begin(), field.end(), 'd', 'e');
    field = trim(field);
    if (field.empty()) throw std::runtime_error("RINEX line " + std::to_string(line_number) + " has an empty numeric field");
    std::size_t consumed = 0;
    const double value = std::stod(field, &consumed);
    if (consumed != field.size() || !std::isfinite(value)) {
        throw std::runtime_error("RINEX line " + std::to_string(line_number) + " has an invalid number");
    }
    return value;
}

double parse_double_optional_at(const std::string& line, std::size_t offset, std::size_t width, int line_number) {
    if (line.size() <= offset) return 0.0;
    std::string field = line.substr(offset, std::min(width, line.size() - offset));
    std::replace(field.begin(), field.end(), 'D', 'E');
    std::replace(field.begin(), field.end(), 'd', 'e');
    if (trim(field).empty()) return 0.0;
    return parse_double_at(line, offset, width, line_number);
}

int parse_int_at(const std::string& line, std::size_t offset, std::size_t width, int line_number) {
    return static_cast<int>(std::llround(parse_double_at(line, offset, width, line_number)));
}

std::array<double, 4> four_doubles(const std::string& line, int line_number) {
    return {parse_double_at(line, 4, 19, line_number), parse_double_at(line, 23, 19, line_number),
            parse_double_at(line, 42, 19, line_number), parse_double_at(line, 61, 19, line_number)};
}

std::int64_t floor_div(std::int64_t numerator, std::int64_t denominator) {
    std::int64_t quotient = numerator / denominator;
    const std::int64_t remainder = numerator % denominator;
    if (remainder != 0 && ((remainder < 0) != (denominator < 0))) --quotient;
    return quotient;
}

int bdt_week_from_date(const time::CivilDate& date) {
    const time::CivilDateTime epoch{time::CivilDate{2006, 1, 1}, 0, 0, 0.0};
    const time::CivilDateTime midnight{date, 0, 0, 0.0};
    const std::int64_t days = floor_div(time::unix_seconds_utc(midnight) - time::unix_seconds_utc(epoch), 86400);
    return static_cast<int>(floor_div(days, 7));
}

bool message_matches(const std::string& required, const std::string& found) {
    const std::string req = upper(required);
    const std::string value = upper(found);
    if (req == "CNV") return value == "CNV1" || value == "CNV2";
    return req == value;
}

void parse_epoch_and_clock(const std::string& line, int line_number, BdsEphemeris& record) {
    record.prn = line.substr(0, 3);
    record.toc.date.year = parse_int_at(line, 4, 4, line_number);
    record.toc.date.month = parse_int_at(line, 9, 2, line_number);
    record.toc.date.day = parse_int_at(line, 12, 2, line_number);
    record.toc.hour = parse_int_at(line, 15, 2, line_number);
    record.toc.minute = parse_int_at(line, 18, 2, line_number);
    record.toc.second = parse_double_at(line, 21, 2, line_number);
    record.af0 = parse_double_at(line, 23, 19, line_number);
    record.af1 = parse_double_at(line, 42, 19, line_number);
    record.af2 = parse_double_at(line, 61, 19, line_number);
}

BdsEphemeris parse_cnav_record(const std::vector<std::string>& lines, std::size_t index, int source_line,
                               const std::string& message_type) {
    BdsEphemeris record;
    record.format = upper(message_type) == "CNV1" ? BroadcastEphemerisFormat::Cnav1
                                                  : BroadcastEphemerisFormat::Cnav2;
    record.source_line = source_line;
    parse_epoch_and_clock(lines[index], source_line, record);

    const auto l2 = four_doubles(lines[index + 1], source_line + 1);
    record.a_dot = l2[0];
    record.crs = l2[1];
    record.delta_n = l2[2];
    record.m0 = l2[3];

    const auto l3 = four_doubles(lines[index + 2], source_line + 2);
    record.cuc = l3[0];
    record.eccentricity = l3[1];
    record.cus = l3[2];
    record.sqrt_a = l3[3];

    const auto l4 = four_doubles(lines[index + 3], source_line + 3);
    record.toe_s = l4[0];
    record.cic = l4[1];
    record.omega0 = l4[2];
    record.cis = l4[3];

    const auto l5 = four_doubles(lines[index + 4], source_line + 4);
    record.i0 = l5[0];
    record.crc = l5[1];
    record.omega = l5[2];
    record.omega_dot = l5[3];

    const auto l6 = four_doubles(lines[index + 5], source_line + 5);
    record.idot = l6[0];
    record.delta_n_dot = l6[1];
    record.sat_type = static_cast<int>(std::llround(l6[2]));
    record.t_op = l6[3];
    record.week = bdt_week_from_date(record.toc.date);

    const auto l7 = four_doubles(lines[index + 6], source_line + 6);
    record.sisai_oe = l7[0];
    record.sisai_ocb = l7[1];
    record.sisai_oc1 = l7[2];
    record.sisai_oc2 = l7[3];

    const double l8_0 = parse_double_optional_at(lines[index + 7], 4, 19, source_line + 7);
    const double l8_1 = parse_double_optional_at(lines[index + 7], 23, 19, source_line + 7);
    const double l8_2 = parse_double_at(lines[index + 7], 42, 19, source_line + 7);
    const double l8_3 = parse_double_at(lines[index + 7], 61, 19, source_line + 7);
    if (record.format == BroadcastEphemerisFormat::Cnav1) {
        record.isc_b1cd = l8_0;
        record.tgd_b1cp = l8_2;
        record.tgd_b2ap = l8_3;
    } else {
        record.isc_b2ad = l8_1;
        record.tgd_b1cp = l8_2;
        record.tgd_b2ap = l8_3;
    }

    const auto l9 = four_doubles(lines[index + 8], source_line + 8);
    record.sismai = l9[0];
    record.health = static_cast<int>(std::llround(l9[1]));
    record.integrity_flags = static_cast<int>(std::llround(l9[2]));
    record.iodc = static_cast<int>(std::llround(l9[3]));

    record.transmission_time = parse_double_at(lines[index + 9], 4, 19, source_line + 9);
    record.iode = parse_int_at(lines[index + 9], 61, 19, source_line + 9);

    if (record.week <= 0 || record.sqrt_a <= 0.0 || record.eccentricity < 0.0 ||
        record.eccentricity >= 1.0 || record.toe_s < 0.0 || record.toe_s >= 604800.0 ||
        record.sat_type < 1 || record.sat_type > 3) {
        throw std::runtime_error("invalid BDS CNAV ephemeris parameters");
    }
    return record;
}

void add_record(RinexNavData& data, std::set<std::string>& seen, const BdsEphemeris& record) {
    if (record.health != 0) ++data.unhealthy_records;
    if (record.format == BroadcastEphemerisFormat::Cnav1) data.has_cnav1 = true;
    if (record.format == BroadcastEphemerisFormat::Cnav2) data.has_cnav2 = true;
    const std::string key =
        record.prn + ":" + std::to_string(record.week) + ":" + std::to_string(std::llround(record.toe_s));
    if (!seen.insert(key).second) {
        ++data.duplicate_records;
    } else {
        data.records.push_back(record);
    }
}

}  // namespace

const char* broadcast_format_name(BroadcastEphemerisFormat format) {
    return format == BroadcastEphemerisFormat::Cnav1 ? "CNV1" : "CNV2";
}

RinexNavData parse_rinex_nav(const std::filesystem::path& path, const std::string& required_message_type) {
    const std::string text = io::read_text(path);
    std::istringstream stream(text);
    std::vector<std::string> lines;
    std::string line;
    while (std::getline(stream, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        lines.push_back(line);
    }
    if (lines.size() < 2) throw std::runtime_error("RINEX NAV file is too short: " + io::path_to_utf8(path));

    RinexNavData data;
    try {
        data.version = std::stod(trim(std::string_view(lines.front()).substr(0, 9)));
    } catch (const std::exception&) {
        throw std::runtime_error("cannot parse RINEX version from " + io::path_to_utf8(path));
    }
    if (data.version < 4.0 || lines.front().find("NAVIGATION DATA") == std::string::npos) {
        throw std::runtime_error("only RINEX 4 CNAV navigation files are supported: " + io::path_to_utf8(path));
    }
    data.file_type = lines.front().find("M") != std::string::npos ? "MIXED" : "NAV";
    data.system_type = data.file_type;

    std::size_t index = 0;
    bool found_header_end = false;
    for (; index < lines.size(); ++index) {
        if (lines[index].find("END OF HEADER") != std::string::npos) {
            ++index;
            found_header_end = true;
            break;
        }
    }
    if (!found_header_end) throw std::runtime_error("RINEX NAV header terminator not found: " + io::path_to_utf8(path));

    std::set<std::string> seen;
    while (index < lines.size()) {
        if (!lines[index].starts_with(">")) {
            ++index;
            continue;
        }
        std::size_t block_end = index + 1;
        while (block_end < lines.size() && !lines[block_end].starts_with(">")) ++block_end;
        std::istringstream header_stream(lines[index]);
        std::vector<std::string> tokens;
        std::string token;
        while (header_stream >> token) tokens.push_back(token);

        if (tokens.size() >= 4 && tokens[1] == "EPH" && tokens[2].size() >= 2 && tokens[2][0] == 'C') {
            ++data.total_bds_records;
            const std::string message_type = upper(tokens[3]);
            const std::size_t record_start = index + 1;
            const int source_line = static_cast<int>(record_start) + 1;
            try {
                if (!message_matches(required_message_type, message_type)) {
                    data.issues.push_back("line " + std::to_string(source_line) + ": " + message_type + " record skipped");
                } else if (message_type == "CNV1" || message_type == "CNV2") {
                    if (block_end - record_start < 10) throw std::runtime_error(message_type + " record is incomplete");
                    add_record(data, seen, parse_cnav_record(lines, record_start, source_line, message_type));
                } else {
                    data.issues.push_back("line " + std::to_string(source_line) + ": unsupported CNAV message type " +
                                          message_type);
                }
            } catch (const std::exception& error) {
                ++data.malformed_records;
                data.issues.push_back("line " + std::to_string(source_line) + ": " + error.what());
            }
        }
        index = block_end;
    }

    std::sort(data.records.begin(), data.records.end(), [](const BdsEphemeris& left, const BdsEphemeris& right) {
        if (left.prn != right.prn) return left.prn < right.prn;
        return bdt_seconds(left) < bdt_seconds(right);
    });
    return data;
}

std::int64_t bdt_seconds(const BdsEphemeris& ephemeris) {
    return static_cast<std::int64_t>(ephemeris.week) * 604800 +
           static_cast<std::int64_t>(std::llround(ephemeris.toe_s));
}

}  // namespace sis_eval::ephemeris



