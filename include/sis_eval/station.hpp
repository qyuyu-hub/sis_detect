#pragma once

#include "sis_eval/config.hpp"
#include "sis_eval/http_client.hpp"
#include "sis_eval/sp3.hpp"
#include "sis_eval/time.hpp"

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace sis_eval::station {

struct Station {
    std::string id;
    std::string name;
    double latitude_deg = 0.0;
    double longitude_deg = 0.0;
    double height_m = 0.0;
    std::string receiver_name;
    std::string satellite_systems;
    std::string antenna_name;
    bool supports_bds = false;
};

struct VisibilityStats {
    Station station;
    bool eligible = false;
    std::string reason;
    std::int64_t visible_start_bdt = 0;
    std::int64_t visible_end_bdt = 0;
    double visible_duration_s = 0.0;
    double min_elevation_deg = 0.0;
    double max_elevation_deg = 0.0;
    double mean_elevation_deg = 0.0;
    double azimuth_span_deg = 0.0;
    int visible_epochs = 0;
};

struct ObservationCandidate {
    Station station;
    std::int64_t id = 0;
    int year = 0;
    std::string filename;
    std::uint64_t reported_size = 0;
};

struct ObservationDownload {
    ObservationCandidate candidate;
    std::filesystem::path local_path;
    std::string download_url;
    std::string status = "failed";
    std::string error;
    std::string sha256;
    std::uint64_t bytes = 0;
    bool cache_hit = false;
    bool valid = false;
};

struct StationCatalog {
    std::string source_url;
    std::string retrieved_at_utc;
    std::string raw_text;
    std::vector<Station> stations;
};

[[nodiscard]] std::vector<Station> parse_station_catalog_js(const std::string& text);
[[nodiscard]] StationCatalog fetch_station_catalog(const net::HttpClient& http, const std::string& url);

[[nodiscard]] std::vector<VisibilityStats> evaluate_visibility(
    const std::vector<Station>& stations, const std::vector<ephemeris::Sp3Sample>& samples,
    const time::TimeConverter& converter, const time::CivilDate& utc_date, double min_elevation_deg);

[[nodiscard]] std::vector<VisibilityStats> rank_visible_stations(
    const std::vector<VisibilityStats>& visibility);

[[nodiscard]] std::vector<VisibilityStats> select_stations(const std::vector<VisibilityStats>& visibility,
                                                            int min_count, int max_count);

[[nodiscard]] std::vector<ObservationCandidate> fetch_observation_candidates(
    const net::HttpClient& http, const std::string& index_url,
    const std::vector<VisibilityStats>& selected, const time::CivilDate& date,
    const std::string& file_type);

[[nodiscard]] ObservationDownload download_observation(const config::Config& config,
                                                        const net::HttpClient& http,
                                                        const ObservationCandidate& candidate,
                                                        const time::CivilDate& date);

}  // namespace sis_eval::station
