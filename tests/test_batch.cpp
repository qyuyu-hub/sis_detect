#include "sis_eval/batch.hpp"
#include "sis_eval/config.hpp"
#include "sis_eval/file_util.hpp"
#include "sis_eval/logger.hpp"
#include "test_framework.hpp"

#include <algorithm>
#include <filesystem>
#include <string>

using namespace sis_eval;

TEST_CASE(batch_enumerates_dates_across_leap_day) {
    const auto around_leap = app::enumerate_dates({2024, 2, 28}, {2024, 3, 1});
    REQUIRE(around_leap.size() == 3);
    REQUIRE(around_leap[1].month == 2);
    REQUIRE(around_leap[1].day == 29);
    REQUIRE(around_leap[2].month == 3);
    REQUIRE(around_leap[2].day == 1);

    REQUIRE(app::enumerate_dates({2024, 1, 1}, {2024, 12, 31}).size() == 366);
    REQUIRE(app::enumerate_dates({2023, 1, 1}, {2023, 12, 31}).size() == 365);
    REQUIRE_THROWS(app::enumerate_dates({2024, 2, 2}, {2024, 2, 1}));
}

TEST_CASE(batch_builds_database_from_synthetic_fault_rows) {
    std::filesystem::remove_all("build/test_batch_db");
    io::ensure_directory("build/test_batch_db/orbit_diff");
    std::filesystem::copy_file("tests/fixtures/module3/orbit_diff/orbit_diff_2024-01-07_C30.csv",
                               "build/test_batch_db/orbit_diff/orbit_diff_2024-01-07_C30.csv",
                               std::filesystem::copy_options::overwrite_existing);

    auto config = config::load_config("tests/fixtures/config_batch_local.yaml");
    config.output.orbit_diff_dir = "build/test_batch_db/orbit_diff";
    config.batch.db_dir = "build/test_batch_db/db";
    config.batch.start_date = {2024, 1, 7};
    config.batch.end_date = {2024, 1, 7};
    logging::Logger logger(logging::Level::Error);

    const auto result = app::build_fault_database(config, {}, "test_batch_db", logger);
    REQUIRE(result.days_total == 1);
    REQUIRE(result.days_ok == 1);
    REQUIRE(result.days_failed == 0);
    REQUIRE(result.prn_file_count == 1);
    REQUIRE(result.valid_epochs == 3);
    REQUIRE(result.fault_window_count == 1);
    REQUIRE(result.fault_epoch_count == 2);
    REQUIRE(std::filesystem::exists(result.json_path));
    REQUIRE(std::filesystem::exists(result.windows_csv));
    REQUIRE(std::filesystem::exists(result.epochs_csv));
    REQUIRE(std::filesystem::exists(result.daily_csv));
    REQUIRE(std::filesystem::exists(result.prn_daily_csv));

    const std::string windows = io::read_text(result.windows_csv);
    REQUIRE(windows.starts_with("event_id,date_utc,doy,prn,window_index,bdt_week,start_utc"));
    REQUIRE(windows.find("1,2024-01-07,7,C30,1,940,") != std::string::npos);
    REQUIRE(windows.find(",2,") != std::string::npos);

    const std::string epochs = io::read_text(result.epochs_csv);
    REQUIRE(std::count(epochs.begin(), epochs.end(), '\n') == 3);
    REQUIRE(epochs.find("C30") != std::string::npos);
    REQUIRE(epochs.find("22.360680") != std::string::npos);

    const std::string daily = io::read_text(result.daily_csv);
    REQUIRE(daily.find("2024-01-07,7,scanned") != std::string::npos);

    const std::string prn_daily = io::read_text(result.prn_daily_csv);
    REQUIRE(prn_daily.find("C30") != std::string::npos);

    const std::string json = io::read_text(result.json_path);
    REQUIRE(json.find("\"fault_windows\": 1") != std::string::npos);
    REQUIRE(json.find("\"full_iure\": false") != std::string::npos);
    REQUIRE(json.find("\"status\": \"ok\"") != std::string::npos);
}

