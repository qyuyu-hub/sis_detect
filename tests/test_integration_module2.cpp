#include "sis_eval/config.hpp"
#include "sis_eval/file_util.hpp"
#include "sis_eval/logger.hpp"
#include "sis_eval/module2.hpp"
#include "test_framework.hpp"

#include <filesystem>
#include <string>

using namespace sis_eval;

TEST_CASE(module2_local_end_to_end_writes_orbit_diff_csv) {
    std::filesystem::remove_all("build/test_module2");
    const auto config = config::load_config("tests/fixtures/config_module2_local.yaml");
    logging::Logger logger(logging::Level::Error);
    const auto result = app::run_module2(config, "tests/fixtures/config_module2_local.yaml", logger);
    REQUIRE(result.success);
    REQUIRE(result.outputs.size() == 1);
    REQUIRE(result.output_rows == 1);
    REQUIRE(result.valid_rows == 1);
    REQUIRE(result.invalid_rows == 0);
    REQUIRE(std::filesystem::exists(result.outputs.front()));
    REQUIRE(std::filesystem::exists(result.run_dir / "config.yaml"));
    REQUIRE(std::filesystem::exists(result.run_dir / "run.json"));

    const std::string csv = io::read_text(result.outputs.front());
    REQUIRE(csv.find("epoch_utc,bdt_week,bdt_sow,prn,brdc_x_m") == 0);
    REQUIRE(csv.find("C30") != std::string::npos);
    REQUIRE(csv.find("orbit_plane_error_m,sisa_oe_m,sisai_oe_threshold_m,sisai_oe_exceeded") != std::string::npos);
    REQUIRE(csv.find("dt_since_top_s,sisa_oc_m,sisa_m,sisai_oc_terms") != std::string::npos);
    REQUIRE(csv.find("ocb_only") != std::string::npos);
    REQUIRE(csv.find(",0.000,0.600000,0.812") != std::string::npos);
    REQUIRE(csv.find("sismai,health,integrity_flags,dif,sif,aif") != std::string::npos);
    REQUIRE(csv.find(",15,0,0,0,0,0") != std::string::npos);
    REQUIRE(csv.find(",2.400000,10.608000,false,") != std::string::npos);
    REQUIRE(csv.find(",true,") != std::string::npos);
    REQUIRE(csv.find("IGS20") != std::string::npos);
    REQUIRE(csv.find("nan") == std::string::npos);
    REQUIRE(csv.find("inf") == std::string::npos);
}

TEST_CASE(module2_regular_sampling_marks_missing_or_stale_ephemeris_invalid) {
    std::filesystem::remove_all("build/test_module2_sampling");
    auto config = config::load_config("tests/fixtures/config_module2_local.yaml");
    config.processing.sample_interval_sec = 600;
    config.processing.max_broadcast_age_sec = 7200;
    config.storage.output_dir = "build/test_module2_sampling/output";
    config.output.orbit_diff_dir = "build/test_module2_sampling/output/orbit_diff";
    logging::Logger logger(logging::Level::Error);
    const auto result = app::run_module2(config, "tests/fixtures/config_module2_local.yaml", logger);
    REQUIRE(result.success);
    REQUIRE(result.output_rows == 144);
    REQUIRE(result.valid_rows == 2);
    REQUIRE(result.invalid_rows == 142);
}

