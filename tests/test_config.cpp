#include "sis_eval/config.hpp"
#include "sis_eval/file_util.hpp"
#include "sis_eval/time.hpp"
#include "sis_eval/yaml.hpp"
#include "test_framework.hpp"

#include <filesystem>
#include <string>

using namespace sis_eval;

TEST_CASE(config_loads_repository_config) {
    const auto config = config::load_config("config/config.yaml");
    REQUIRE(config.project.module == "batch");
    REQUIRE(time::is_valid_date(config.date.utc_date));
    REQUIRE(config.source.concurrency == 4);
    REQUIRE(config.storage.manifest_dir == std::filesystem::path("data/manifests"));
    REQUIRE(config.time.leap_seconds_table.at("2017-01-01") == 37);
    REQUIRE(config.coordinates.helmert_params.size() == 7);
    REQUIRE(config.batch.has_range);
    REQUIRE(config.batch.download == "auto");
    REQUIRE(config.batch.db_prefix == "bds_suspected_faults");
    REQUIRE(config.download.precise.include_clock);
}

TEST_CASE(annual_configs_load_with_expected_batch_ranges) {
    struct ExpectedConfig {
        const char* path;
        int year;
    };
    const ExpectedConfig expected[] = {
        {"config/config_2022.yaml", 2022},
        {"config/config_2025.yaml", 2025},
    };

    for (const auto& item : expected) {
        const auto config = config::load_config(item.path);
        REQUIRE(config.project.module == "batch");
        REQUIRE(config.batch.has_range);
        REQUIRE(config.batch.start_date.year == item.year);
        REQUIRE(config.batch.start_date.month == 1);
        REQUIRE(config.batch.start_date.day == 1);
        REQUIRE(config.batch.end_date.year == item.year);
        REQUIRE(config.batch.end_date.month == 12);
        REQUIRE(config.batch.end_date.day == 31);
        REQUIRE(!config.batch.download_clock);
        REQUIRE(config.batch.station_stage == false);
    }
}

TEST_CASE(spp_fault_db_2025_config_loads_expected_inputs) {
    const auto config = config::load_config("config/spp_fault_db_2025.yaml");
    REQUIRE(config.project.module == "spp");
    REQUIRE(config.station.spp.enabled);
    REQUIRE(config.station.spp.source == "fault_db");
    REQUIRE(config.station.spp.event_layers.size() == 2);
    REQUIRE(config.batch.has_range);
    REQUIRE(config.batch.start_date.year == 2025);
    REQUIRE(config.batch.end_date.year == 2025);
    REQUIRE(config.batch.db_dir == std::filesystem::path("output/fault_db"));
    REQUIRE(config.batch.db_prefix == "bds_suspected_faults");
    REQUIRE(config.station.spp.data_snooping_alpha == 0.05);
    REQUIRE(config.station.min_station_count == 1);
    REQUIRE(config.station.max_station_count == 1);
}

TEST_CASE(spp_fault_db_2024_uses_alpha_005) {
    const auto config = config::load_config("config/spp_fault_db_2024.yaml");
    REQUIRE(config.project.module == "spp");
    REQUIRE(config.station.spp.source == "fault_db");
    REQUIRE(config.batch.start_date.year == 2024);
    REQUIRE(config.station.spp.data_snooping_alpha == 0.05);
}

TEST_CASE(config_rejects_missing_required_field) {
    const std::filesystem::path output = "build/test_output/config";
    io::ensure_directory(output);
    std::string text = io::read_text("config/config.yaml");
    const std::string marker = "  module: batch";
    const auto position = text.find(marker);
    REQUIRE(position != std::string::npos);
    text.erase(position, marker.size());
    const std::filesystem::path bad_path = output / "missing_module.yaml";
    io::write_text(bad_path, text);
    REQUIRE_THROWS(config::load_config(bad_path));
}

TEST_CASE(yaml_rejects_duplicate_keys_and_tabs) {
    REQUIRE_THROWS(yaml::parse("a: 1\na: 2\n", "duplicate.yaml"));
    REQUIRE_THROWS(yaml::parse("a:\n\tb: 1\n", "tab.yaml"));
}


