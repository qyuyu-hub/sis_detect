#include "sis_eval/rinex_obs.hpp"

#include "sis_eval/file_util.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <iomanip>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string_view>

namespace sis_eval::observation {
namespace {

constexpr std::size_t kMaxExpandedObservationBytes = 512U * 1024U * 1024U;
constexpr int kMaxDifferenceOrder = 5;

std::string trim(std::string_view value) {
    std::size_t begin = 0;
    while (begin < value.size() && std::isspace(static_cast<unsigned char>(value[begin]))) ++begin;
    std::size_t end = value.size();
    while (end > begin && std::isspace(static_cast<unsigned char>(value[end - 1]))) --end;
    return std::string(value.substr(begin, end - begin));
}

std::string trim_right(std::string value) {
    while (!value.empty() && std::isspace(static_cast<unsigned char>(value.back()))) value.pop_back();
    return value;
}

std::string upper(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(),
                   [](unsigned char ch) { return static_cast<char>(std::toupper(ch)); });
    return value;
}

std::vector<std::string> split_lines(const std::string& text) {
    std::vector<std::string> lines;
    std::string current;
    current.reserve(256);
    for (const char ch : text) {
        if (ch == '\n') {
            if (!current.empty() && current.back() == '\r') current.pop_back();
            lines.push_back(std::move(current));
            current.clear();
            current.reserve(256);
        } else {
            current.push_back(ch);
        }
    }
    if (!current.empty()) {
        if (!current.empty() && current.back() == '\r') current.pop_back();
        lines.push_back(std::move(current));
    }
    return lines;
}

std::string field(const std::string& line, std::size_t offset, std::size_t width) {
    if (offset >= line.size()) return {};
    return line.substr(offset, std::min(width, line.size() - offset));
}

double parse_number(const std::string& text, const std::string& context) {
    std::string value = trim(text);
    if (value.empty()) throw std::runtime_error(context + ": empty observation value");
    std::replace(value.begin(), value.end(), 'D', 'E');
    std::replace(value.begin(), value.end(), 'd', 'e');
    std::size_t consumed = 0;
    const double result = std::stod(value, &consumed);
    if (consumed != value.size() || !std::isfinite(result)) {
        throw std::runtime_error(context + ": invalid observation value '" + value + "'");
    }
    return result;
}

std::int64_t floor_div(std::int64_t numerator, std::int64_t denominator) {
    std::int64_t quotient = numerator / denominator;
    const std::int64_t remainder = numerator % denominator;
    if (remainder != 0 && ((remainder < 0) != (denominator < 0))) --quotient;
    return quotient;
}

std::int64_t bdt_storage_seconds(const time::CivilDateTime& value) {
    const time::CivilDateTime epoch{time::CivilDate{2006, 1, 1}, 0, 0, 0.0};
    return time::unix_seconds_utc(value) - time::unix_seconds_utc(epoch);
}

std::int64_t convert_record_time(const time::CivilDateTime& value, const std::string& system,
                                 const time::TimeConverter& converter) {
    const std::string scale = upper(trim(system));
    if (scale == "BDT" || scale == "BDS") return bdt_storage_seconds(value);
    if (scale == "UTC") return converter.bdt_seconds_from_utc(value);
    if (scale == "GPS" || scale == "GPST") {
        const time::CivilDateTime gps_epoch{time::CivilDate{1980, 1, 6}, 0, 0, 0.0};
        const std::int64_t gpst_seconds = time::unix_seconds_utc(value) - time::unix_seconds_utc(gps_epoch);
        const std::int64_t week = floor_div(gpst_seconds, 604800);
        const double sow = static_cast<double>(gpst_seconds - week * 604800);
        return converter.bdt_seconds_from_gpst_week_sow(time::WeekSecond{week, sow});
    }
    throw std::runtime_error("unsupported RINEX OBS time system: " + system);
}

std::size_t header_end_index(const std::vector<std::string>& lines, std::size_t start) {
    for (std::size_t i = start; i < lines.size(); ++i) {
        if (lines[i].find("END OF HEADER") != std::string::npos) return i;
    }
    throw std::runtime_error("RINEX OBS header terminator not found");
}

void parse_header(const std::vector<std::string>& lines, std::size_t start, std::size_t end,
                  RinexObservationHeader& header) {
    if (start >= lines.size()) throw std::runtime_error("RINEX OBS file is empty");
    header.version = parse_number(field(lines[start], 0, 9), "RINEX OBS version");
    if (header.version < 3.0 || lines[start].find("OBSERVATION DATA") == std::string::npos) {
        throw std::runtime_error("only RINEX 3/4 observation files are supported");
    }
    header.file_type = trim(field(lines[start], 20, 1));
    header.time_system = "GPS";

    std::map<char, std::size_t> expected_types;
    char current_system = ' ';
    for (std::size_t i = start + 1; i <= end; ++i) {
        const std::string& line = lines[i];
        if (line.find("MARKER NAME") != std::string::npos) {
            header.marker_name = trim(field(line, 0, 60));
        } else if (line.find("MARKER NUMBER") != std::string::npos) {
            header.marker_number = trim(field(line, 0, 20));
        } else if (line.find("REC # / TYPE / VERS") != std::string::npos) {
            header.receiver = trim(field(line, 20, 20)) + " " + trim(field(line, 40, 20));
        } else if (line.find("ANT # / TYPE") != std::string::npos) {
            header.antenna = trim(field(line, 20, 20));
        } else if (line.find("APPROX POSITION XYZ") != std::string::npos) {
            header.approx_x_m = parse_number(field(line, 0, 14), "APPROX POSITION X");
            header.approx_y_m = parse_number(field(line, 14, 14), "APPROX POSITION Y");
            header.approx_z_m = parse_number(field(line, 28, 14), "APPROX POSITION Z");
            header.has_approx_position = true;
        } else if (line.find("TIME OF FIRST OBS") != std::string::npos) {
            const std::string scale = trim(field(line, 48, 3));
            if (!scale.empty()) header.time_system = scale;
        } else if (line.find("SYS / # / OBS TYPES") != std::string::npos && line.size() >= 7) {
            if (line[0] != ' ') {
                current_system = line[0];
            }
            const char system = current_system;
            if (system == ' ') continue;
            if (line[0] != ' ') {
                expected_types[system] = static_cast<std::size_t>(std::stoi(trim(field(line, 3, 3))));
            }
            auto count_it = expected_types.find(system);
            if (count_it == expected_types.end()) continue;
            auto& values = header.obs_types[system];
            for (std::size_t column = 7; column + 3 <= std::min<std::size_t>(line.size(), 60); column += 4) {
                const std::string type = trim(field(line, column, 3));
                if (type.empty()) continue;
                values.push_back(type);
                if (values.size() == count_it->second) break;
            }
        }
    }
    if (header.obs_types.empty()) throw std::runtime_error("RINEX OBS header has no observation types");
}

observation::RinexObservationHeader parse_decoded_header(const std::vector<std::string>& lines,
                                                         std::size_t start) {
    RinexObservationHeader header;
    const auto end = header_end_index(lines, start);
    parse_header(lines, start, end, header);
    return header;
}

std::string sanitize_flags(std::string value, std::size_t width) {
    for (char& ch : value) {
        if (ch == '&') ch = ' ';
    }
    if (value.size() < width) value.append(width - value.size(), ' ');
    if (value.size() > width) value.resize(width);
    return value;
}

void repair(std::string& target, const std::string& changes) {
    const std::size_t common = std::min(target.size(), changes.size());
    for (std::size_t i = 0; i < common; ++i) {
        if (changes[i] == ' ') continue;
        target[i] = changes[i] == '&' ? ' ' : changes[i];
    }
    if (changes.size() > target.size()) {
        std::string suffix = changes.substr(target.size());
        for (char& ch : suffix) {
            if (ch == '&') ch = ' ';
        }
        target += suffix;
    }
}

std::vector<std::string> split_observation_fields(const std::string& line, std::size_t count,
                                                  std::string& flags) {
    std::vector<std::string> fields;
    fields.reserve(count);
    std::size_t cursor = 0;
    for (std::size_t index = 0; index < count; ++index) {
        // Some CRINEX writers omit trailing missing observations and place the
        // LLI/SSI change flags immediately after the last supplied value.
        if (cursor < line.size() && line[cursor] == '&') break;
        const std::size_t begin = cursor;
        while (cursor < line.size() && line[cursor] != ' ') ++cursor;
        fields.push_back(line.substr(begin, cursor - begin));
        if (cursor < line.size() && line[cursor] == ' ') ++cursor;
    }
    while (fields.size() < count) fields.emplace_back();
    flags = cursor < line.size() ? line.substr(cursor) : std::string();
    return fields;
}

std::string format_observation_value(std::int64_t scaled_thousandths) {
    std::ostringstream out;
    out << std::fixed << std::setprecision(3)
        << static_cast<double>(scaled_thousandths) / 1000.0;
    std::string text = out.str();
    if (text.size() > 14) {
        throw std::runtime_error("decoded observation exceeds the RINEX 14-character field");
    }
    if (text.size() < 14) text.insert(text.begin(), 14 - text.size(), ' ');
    return text;
}

struct DifferenceState {
    bool present = false;
    int order = -1;
    int arc_order = -1;
    std::array<std::int64_t, kMaxDifferenceOrder + 1> differences{};
    std::string flags;
};

enum class RepairedTokenKind { Missing, Initialized, Difference };

struct RepairedToken {
    RepairedTokenKind kind = RepairedTokenKind::Missing;
    int arc_order = -1;
    std::int64_t difference = 0;
};

RepairedToken parse_repaired_token(const std::string& token) {
    if (token.empty()) return {};
    if (token.size() >= 2 && token[1] == '&') {
        const int arc_order = token[0] - '0';
        if (arc_order < 0 || arc_order > kMaxDifferenceOrder) {
            throw std::runtime_error("CRINEX observation has an invalid difference order");
        }
        try {
            const std::int64_t difference = std::stoll(token.substr(2));
            return RepairedToken{RepairedTokenKind::Initialized, arc_order, difference};
        } catch (const std::exception&) {
            throw std::runtime_error("invalid initialized CRINEX token '" + token + "'");
        }
    }
    try {
        return RepairedToken{RepairedTokenKind::Difference, -1, std::stoll(token)};
    } catch (const std::exception&) {
        throw std::runtime_error("invalid differenced CRINEX token '" + token + "'");
    }
}

}  // namespace

