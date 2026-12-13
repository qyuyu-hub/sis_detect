#include "sis_eval/config.hpp"
#include "sis_eval/file_util.hpp"
#include "sis_eval/logger.hpp"
#include "sis_eval/module3.hpp"
#include "test_framework.hpp"

#include <filesystem>

using namespace sis_eval;

TEST_CASE(module3_station_catalog_selection_and_observation_download) {
    std::filesystem::remove_all("build/test_module3");
    const auto manifest_dir = std::filesystem::path("build/test_module3/manifests");
    io::ensure_directory(manifest_dir);
    std::filesystem::copy_file("tests/fixtures/module3/manifests/2024-007.json", manifest_dir / "2024-007.json");
    const auto config = config::load_config("tests/fixtures/config_module3_local.yaml");
    logging::Logger logger(logging::Level::Error);
    const auto result = app::run_module3_station_stage(config, "tests/fixtures/config_module3_local.yaml", logger);
    REQUIRE(result.success);
    REQUIRE(result.selected_stations.size() == 3);
    REQUIRE(result.observations.size() == 3);
    REQUIRE(result.downloaded_count == 3);
    REQUIRE(result.failed_count == 0);
    REQUIRE(result.catalog_station_count == 4);
    REQUIRE(result.bds_station_count == 3);
    REQUIRE(result.visible_station_count == 3);
    REQUIRE(result.observation_available_count == 3);
    REQUIRE(result.fault_window_count == 1);
    REQUIRE(result.fault_epoch_count == 2);
    REQUIRE(std::filesystem::exists(result.station_catalog_path));
    REQUIRE(std::filesystem::exists(result.station_catalog_metadata_path));
    REQUIRE(std::filesystem::exists(result.fault_windows_path));
    REQUIRE(std::filesystem::exists(result.selection_path));
    const std::string selection_csv = io::read_text(result.selection_path);
    REQUIRE(selection_csv.find("fault_window_id,fault_window_start_utc") == 0);
    REQUIRE(selection_csv.find("selected; fault_window=1") != std::string::npos);
    REQUIRE(std::filesystem::exists(result.station_manifest_path));
    for (const auto& item : result.observations) {
        REQUIRE(item.valid);
        REQUIRE(std::filesystem::exists(item.local_path));
        REQUIRE(io::is_gzip(item.local_path));
        REQUIRE(item.sha256.size() == 64);
    }
}

TEST_CASE(module3_skips_station_validation_when_no_fault_window_exists) {
    std::filesystem::remove_all("build/test_module3_no_anomaly");
    auto config = config::load_config("tests/fixtures/config_module3_local.yaml");
    config.output.orbit_diff_dir = "tests/fixtures/module3/no_anomaly";
    config.storage.station_dir = "build/test_module3_no_anomaly/data/metadata/stations";
    config.storage.manifest_dir = "build/test_module3_no_anomaly/manifests";
    config.storage.observation_dir = "build/test_module3_no_anomaly/data/raw/observations";
    config.storage.output_dir = "build/test_module3_no_anomaly/output";
    config.output.station_selection_dir = "build/test_module3_no_anomaly/output/station_selection";

    logging::Logger logger(logging::Level::Error);
    const auto result = app::run_module3_station_stage(config, "tests/fixtures/config_module3_local.yaml", logger);
    REQUIRE(result.success);
    REQUIRE(result.fault_window_count == 0);
    REQUIRE(result.fault_epoch_count == 0);
    REQUIRE(result.selected_stations.empty());
    REQUIRE(result.observations.empty());
    REQUIRE(std::filesystem::exists(result.fault_windows_path));
    REQUIRE(std::filesystem::exists(result.selection_path));
    REQUIRE(std::filesystem::exists(result.station_manifest_path));
}

TEST_CASE(module3_skips_geometrically_ranked_stations_without_observation_files) {
    std::filesystem::remove_all("build/test_module3_sparse");
    const auto manifest_dir = std::filesystem::path("build/test_module3_sparse/manifests");
    const auto obs_dir = std::filesystem::path("build/test_module3_sparse/obs");
    io::ensure_directory(manifest_dir);
    io::ensure_directory(obs_dir);
    std::filesystem::copy_file("tests/fixtures/module3/manifests/2024-007.json", manifest_dir / "2024-007.json");
    std::filesystem::copy_file("tests/fixtures/module3/obs/101.crx.gz", obs_dir / "201.crx.gz");
    std::filesystem::copy_file("tests/fixtures/module3/obs/102.crx.gz", obs_dir / "202.crx.gz");

    io::write_text("build/test_module3_sparse/sites.config.js", R"JS(window['sitesConfigs'] = [
 {stationname:"ATOP00AAA",latitude:"0.0",longitude:"-15.0",height:"0.0",receivername:"TEST RX",receiversatellitesystem:"BDS",antennaname:"TEST ANT"},
 {stationname:"ZTOP00AAA",latitude:"0.0",longitude:"5.0",height:"0.0",receivername:"TEST RX",receiversatellitesystem:"BDS",antennaname:"TEST ANT"}
];)JS");
    io::write_text("build/test_module3_sparse/obs_catalog.json", R"JSON({"rows":[
 {"id":201,"filename":"ATOP00AAA_R_20240070000_01D_30S_MO.crx.gz","size":100,"year":2024},
 {"id":202,"filename":"ZTOP00AAA_R_20240070000_01D_30S_MO.crx.gz","size":100,"year":2024}
],"total":2,"size":2,"result_code":0,"result_message":""})JSON");

    auto config = config::load_config("tests/fixtures/config_module3_local.yaml");
    config.station.list_url = "file:build/test_module3_sparse/sites.config.js";
    config.station.observation_index_url = "file:build/test_module3_sparse/obs_catalog.json";
    config.station.min_station_count = 2;
    config.station.max_station_count = 2;
    config.download.download_url_template = "file:build/test_module3_sparse/obs/{id}.crx.gz";
    config.storage.observation_dir = "build/test_module3_sparse/data/raw/observations";
    config.storage.station_dir = "build/test_module3_sparse/data/metadata/stations";
    config.storage.manifest_dir = manifest_dir;
    config.output.station_selection_dir = "build/test_module3_sparse/output/station_selection";

    logging::Logger logger(logging::Level::Error);
    const auto result = app::run_module3_station_stage(config, "tests/fixtures/config_module3_local.yaml", logger);
    REQUIRE(result.success);
    REQUIRE(result.selected_stations.size() == 2);
    REQUIRE(result.observations.size() == 2);
    REQUIRE(result.downloaded_count == 2);
    REQUIRE(result.failed_count == 0);
    REQUIRE(result.selected_stations.front().station.id == "ZTOP00AAA");
    REQUIRE(result.selected_stations.back().station.id == "ATOP00AAA");
}
