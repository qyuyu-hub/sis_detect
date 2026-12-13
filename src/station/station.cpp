#include "sis_eval/station.hpp"

#include "sis_eval/coordinates.hpp"
#include "sis_eval/file_util.hpp"
#include "sis_eval/json.hpp"

#include <algorithm>
#include <cmath>
#include <cctype>
#include <iomanip>
#include <map>
#include <regex>
#include <sstream>
#include <stdexcept>

namespace sis_eval::station {
namespace {

std::string lower(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(),
                   [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    return value;
}

std::string replace_all(std::string value, std::string_view from, std::string_view to) {
    std::size_t position = 0;
    while ((position = value.find(from, position)) != std::string::npos) {
        value.replace(position, from.size(), to);
        position += to.size();
    }
    return value;
}

}  // namespace

std::vector<Station> parse_station_catalog_js(const std::string& text) {
    static const std::regex station_pattern(
        R"STATION(\{\s*stationname\s*:\s*"([^"]+)"\s*,\s*latitude\s*:\s*"([^"]+)"\s*,\s*longitude\s*:\s*"([^"]+)"\s*,\s*height\s*:\s*"([^"]+)"\s*,\s*receivername\s*:\s*"([^"]*)"\s*,\s*receiversatellitesystem\s*:\s*"([^"]*)"\s*,\s*antennaname\s*:\s*"([^"]*)"\s*\})STATION",
        std::regex::icase);
    std::vector<Station> stations;
    for (std::sregex_iterator it(text.begin(), text.end(), station_pattern), end; it != end; ++it) {
        Station station;
        station.id = (*it)[1].str();
        station.name = station.id;
        station.latitude_deg = std::stod((*it)[2].str());
        station.longitude_deg = std::stod((*it)[3].str());
        station.height_m = std::stod((*it)[4].str());
        station.receiver_name = (*it)[5].str();
        station.satellite_systems = (*it)[6].str();
        station.antenna_name = (*it)[7].str();
        station.supports_bds = lower(station.satellite_systems).find("bds") != std::string::npos;
        stations.push_back(std::move(station));
    }
    std::sort(stations.begin(), stations.end(), [](const Station& left, const Station& right) {
        return left.id < right.id;
    });
    return stations;
}

StationCatalog fetch_station_catalog(const net::HttpClient& http, const std::string& url) {
    if (url.empty()) throw std::runtime_error("station.list_url is empty");
    const auto response = http.get(url);
    if (!response.ok) throw std::runtime_error("station catalog request failed for " + url + ": " + response.error);
    const std::string body(response.body.begin(), response.body.end());
    auto stations = parse_station_catalog_js(body);
    if (stations.empty()) throw std::runtime_error("station catalog contained no stations");
    return StationCatalog{url, time::now_utc_iso8601(), body, std::move(stations)};
}

std::vector<VisibilityStats> evaluate_visibility(
    const std::vector<Station>& stations, const std::vector<ephemeris::Sp3Sample>& samples,
    const time::TimeConverter& converter, const time::CivilDate& utc_date, double min_elevation_deg) {
    std::vector<VisibilityStats> results;
    results.reserve(stations.size());

    double interval_s = 0.0;
    if (samples.size() >= 2) {
        std::vector<double> gaps;
        for (std::size_t i = 1; i < samples.size(); ++i) {
            gaps.push_back(static_cast<double>(samples[i].bdt_seconds - samples[i - 1].bdt_seconds));
        }
        std::sort(gaps.begin(), gaps.end());
        interval_s = gaps[gaps.size() / 2];
    }

    for (const auto& station : stations) {
        VisibilityStats stats;
        stats.station = station;
        try {
            const coordinates::Geodetic geodetic{station.latitude_deg, station.longitude_deg, station.height_m};
            const coordinates::Vec3 receiver = coordinates::geodetic_to_ecef(geodetic);
            std::vector<double> azimuths;
            std::vector<double> elevations;
            std::int64_t first_visible = 0;
            std::int64_t last_visible = 0;
            for (const auto& sample : samples) {
                const time::CivilDateTime utc = converter.utc_from_bdt_seconds(sample.bdt_seconds);
                if (time::format_date(utc.date) != time::format_date(utc_date)) continue;
                const auto observation = coordinates::azimuth_elevation(sample.position_m, receiver, geodetic);
                if (observation.elevation_deg < min_elevation_deg) continue;
                if (azimuths.empty()) first_visible = sample.bdt_seconds;
                last_visible = sample.bdt_seconds;
                azimuths.push_back(observation.azimuth_deg);
                elevations.push_back(observation.elevation_deg);
            }
            if (azimuths.empty()) {
                stats.reason = "no epochs above minimum elevation";
                results.push_back(std::move(stats));
                continue;
            }
            stats.visible_epochs = static_cast<int>(azimuths.size());
            stats.visible_start_bdt = first_visible;
            stats.visible_end_bdt = last_visible;
            stats.visible_duration_s = static_cast<double>(last_visible - first_visible + std::llround(interval_s));
            stats.min_elevation_deg = *std::min_element(elevations.begin(), elevations.end());
            stats.max_elevation_deg = *std::max_element(elevations.begin(), elevations.end());
            double elevation_sum = 0.0;
            for (const double value : elevations) elevation_sum += value;
            stats.mean_elevation_deg = elevation_sum / static_cast<double>(elevations.size());

            std::sort(azimuths.begin(), azimuths.end());
            double largest_gap = 0.0;
            for (std::size_t i = 1; i < azimuths.size(); ++i) {
                largest_gap = std::max(largest_gap, azimuths[i] - azimuths[i - 1]);
            }
            if (azimuths.size() > 1) {
                largest_gap = std::max(largest_gap, azimuths.front() + 360.0 - azimuths.back());
            }
            stats.azimuth_span_deg = 360.0 - largest_gap;
            stats.eligible = true;
            stats.reason = "visible above elevation mask";
        } catch (const std::exception& error) {
            stats.reason = error.what();
        }
        results.push_back(std::move(stats));
    }
    return results;
}

std::vector<VisibilityStats> rank_visible_stations(const std::vector<VisibilityStats>& visibility) {
    std::vector<VisibilityStats> candidates;
    for (const auto& item : visibility) {
        if (item.eligible) candidates.push_back(item);
    }
    std::sort(candidates.begin(), candidates.end(), [](const VisibilityStats& left, const VisibilityStats& right) {
        if (left.visible_duration_s != right.visible_duration_s) return left.visible_duration_s > right.visible_duration_s;
        if (left.min_elevation_deg != right.min_elevation_deg) return left.min_elevation_deg > right.min_elevation_deg;
        if (left.azimuth_span_deg != right.azimuth_span_deg) return left.azimuth_span_deg > right.azimuth_span_deg;
        return left.station.id < right.station.id;
    });
    for (std::size_t i = 0; i < candidates.size(); ++i) {
        candidates[i].reason = "visible above elevation mask; geometric_rank=" + std::to_string(i + 1);
    }
    return candidates;
}

std::vector<VisibilityStats> select_stations(const std::vector<VisibilityStats>& visibility,
                                              int min_count, int max_count) {
    auto candidates = rank_visible_stations(visibility);
    if (static_cast<int>(candidates.size()) > max_count) candidates.resize(static_cast<std::size_t>(max_count));
    if (static_cast<int>(candidates.size()) < min_count) {
        throw std::runtime_error("insufficient visible BDS stations: found " + std::to_string(candidates.size()) +
                                 ", required " + std::to_string(min_count));
    }
    for (std::size_t i = 0; i < candidates.size(); ++i) {
        candidates[i].reason = "selected; rank=" + std::to_string(i + 1);
    }
    return candidates;
}

std::vector<ObservationCandidate> fetch_observation_candidates(
    const net::HttpClient& http, const std::string& index_url,
    const std::vector<VisibilityStats>& stations, const time::CivilDate& date,
    const std::string& file_type) {
    if (index_url.empty()) throw std::runtime_error("station.observation_index_url is empty");
    constexpr std::size_t batch_size = 100;
    constexpr int page_limit = 1000;
    std::map<std::string, ObservationCandidate> best;

    for (std::size_t offset = 0; offset < stations.size(); offset += batch_size) {
        const std::size_t count = std::min(batch_size, stations.size() - offset);
        for (int page_start = 0;;) {
            std::ostringstream payload;
            payload << "{\"data\":{\"type\":\"obs\",\"site\":[";
            for (std::size_t i = 0; i < count; ++i) {
                if (i != 0) payload << ',';
                payload << '"' << stations[offset + i].station.id << '"';
            }
            payload << "],\"gs\":\"" << file_type << "\",\"filename\":\"\",\"start_time\":\""
                    << time::format_date(date) << "\",\"end_time\":\"" << time::format_date(date)
                    << "\"},\"start\":" << page_start << ",\"limit\":" << page_limit << '}';
            const auto response = http.post_json(index_url, payload.str());
            if (!response.ok) throw std::runtime_error("observation catalog request failed: " + response.error);
            const std::string body(response.body.begin(), response.body.end());
            const json::Value root = json::parse(body);
            if (root.require("result_code", "observation catalog").as_int64("result_code") != 0) {
                const auto* message = root.find("result_message");
                throw std::runtime_error("observation catalog returned error: " +
                                         (message ? message->as_string("result_message") : std::string("unknown")));
            }
            const auto& rows = root.require("rows", "observation catalog").as_array("rows");
            if (rows.empty()) break;
            for (const auto& row : rows) {
                const std::string filename = row.require("filename", "observation row").as_string("filename");
                const std::int64_t id = row.find("id") != nullptr ? row.find("id")->as_int64("id") : 0;
                const int year = row.find("year") != nullptr
                                     ? static_cast<int>(row.find("year")->as_int64("year"))
                                     : date.year;
                const std::uint64_t size = row.find("size") != nullptr
                                               ? static_cast<std::uint64_t>(row.find("size")->as_int64("size"))
                                               : 0;
                for (std::size_t i = 0; i < count; ++i) {
                    const auto& item = stations[offset + i];
                    if (!filename.starts_with(item.station.id)) continue;
                    ObservationCandidate candidate{item.station, id, year, filename, size};
                    auto it = best.find(item.station.id);
                    if (it == best.end() || candidate.id > it->second.id) best[item.station.id] = candidate;
                }
            }

            const auto* total_value = root.find("total");
            const std::int64_t total = total_value != nullptr ? total_value->as_int64("total") : -1;
            const int returned = static_cast<int>(rows.size());
            if (total >= 0) {
                if (page_start + returned >= total) break;
            } else if (returned < page_limit) {
                break;
            }
            page_start += returned;
        }
    }
    std::vector<ObservationCandidate> candidates;
    for (const auto& item : stations) {
        const auto it = best.find(item.station.id);
        if (it != best.end()) candidates.push_back(it->second);
    }
    return candidates;
}

ObservationDownload download_observation(const config::Config& config, const net::HttpClient& http,
                                           const ObservationCandidate& candidate, const time::CivilDate& date) {
    ObservationDownload result;
    result.candidate = candidate;
    try {
        const std::string filename = io::sanitize_filename(candidate.filename);
        std::ostringstream doy;
        doy << std::setfill('0') << std::setw(3) << time::day_of_year(date);
        result.local_path = config.storage.observation_dir / std::to_string(date.year) / doy.str() / candidate.station.id /
                            filename;
        const std::string template_url = replace_all(replace_all(config.download.download_url_template, "{id}",
                                                                    std::to_string(candidate.id)),
                                                        "{year}", std::to_string(candidate.year));
        result.download_url = net::HttpClient::resolve_url(config.source.base_url, template_url);

        if (std::filesystem::exists(result.local_path)) {
            result.cache_hit = true;
            if (!std::filesystem::is_regular_file(result.local_path)) {
                result.error = "cached observation path is not a regular file";
                return result;
            }
            result.bytes = io::file_size(result.local_path);
            if (result.bytes == 0) {
                result.error = "cached observation file is empty";
                return result;
            }
            if (lower(filename).ends_with(".gz") && !io::is_gzip(result.local_path)) {
                result.error = "cached observation file is not gzip";
                return result;
            }
            result.valid = true;
            result.status = "cache_hit";
            result.sha256 = io::sha256_hex(result.local_path);
            return result;
        }

        io::ensure_directory(result.local_path.parent_path());
        const auto part = result.local_path.string() + ".part";
        const auto transfer = http.download_to_file(result.download_url, part);
        if (!transfer.ok) {
            result.error = transfer.error;
            std::error_code error;
            std::filesystem::remove(part, error);
            return result;
        }
        result.bytes = io::file_size(part);
        if (result.bytes == 0) {
            result.error = "downloaded observation file is empty";
            std::error_code error;
            std::filesystem::remove(part, error);
            return result;
        }
        if (lower(filename).ends_with(".gz") && !io::is_gzip(part)) {
            result.error = "downloaded observation file is not gzip";
            std::error_code error;
            std::filesystem::remove(part, error);
            return result;
        }
        result.sha256 = io::sha256_hex(part);
        io::replace_file(part, result.local_path);
        result.valid = true;
        result.status = "success";
    } catch (const std::exception& error) {
        result.error = error.what();
        result.status = "failed";
        result.valid = false;
    }
    return result;
}

}  // namespace sis_eval::station