std::string materialize_observation_text(const std::filesystem::path& path) {
    const auto bytes = io::read_maybe_gzip(path, kMaxExpandedObservationBytes);
    return std::string(bytes.begin(), bytes.end());
}

std::string decode_crinex(const std::string& compact_text) {
    const auto lines = split_lines(compact_text);
    if (lines.size() < 3 || !lines[0].starts_with("3.0") ||
        lines[0].find("CRINEX VERS") == std::string::npos) {
        throw std::runtime_error("only CRINEX 3.x is supported");
    }

    const std::size_t rinex_start = 2;
    const std::size_t header_end = header_end_index(lines, rinex_start);
    const RinexObservationHeader header = parse_decoded_header(lines, rinex_start);

    std::ostringstream output;
    for (std::size_t i = rinex_start; i <= header_end; ++i) output << lines[i] << '\n';

    std::string epoch_template;
    std::map<std::string, std::vector<DifferenceState>> previous_by_satellite;
    std::size_t index = header_end + 1;
    while (index < lines.size()) {
        const std::string& compressed = lines[index++];
        if (compressed.empty() || compressed[0] == '&') continue;

        if (compressed[0] == '>') epoch_template.clear();
        repair(epoch_template, compressed);
        const std::string repaired_epoch = epoch_template;
        if (repaired_epoch.size() < 35 || !repaired_epoch.starts_with(">")) {
            throw std::runtime_error("short CRINEX epoch header from '" + compressed +
                                     "' repaired='" + repaired_epoch + "'");
        }
        output << trim_right(repaired_epoch) << '\n';

        std::istringstream epoch_stream(repaired_epoch.substr(1));
        int year = 0;
        int month = 0;
        int day = 0;
        int hour = 0;
        int minute = 0;
        double second = 0.0;
        int flag = 0;
        int satellite_count = 0;
        epoch_stream >> year >> month >> day >> hour >> minute >> second >> flag >> satellite_count;
        if (!epoch_stream || satellite_count < 0 || satellite_count > 100) {
            throw std::runtime_error("invalid CRINEX epoch header");
        }
        if (flag > 1) {
            for (int skip = 0; skip < satellite_count && index < lines.size(); ++skip) {
                ++index;
            }
            continue;
        }

        // CRINEX stores the epoch receiver-clock field on a separate line,
        // immediately after the epoch header. It is blank when unavailable.
        if (index < lines.size()) ++index;

        if (repaired_epoch.size() < 41 + static_cast<std::size_t>(satellite_count) * 3) {
            throw std::runtime_error("CRINEX epoch satellite list is truncated");
        }
        std::vector<std::string> prns;
        prns.reserve(static_cast<std::size_t>(satellite_count));
        for (int sat = 0; sat < satellite_count; ++sat) {
            prns.push_back(field(repaired_epoch, 41 + static_cast<std::size_t>(sat) * 3, 3));
        }

        for (const std::string& prn : prns) {
            while (index < lines.size() && (lines[index].empty() || lines[index][0] == '&')) ++index;
            if (index >= lines.size()) throw std::runtime_error("CRINEX observation record is truncated");
            const std::string& compressed_observation = lines[index++];
            const char system = prn.empty() ? ' ' : prn[0];
            const auto type_it = header.obs_types.find(system);
            if (type_it == header.obs_types.end() || type_it->second.empty()) {
                throw std::runtime_error("CRINEX satellite has no observation type definition: " + prn);
            }
            const std::size_t type_count = type_it->second.size();
            std::string change_flags;
            const auto tokens = split_observation_fields(compressed_observation, type_count, change_flags);

            auto& previous = previous_by_satellite[prn];
            if (previous.size() != type_count) previous.resize(type_count);
            std::vector<DifferenceState> current(type_count);
            current = previous;

            std::string satellite_flags;
            if (!previous.empty() && !previous[0].flags.empty()) {
                satellite_flags = previous[0].flags;
                repair(satellite_flags, change_flags);
            } else {
                satellite_flags = sanitize_flags(change_flags, type_count * 2);
            }

            std::ostringstream observation_line;
            observation_line << prn;
            for (std::size_t type_index = 0; type_index < type_count; ++type_index) {
                RepairedToken token;
                try {
                    token = parse_repaired_token(tokens[type_index]);
                } catch (const std::exception& error) {
                    throw std::runtime_error(
                        std::string(error.what()) + " for " + prn + " type_index=" +
                        std::to_string(type_index) + "/" + std::to_string(type_count) +
                        " token='" + tokens[type_index] + "' flags='" + change_flags + "'");
                }
                auto& state = current[type_index];
                if (token.kind == RepairedTokenKind::Missing) {
                    state = DifferenceState{};
                    if (satellite_flags.size() >= (type_index + 1) * 2) {
                        satellite_flags[type_index * 2] = ' ';
                        satellite_flags[type_index * 2 + 1] = ' ';
                    }
                    observation_line << std::string(14, ' ')
                                     << (satellite_flags.size() >= (type_index + 1) * 2
                                             ? satellite_flags.substr(type_index * 2, 2)
                                             : std::string("  "));
                    continue;
                }

                const DifferenceState& old = previous[type_index];
                if (token.kind == RepairedTokenKind::Initialized) {
                    state = DifferenceState{};
                    state.present = true;
                    state.arc_order = token.arc_order;
                    state.order = -1;
                    state.differences[0] = token.difference;
                } else {
                    if (!old.present || old.arc_order < 0 || old.order < 0) {
                        throw std::runtime_error("CRINEX observation difference has no initialized arc: " + prn);
                    }
                    state = old;
                    state.present = true;
                    state.differences[0] = token.difference;
                }
                state.flags = satellite_flags;

                if (state.order < state.arc_order) {
                    ++state.order;
                    for (int order = 0; order < state.order; ++order) {
                        state.differences[static_cast<std::size_t>(order + 1)] =
                            state.differences[static_cast<std::size_t>(order)] +
                            old.differences[static_cast<std::size_t>(order)];
                    }
                } else {
                    for (int order = 0; order < state.order; ++order) {
                        state.differences[static_cast<std::size_t>(order + 1)] =
                            state.differences[static_cast<std::size_t>(order)] +
                            old.differences[static_cast<std::size_t>(order + 1)];
                    }
                }

                observation_line
                    << format_observation_value(state.differences[static_cast<std::size_t>(state.order)])
                    << (satellite_flags.size() >= (type_index + 1) * 2
                            ? satellite_flags.substr(type_index * 2, 2)
                            : std::string("  "));
            }
            output << trim_right(observation_line.str()) << '\n';
            for (std::size_t type_index = 0; type_index < type_count; ++type_index) {
                current[type_index].flags = satellite_flags;
            }
            previous = std::move(current);
        }
    }
    return output.str();
}

