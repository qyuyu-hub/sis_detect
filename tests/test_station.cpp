#include "sis_eval/config.hpp"
#include "sis_eval/file_util.hpp"
#include "sis_eval/http_client.hpp"
#include "sis_eval/station.hpp"
#include "test_framework.hpp"

#include <algorithm>
#include <cmath>

using namespace sis_eval;

TEST_CASE(station_catalog_parses_coordinates_and_bds_capability) {
    const auto stations = station::parse_station_catalog_js(
        io::read_text("tests/fixtures/module3/sites.config.js"));
    REQUIRE(stations.size() == 4);
    REQUIRE(stations.front().id == "NONE00AAA");
    REQUIRE(!stations.front().supports_bds);
    const auto bds = std::find_if(stations.begin(), stations.end(), [](const auto& item) {
        return item.id == "SITE100AAA";
    });
    REQUIRE(bds != stations.end());
    REQUIRE(bds->supports_bds);
    REQUIRE(std::abs(bds->latitude_deg) < 1e-12);
    REQUIRE(std::abs(bds->longitude_deg) < 1e-12);
}

TEST_CASE(station_visibility_and_selection_are_deterministic) {
    const auto config = config::load_config("tests/fixtures/config_module3_local.yaml");
    const auto converter = config::make_time_converter(config.time);
    const auto stations = station::parse_station_catalog_js(
        io::read_text("tests/fixtures/module3/sites.config.js"));
    std::vector<ephemeris::Sp3Sample> samples;
    for (const int sow : {300, 600, 900}) {
        ephemeris::Sp3Sample sample;
        sample.gpst_week = 2296;
        sample.gpst_sow = static_cast<double>(sow);
        sample.bdt_seconds = converter.bdt_seconds_from_gpst_week_sow(time::WeekSecond{2296, static_cast<double>(sow)});
        sample.position_m = coordinates::Vec3{26'560'000.0, 0.0, 0.0};
        samples.push_back(sample);
    }
    const auto visibility = station::evaluate_visibility(
        stations, samples, converter, config.date.utc_date, 0.0);
    const auto selected = station::select_stations(visibility, 3, 3);
    REQUIRE(selected.size() == 3);
    REQUIRE(selected.front().station.id == "SITE100AAA");
    REQUIRE(selected.front().visible_duration_s == 900.0);
}

TEST_CASE(station_observation_cache_rejects_corrupt_gzip) {
    std::filesystem::remove_all("build/test_station_cache");
    auto config = config::load_config("tests/fixtures/config_module3_local.yaml");
    config.storage.observation_dir = "build/test_station_cache/data/raw/observations";
    station::ObservationCandidate candidate;
    candidate.station.id = "SITE100AAA";
    candidate.id = 101;
    candidate.year = 2024;
    candidate.filename = "SITE100AAA_R_20240070000_01D_30S_MO.crx.gz";
    const auto cached = config.storage.observation_dir / "2024" / "007" / candidate.station.id / candidate.filename;
    io::ensure_directory(cached.parent_path());
    io::write_text(cached, "not a gzip file");

    const net::HttpClient http(config.source);
    const auto result = station::download_observation(config, http, candidate, config.date.utc_date);
    REQUIRE(!result.valid);
    REQUIRE(result.cache_hit);
    REQUIRE(result.status == "failed");
    REQUIRE(result.error.find("not gzip") != std::string::npos);
}

