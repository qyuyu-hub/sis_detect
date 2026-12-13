#include "sis_eval/time.hpp"
#include "test_framework.hpp"

#include <cmath>
#include <map>

using namespace sis_eval;

TEST_CASE(time_date_and_doy_conversion) {
    const auto date = time::parse_date("2024-01-07");
    REQUIRE(date.year == 2024);
    REQUIRE(date.month == 1);
    REQUIRE(date.day == 7);
    REQUIRE(time::day_of_year(date) == 7);
    const auto roundtrip = time::date_from_year_doy(2024, 7);
    REQUIRE(time::format_date(roundtrip) == "2024-01-07");
    REQUIRE(time::day_of_year(time::date_from_year_doy(2024, 60)) == 60);
    REQUIRE(time::format_date(time::date_from_year_doy(2024, 60)) == "2024-02-29");
}

TEST_CASE(time_utc_bdt_gpst_offsets_and_weeks) {
    time::TimeConverter converter(19.0, std::map<std::string, int>{
        {"2006-01-01", 33}, {"2009-01-01", 34}, {"2012-07-01", 35},
        {"2015-07-01", 36}, {"2017-01-01", 37}}, 33.0, 14.0);
    const time::CivilDateTime utc{time::CivilDate{2024, 1, 7}, 0, 0, 0.0};
    REQUIRE(std::abs(converter.utc_to_bdt_offset_seconds(utc.date) - 4.0) < 1e-12);
    REQUIRE(std::abs(converter.utc_to_gpst_offset_seconds(utc.date) - 18.0) < 1e-12);
    const auto scales = converter.scales_from_utc(utc);
    REQUIRE(scales.gpst.week == 2296);
    REQUIRE(std::abs(scales.gpst.sow - 18.0) < 1e-9);
    REQUIRE(std::abs(scales.bdt.sow - 4.0) < 1e-9);
}

TEST_CASE(time_rejects_invalid_dates) {
    REQUIRE_THROWS(time::parse_date("2023-02-29"));
    REQUIRE_THROWS(time::parse_date("24-01-01"));
    REQUIRE_THROWS(time::date_from_year_doy(2023, 366));
}

TEST_CASE(time_week_containing_uses_sunday_to_saturday) {
    const auto week = time::week_containing(time::parse_date("2024-01-09"));
    REQUIRE(time::format_date(week.start) == "2024-01-07");
    REQUIRE(time::format_date(week.end) == "2024-01-13");
    const auto sunday_week = time::week_containing(time::parse_date("2024-01-07"));
    REQUIRE(time::format_date(sunday_week.start) == "2024-01-07");
}

TEST_CASE(time_gpst_week_sow_maps_to_same_instant_bdt) {
    time::TimeConverter converter(19.0, std::map<std::string, int>{
        {"2006-01-01", 33}, {"2009-01-01", 34}, {"2012-07-01", 35},
        {"2015-07-01", 36}, {"2017-01-01", 37}}, 33.0, 14.0);
    const auto scales = converter.scales_from_utc(
        time::CivilDateTime{time::CivilDate{2024, 1, 7}, 0, 0, 0.0});
    const std::int64_t expected_bdt = scales.bdt.week * 604800 + static_cast<std::int64_t>(scales.bdt.sow);
    const std::int64_t mapped = converter.bdt_seconds_from_gpst_week_sow(scales.gpst);
    REQUIRE(mapped == expected_bdt);
}
