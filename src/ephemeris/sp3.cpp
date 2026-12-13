#include "sis_eval/sp3.hpp"

#include "sis_eval/file_util.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <regex>
#include <sstream>
#include <stdexcept>

namespace sis_eval::ephemeris {
namespace {

std::vector<std::string> split_tokens(const std::string& line) {
    std::istringstream stream(line);
    std::vector<std::string> tokens;
    std::string token;
    while (stream >> token) tokens.push_back(token);
    return tokens;
}

double token_double(const std::vector<std::string>& tokens, std::size_t index, const std::string& context) {
    if (index >= tokens.size()) throw std::runtime_error(context + ": missing numeric token");
    std::size_t consumed = 0;
    const double value = std::stod(tokens[index], &consumed);
    if (consumed != tokens[index].size() || !std::isfinite(value)) {
        throw std::runtime_error(context + ": invalid numeric token");
    }
    return value;
}

}  // namespace

Sp3Data parse_sp3(const std::filesystem::path& path, const time::TimeConverter& converter) {
    const std::string text = io::read_text(path);
    std::istringstream stream(text);
    std::vector<std::string> lines;
    std::string line;
    while (std::getline(stream, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        lines.push_back(line);
    }
    if (lines.empty()) throw std::runtime_error("SP3 file is empty: " + io::path_to_utf8(path));

    Sp3Data data;
    data.version = lines.front().size() > 1 ? lines.front()[1] : '?';
    if (data.version != 'a' && data.version != 'b' && data.version != 'c' && data.version != 'd') {
        throw std::runtime_error("unsupported SP3 version in " + io::path_to_utf8(path));
    }

    static const std::regex frame_pattern(R"((IGS[0-9]{2}|IGb[0-9]{2}|ITRF[0-9]{2,4}|WGS84))",
                                          std::regex::icase);
    std::smatch frame_match;
    const std::string header_scan = lines.front() + " " + (lines.size() > 1 ? lines[1] : std::string{});
    if (std::regex_search(header_scan, frame_match, frame_pattern)) {
        data.coordinate_frame = frame_match[1].str();
    }

    bool found_header = false;
    std::int64_t current_bdt = 0;
    double current_sow = 0.0;
    int current_week = 0;
    for (std::size_t index = 0; index < lines.size(); ++index) {
        const std::string& current = lines[index];
        if (current.starts_with("##")) {
            const auto tokens = split_tokens(current);
            if (tokens.size() < 4) throw std::runtime_error("invalid SP3 '##' header");
            data.week = static_cast<int>(std::llround(token_double(tokens, 1, "SP3 week")));
            data.first_sow = token_double(tokens, 2, "SP3 first SOW");
            data.interval_s = token_double(tokens, 3, "SP3 interval");
            found_header = true;
            continue;
        }
        if (!found_header) continue;
        if (current.starts_with("*")) {
            const auto tokens = split_tokens(current);
            if (tokens.size() < 7) throw std::runtime_error("invalid SP3 epoch line");
            // Epoch labels carry the full calendar date, so derive GPST week/seconds-of-week from the
            // label instead of assuming the file starts at the week boundary (## first_sow may be > 0,
            // and _02D_/_07D_ products cross day and week boundaries).
            const int year = static_cast<int>(std::llround(token_double(tokens, 1, "SP3 year")));
            const int month = static_cast<int>(std::llround(token_double(tokens, 2, "SP3 month")));
            const int day = static_cast<int>(std::llround(token_double(tokens, 3, "SP3 day")));
            const int hour = static_cast<int>(std::llround(token_double(tokens, 4, "SP3 hour")));
            const int minute = static_cast<int>(std::llround(token_double(tokens, 5, "SP3 minute")));
            const double second = token_double(tokens, 6, "SP3 second");
            const time::CivilDate date{year, month, day};
            if (!time::is_valid_date(date) || hour < 0 || hour > 23 || minute < 0 || minute > 59 ||
                second < 0.0 || second >= 61.0) {
                throw std::runtime_error("invalid SP3 epoch labels in " + io::path_to_utf8(path));
            }
            const time::CivilDateTime label{date, hour, minute, second};
            const time::CivilDateTime gpst_epoch{time::CivilDate{1980, 1, 6}, 0, 0, 0.0};
            const std::int64_t absolute = time::unix_seconds_utc(label) - time::unix_seconds_utc(gpst_epoch);
            if (absolute < 0) throw std::runtime_error("SP3 epoch is before the GPS epoch");
            current_week = static_cast<int>(absolute / 604800);
            current_sow = static_cast<double>(absolute - static_cast<std::int64_t>(current_week) * 604800);
            current_bdt = converter.bdt_seconds_from_gpst_week_sow(time::WeekSecond{current_week, current_sow});
            continue;
        }
        if (current.size() < 5 || current[0] != 'P' || !std::isalpha(static_cast<unsigned char>(current[1])) ||
            !std::isdigit(static_cast<unsigned char>(current[2])) ||
            !std::isdigit(static_cast<unsigned char>(current[3]))) {
            continue;
        }
        const auto tokens = split_tokens(current);
        if (tokens.size() < 5) continue;
        const std::string prn = current.substr(1, 3);
        if (prn[0] != 'C') continue;
        const double x_km = token_double(tokens, 1, "SP3 x");
        const double y_km = token_double(tokens, 2, "SP3 y");
        const double z_km = token_double(tokens, 3, "SP3 z");
        if (x_km == 0.0 && y_km == 0.0 && z_km == 0.0) continue;
        const double clock_us = token_double(tokens, 4, "SP3 clock");
        Sp3Sample sample;
        sample.bdt_seconds = current_bdt;
        sample.gpst_week = current_week;
        sample.gpst_sow = current_sow;
        sample.position_m = coordinates::Vec3{x_km * 1000.0, y_km * 1000.0, z_km * 1000.0};
        sample.clock_us = clock_us;
        data.satellites[prn].push_back(sample);
    }
    if (!found_header || data.week <= 0) {
        throw std::runtime_error("SP3 '##' header not found in " + io::path_to_utf8(path));
    }
    for (auto& [prn, samples] : data.satellites) {
        (void)prn;
        std::sort(samples.begin(), samples.end(), [](const Sp3Sample& left, const Sp3Sample& right) {
            return left.bdt_seconds < right.bdt_seconds;
        });
    }
    return data;
}

InterpolationResult interpolate_sp3_lagrange(const std::vector<Sp3Sample>& samples,
                                              std::int64_t target_bdt_seconds, int order, double max_gap_s) {
    InterpolationResult result;
    if (samples.size() < 4) {
        result.error = "SP3 satellite has fewer than 4 samples";
        return result;
    }
    if (target_bdt_seconds < samples.front().bdt_seconds || target_bdt_seconds > samples.back().bdt_seconds) {
        result.error = "target time is outside SP3 coverage";
        return result;
    }
    const int requested = std::max(4, order);
    const int count = std::min<int>(requested, static_cast<int>(samples.size()));
    const auto upper = std::lower_bound(samples.begin(), samples.end(), target_bdt_seconds,
                                        [](const Sp3Sample& sample, std::int64_t target) {
                                            return sample.bdt_seconds < target;
                                        });
    int upper_index = static_cast<int>(upper - samples.begin());
    if (upper_index >= static_cast<int>(samples.size())) upper_index = static_cast<int>(samples.size()) - 1;
    int start = upper_index - count / 2;
    start = std::clamp(start, 0, static_cast<int>(samples.size()) - count);

    for (int i = 1; i < count; ++i) {
        const double gap = static_cast<double>(samples[static_cast<std::size_t>(start + i)].bdt_seconds -
                                               samples[static_cast<std::size_t>(start + i - 1)].bdt_seconds);
        result.max_gap_s = std::max(result.max_gap_s, gap);
        if (gap <= 0.0 || gap > max_gap_s) {
            result.error = "SP3 interpolation node gap exceeds configured maximum";
            return result;
        }
    }

    coordinates::Vec3 position;
    coordinates::Vec3 velocity;
    for (int i = 0; i < count; ++i) {
        const std::size_t sample_index = static_cast<std::size_t>(start + i);
        const double xi = static_cast<double>(samples[sample_index].bdt_seconds - target_bdt_seconds);
        double value = 1.0;
        double derivative = 0.0;
        for (int j = 0; j < count; ++j) {
            if (i == j) continue;
            const std::size_t other_index = static_cast<std::size_t>(start + j);
            const double xj = static_cast<double>(samples[other_index].bdt_seconds - target_bdt_seconds);
            const double denominator = xi - xj;
            if (denominator == 0.0) {
                result.error = "duplicate SP3 epoch in interpolation window";
                return result;
            }
            const double factor = (-xj) / denominator;
            const double factor_derivative = 1.0 / denominator;
            const double next_value = value * factor;
            derivative = derivative * factor + value * factor_derivative;
            value = next_value;
        }
        position = position + samples[sample_index].position_m * value;
        velocity = velocity + samples[sample_index].position_m * derivative;
    }
    result.valid = true;
    result.position_m = position;
    result.velocity_mps = velocity;
    return result;
}

}  // namespace sis_eval::ephemeris

