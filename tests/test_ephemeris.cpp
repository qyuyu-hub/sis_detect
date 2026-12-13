#include "sis_eval/bds_orbit.hpp"
#include "sis_eval/config.hpp"
#include "sis_eval/coordinates.hpp"
#include "sis_eval/rinex_nav.hpp"
#include "sis_eval/sp3.hpp"
#include "test_framework.hpp"

#include <cmath>
#include <iostream>
#include <string>

using namespace sis_eval;

TEST_CASE(ephemeris_parses_cnav2_and_computes_real_c30_state) {
    const auto config = config::load_config("tests/fixtures/config_module2_local.yaml");
    const auto converter = config::make_time_converter(config.time);
    const auto nav = ephemeris::parse_rinex_nav(
        "tests/fixtures/module2/processed/2024/007/broadcast/nav_c30_cnv2.rnx", "CNV2");
    REQUIRE(nav.records.size() == 1);
    REQUIRE(nav.malformed_records == 0);
    REQUIRE(nav.has_cnav2);
    REQUIRE(nav.records.front().prn == "C30");
    REQUIRE(nav.records.front().format == ephemeris::BroadcastEphemerisFormat::Cnav2);
    REQUIRE(nav.records.front().a_dot != 0.0);
    REQUIRE(nav.records.front().delta_n_dot != 0.0);
    REQUIRE(nav.records.front().sat_type == 3);
    REQUIRE(nav.records.front().sisai_oe == 0.0);
    REQUIRE(nav.records.front().sisai_ocb == -4.0);
    REQUIRE(nav.records.front().sisai_oc1 == -1.0);
    REQUIRE(nav.records.front().sisai_oc2 == -1.0);
    const std::int64_t target = ephemeris::bdt_seconds(nav.records.front());

    const auto sp3 = ephemeris::parse_sp3(
        "tests/fixtures/module2/processed/2024/007/precise/sp3_c30.sp3", converter);
    REQUIRE(sp3.coordinate_frame == "IGS20");
    const auto broadcast = ephemeris::broadcast_orbit_state(nav.records.front(), target);
    const auto precise = ephemeris::interpolate_sp3_lagrange(sp3.satellites.at("C30"), target, 8, 1800.0);
    REQUIRE(broadcast.valid);
    REQUIRE(precise.valid);
    const coordinates::Vec3 delta = broadcast.position_m - precise.position_m;
    REQUIRE(delta.norm() > 0.01);
    REQUIRE(delta.norm() < 10.0);
}

TEST_CASE(ephemeris_parses_cnav1_with_shared_cnav_layout) {
    const auto nav = ephemeris::parse_rinex_nav(
        "tests/fixtures/module2/processed/2024/007/broadcast/nav_c19_cnv1.rnx", "CNV1");
    REQUIRE(nav.records.size() == 1);
    REQUIRE(nav.malformed_records == 0);
    REQUIRE(nav.has_cnav1);
    const auto& record = nav.records.front();
    REQUIRE(record.format == ephemeris::BroadcastEphemerisFormat::Cnav1);
    REQUIRE(record.prn == "C19");
    REQUIRE(record.sat_type == 3);
    REQUIRE(record.sisai_oe == 0.0);
    REQUIRE(record.sisai_ocb == -5.0);
    REQUIRE(record.sisai_oc1 == 0.0);
    REQUIRE(record.sisai_oc2 == -1.0);
    REQUIRE(record.isc_b1cd != 0.0);
    REQUIRE(record.tgd_b1cp != 0.0);
    const auto state = ephemeris::broadcast_orbit_state(record, ephemeris::bdt_seconds(record));
    REQUIRE(state.valid);
    REQUIRE(state.position_m.norm() > 20'000'000.0);
}

TEST_CASE(sp3_uses_epoch_calendar_labels_when_first_sow_is_not_zero) {
    const auto config = config::load_config("tests/fixtures/config_module2_local.yaml");
    const auto converter = config::make_time_converter(config.time);
    const auto sp3 = ephemeris::parse_sp3("tests/fixtures/sp3_mid_week.sp3", converter);
    const auto& samples = sp3.satellites.at("C30");
    REQUIRE(samples.size() == 4);
    const std::int64_t expected =
        converter.bdt_seconds_from_gpst_week_sow(time::WeekSecond{2296, 86400.0});
    REQUIRE(samples.front().bdt_seconds == expected);
    REQUIRE(samples.front().gpst_week == 2296);
    REQUIRE(std::abs(samples.front().gpst_sow - 86400.0) < 1e-9);
    REQUIRE(samples.back().bdt_seconds - samples.front().bdt_seconds == 900);
    const auto node = ephemeris::interpolate_sp3_lagrange(samples, expected, 4, 1800.0);
    REQUIRE(node.valid);
    REQUIRE((node.position_m - samples.front().position_m).norm() < 1e-6);
}

TEST_CASE(sp3_lagrange_returns_exact_node_position) {
    const auto config = config::load_config("tests/fixtures/config_module2_local.yaml");
    const auto converter = config::make_time_converter(config.time);
    const auto sp3 = ephemeris::parse_sp3(
        "tests/fixtures/module2/processed/2024/007/precise/sp3_c30.sp3", converter);
    const auto& samples = sp3.satellites.at("C30");
    const auto& node = samples[3];
    const auto result = ephemeris::interpolate_sp3_lagrange(samples, node.bdt_seconds, 8, 1800.0);
    REQUIRE(result.valid);
    REQUIRE((result.position_m - node.position_m).norm() < 1e-6);
    REQUIRE(result.velocity_mps.norm() > 2'000.0);
}