RinexObservationData parse_rinex_observation(const std::filesystem::path& path,
                                             const time::TimeConverter& converter,
                                             bool has_time_window,
                                             std::int64_t start_bdt_seconds,
                                             std::int64_t end_bdt_seconds) {
    const std::string materialized = materialize_observation_text(path);
    std::string rinex_text = materialized;
    if (materialized.starts_with("3.0") && materialized.find("CRINEX VERS") != std::string::npos) {
        rinex_text = decode_crinex(materialized);
    }
    auto lines = split_lines(rinex_text);
    if (lines.empty()) throw std::runtime_error("RINEX OBS file is empty: " + io::path_to_utf8(path));

    RinexObservationData data;
    const std::size_t end = header_end_index(lines, 0);
    parse_header(lines, 0, end, data.header);

    std::size_t index = end + 1;
    while (index < lines.size()) {
        if (!lines[index].starts_with(">")) {
            ++index;
            continue;
        }
        std::istringstream epoch_stream(lines[index].substr(1));
        ObservationEpoch epoch;
        int year = 0;
        int month = 0;
        int day = 0;
        int hour = 0;
        int minute = 0;
        double second = 0.0;
        int satellite_count = 0;
        epoch_stream >> year >> month >> day >> hour >> minute >> second >> epoch.flag >> satellite_count;
        ++index;
        if (!epoch_stream || satellite_count < 0 || satellite_count > 100 ||
            !time::is_valid_date(time::CivilDate{year, month, day})) {
            ++data.malformed_epoch_count;
            continue;
        }
        if (epoch.flag > 1) {
            for (int skip = 0; skip < satellite_count && index < lines.size(); ++skip) ++index;
            ++data.ignored_event_count;
            continue;
        }
        if (epoch.flag == 1) {
            ++data.ignored_event_count;
            continue;
        }

        epoch.time_as_recorded = time::CivilDateTime{time::CivilDate{year, month, day}, hour, minute, second};
        epoch.time_system = data.header.time_system;
        epoch.bdt_seconds = convert_record_time(epoch.time_as_recorded, epoch.time_system, converter);
        if (has_time_window &&
            (epoch.bdt_seconds < start_bdt_seconds || epoch.bdt_seconds > end_bdt_seconds)) {
            for (int skip = 0; skip < satellite_count && index < lines.size(); ++skip) ++index;
            ++data.skipped_outside_window_count;
            continue;
        }

        const std::string& epoch_line = lines[index == 0 ? index : index - 1];
        if (satellite_count > 0 &&
            epoch_line.size() < 41 + static_cast<std::size_t>(satellite_count) * 3) {
            ++data.malformed_epoch_count;
            for (int skip = 0; skip < satellite_count && index < lines.size(); ++skip) ++index;
            continue;
        }

        std::vector<std::string> prns;
        prns.reserve(static_cast<std::size_t>(satellite_count));
        for (int sat = 0; sat < satellite_count; ++sat) {
            prns.push_back(field(epoch_line, 41 + static_cast<std::size_t>(sat) * 3, 3));
        }

        epoch.satellites.reserve(static_cast<std::size_t>(satellite_count));
        for (int sat = 0; sat < satellite_count && index < lines.size(); ++sat) {
            const std::string& line = lines[index++];
            if (line.starts_with(">")) {
                ++data.malformed_epoch_count;
                --index;
                break;
            }
            const std::string& prn = prns[static_cast<std::size_t>(sat)];
            const char system = prn.empty() ? ' ' : prn[0];
            const auto type_it = data.header.obs_types.find(system);
            if (type_it == data.header.obs_types.end()) continue;
            SatelliteObservation satellite;
            satellite.prn = prn;
            satellite.values.reserve(type_it->second.size());
            for (std::size_t type_index = 0; type_index < type_it->second.size(); ++type_index) {
                ObservationValue value;
                const std::size_t offset = 3 + type_index * 16;
                if (offset < line.size() && !trim(field(line, offset, 14)).empty()) {
                    try {
                        value.value = parse_number(field(line, offset, 14), "RINEX OBS value");
                        value.present = true;
                        value.lli = offset + 14 < line.size() ? line[offset + 14] : ' ';
                        value.ssi = offset + 15 < line.size() ? line[offset + 15] : ' ';
                    } catch (const std::exception&) {
                        value = ObservationValue{};
                    }
                }
                satellite.values.push_back(value);
            }
            epoch.satellites.push_back(std::move(satellite));
        }
        data.epochs.push_back(std::move(epoch));
    }
    return data;
}

const ObservationValue* find_observation(const RinexObservationData& data,
                                         const SatelliteObservation& satellite,
                                         const std::string& observation_type) {
    if (satellite.prn.empty()) return nullptr;
    const auto types_it = data.header.obs_types.find(satellite.prn[0]);
    if (types_it == data.header.obs_types.end()) return nullptr;
    const auto& types = types_it->second;
    const auto value_it = std::find(types.begin(), types.end(), observation_type);
    if (value_it == types.end()) return nullptr;
    const std::size_t index = static_cast<std::size_t>(std::distance(types.begin(), value_it));
    if (index >= satellite.values.size() || !satellite.values[index].present) return nullptr;
    return &satellite.values[index];
}

}  // namespace sis_eval::observation