TEST_CASE(batch_records_screening_watchlist_below_strict_threshold) {
    std::filesystem::remove_all("build/test_batch_suspect");
    io::ensure_directory("build/test_batch_suspect/orbit_diff");
    const std::string csv =
        "epoch_utc,bdt_week,bdt_sow,prn,radial_m,along_track_m,cross_track_m,sisa_oe_m,"
        "sisai_oe_threshold_m,sisai_oe_exceeded,valid,sisai_oe,error_note\n"
        "2024-01-07 00:04:46.000 UTC,940,286.000,C30,1.000000,4.000000,3.000000,2.400000,10.608000,false,true,0,\n"
        "2024-01-07 00:09:46.000 UTC,940,586.000,C30,1.000000,4.000000,3.000000,2.400000,10.608000,false,true,0,\n"
        "2024-01-07 00:14:46.000 UTC,940,886.000,C30,1.000000,1.000000,0.000000,2.400000,10.608000,false,true,0,\n";
    io::write_text("build/test_batch_suspect/orbit_diff/orbit_diff_2024-01-07_C30.csv", csv);

    auto config = config::load_config("tests/fixtures/config_batch_local.yaml");
    config.output.orbit_diff_dir = "build/test_batch_suspect/orbit_diff";
    config.batch.db_dir = "build/test_batch_suspect/db";
    config.batch.start_date = {2024, 1, 7};
    config.batch.end_date = {2024, 1, 7};
    config.batch.screening_factor = 1.0;
    logging::Logger logger(logging::Level::Error);

    const auto result = app::build_fault_database(config, {}, "test_suspect", logger);
    REQUIRE(result.fault_window_count == 0);
    REQUIRE(result.fault_epoch_count == 0);
    REQUIRE(result.suspect_window_count == 1);
    REQUIRE(result.suspect_epoch_count == 2);
    REQUIRE(std::filesystem::exists(result.suspect_windows_csv));
    REQUIRE(std::filesystem::exists(result.suspect_epochs_csv));

    const std::string suspect = io::read_text(result.suspect_windows_csv);
    REQUIRE(suspect.find("C30") != std::string::npos);
    REQUIRE(suspect.find(",300,2,") != std::string::npos);
    const std::string epochs = io::read_text(result.suspect_epochs_csv);
    REQUIRE(std::count(epochs.begin(), epochs.end(), '\n') == 3);

    const std::string daily = io::read_text(result.daily_csv);
    REQUIRE(daily.find("2024-01-07,7,scanned") != std::string::npos);
    REQUIRE(daily.find("2.083333") != std::string::npos);
}

TEST_CASE(batch_records_oc_radial_screening_against_sisaoc) {
    std::filesystem::remove_all("build/test_batch_oc");
    io::ensure_directory("build/test_batch_oc/orbit_diff");
    const std::string csv =
        "epoch_utc,bdt_week,bdt_sow,prn,radial_m,along_track_m,cross_track_m,sisa_oe_m,"
        "sisai_oe_threshold_m,sisai_oe_exceeded,valid,sisai_oe,error_note,dt_since_top_s,"
        "sisa_oc_m,sisa_m,sisai_oc_terms,sisai_ocb,sisai_oc1,sisai_oc2,sismai,health,"
        "integrity_flags,dif,sif,aif\n"
        "2024-01-07 00:04:46.000 UTC,940,286.000,C30,3.000000,0.500000,0.500000,2.400000,10.608000,false,true,0,,0.000000,0.500000,1.000000,oc1,4,0,-1,15,0,5,1,0,1\n"
        "2024-01-07 00:09:46.000 UTC,940,586.000,C30,3.000000,0.500000,0.500000,2.400000,10.608000,false,true,0,,0.000000,0.500000,1.000000,oc1,4,0,-1,15,0,5,1,0,1\n"
        "2024-01-07 00:14:46.000 UTC,940,886.000,C30,1.000000,0.500000,0.500000,2.400000,10.608000,false,true,0,,0.000000,0.500000,1.000000,oc1,4,0,-1,15,0,5,1,0,1\n";
    io::write_text("build/test_batch_oc/orbit_diff/orbit_diff_2024-01-07_C30.csv", csv);

    auto config = config::load_config("tests/fixtures/config_batch_local.yaml");
    config.output.orbit_diff_dir = "build/test_batch_oc/orbit_diff";
    config.batch.db_dir = "build/test_batch_oc/db";
    config.batch.start_date = {2024, 1, 7};
    config.batch.end_date = {2024, 1, 7};
    config.batch.oc_screening_factor = 4.42;
    logging::Logger logger(logging::Level::Error);

    const auto result = app::build_fault_database(config, {}, "test_oc", logger);
    REQUIRE(result.fault_window_count == 0);
    REQUIRE(result.suspect_window_count == 0);
    REQUIRE(result.oc_suspect_window_count == 1);
    REQUIRE(result.oc_suspect_epoch_count == 2);
    REQUIRE(std::filesystem::exists(result.oc_suspect_windows_csv));
    REQUIRE(std::filesystem::exists(result.oc_suspect_epochs_csv));

    const std::string windows = io::read_text(result.oc_suspect_windows_csv);
    REQUIRE(windows.find("C30") != std::string::npos);
    REQUIRE(windows.find(",300,2,") != std::string::npos);
    REQUIRE(windows.find(",15,0,5,1,0,1,2") != std::string::npos);
    const std::string epochs = io::read_text(result.oc_suspect_epochs_csv);
    REQUIRE(std::count(epochs.begin(), epochs.end(), '\n') == 3);
    REQUIRE(epochs.find("1.357466") != std::string::npos);  // 3.0 / (4.42 * 0.5)
    REQUIRE(epochs.find(",oc1,15,0,5,1,0,1") != std::string::npos);

    const std::string daily = io::read_text(result.daily_csv);
    REQUIRE(daily.find("6.000000") != std::string::npos);  // max |radial| / SISAoc
}

TEST_CASE(batch_runs_single_day_from_cached_products_and_resumes) {
    std::filesystem::remove_all("build/test_batch");
    auto config = config::load_config("tests/fixtures/config_batch_local.yaml");
    REQUIRE(config.batch.has_range);
    REQUIRE(config.batch.download == "never");
    logging::Logger logger(logging::Level::Error);

    const auto first = app::run_batch(config, "tests/fixtures/config_batch_local.yaml", logger);
    REQUIRE(first.success);
    REQUIRE(first.processed_days == 1);
    REQUIRE(first.reused_days == 0);
    REQUIRE(first.database.days_ok == 1);
    REQUIRE(first.database.fault_window_count == 0);
    REQUIRE(std::filesystem::exists(first.database.json_path));
    REQUIRE(std::filesystem::exists(first.run_dir / "config.yaml"));
    REQUIRE(std::filesystem::exists(first.run_dir / "run.json"));
    REQUIRE(std::filesystem::exists(first.run_dir / "batch.log"));

    const std::string daily = io::read_text(first.database.daily_csv);
    REQUIRE(daily.find("2024-01-07,7,ok") != std::string::npos);
    REQUIRE(daily.find("nav_c30_cnv2.rnx") != std::string::npos);
    REQUIRE(daily.find("sp3_c30.sp3") != std::string::npos);

    const std::string ledger =
        io::read_text("build/test_batch/db/bds_suspected_faults_ledger_2024.jsonl");
    REQUIRE(ledger.find("\"signature\":") != std::string::npos);
    REQUIRE(ledger.find("\"status\":\"ok\"") != std::string::npos);

    auto resume_config = config;
    resume_config.batch.resume = true;
    const auto second = app::run_batch(resume_config, "tests/fixtures/config_batch_local.yaml", logger);
    REQUIRE(second.success);
    REQUIRE(second.processed_days == 0);
    REQUIRE(second.reused_days == 1);
    REQUIRE(second.database.days_ok == 1);
}
