#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <string_view>

namespace sis_eval::time {

struct CivilDate {
    int year = 1970;
    int month = 1;
    int day = 1;
};

struct CivilDateTime {
    CivilDate date;
    int hour = 0;
    int minute = 0;
    double second = 0.0;
};

struct WeekRange {
    CivilDate start;
    CivilDate end;
};

struct WeekSecond {
    std::int64_t week = 0;
    double sow = 0.0;
};

struct TimeScales {
    WeekSecond bdt;
    WeekSecond gpst;
    CivilDateTime utc;
};

[[nodiscard]] CivilDate parse_date(std::string_view text, const std::string& context = "date");
[[nodiscard]] bool is_valid_date(const CivilDate& date);
[[nodiscard]] int day_of_year(const CivilDate& date);
[[nodiscard]] CivilDate date_from_year_doy(int year, int doy);
[[nodiscard]] CivilDate add_days(const CivilDate& date, int days);
[[nodiscard]] WeekRange week_containing(const CivilDate& date);
[[nodiscard]] std::string format_date(const CivilDate& date);
[[nodiscard]] std::string format_utc(const CivilDateTime& date_time, int fractional_digits = 3);
[[nodiscard]] std::string now_utc_iso8601();
[[nodiscard]] std::string compact_date(const CivilDate& date);
[[nodiscard]] std::string year_doy_text(const CivilDate& date);
[[nodiscard]] std::int64_t unix_seconds_utc(const CivilDateTime& date_time);

class TimeConverter {
public:
    TimeConverter(double tai_minus_gps_seconds,
                  std::map<std::string, int> leap_seconds_table,
                  double bdt_epoch_tai_minus_utc_seconds,
                  double bdt_gpst_offset_seconds);

    [[nodiscard]] int tai_minus_utc(const CivilDate& utc_date) const;
    [[nodiscard]] double utc_to_gpst_offset_seconds(const CivilDate& utc_date) const;
    [[nodiscard]] double utc_to_bdt_offset_seconds(const CivilDate& utc_date) const;
    [[nodiscard]] std::int64_t bdt_seconds_from_utc(const CivilDateTime& utc) const;
    [[nodiscard]] std::int64_t gpst_seconds_from_utc(const CivilDateTime& utc) const;
    [[nodiscard]] int64_t bdt_seconds_from_gpst_week_sow(const WeekSecond& gpst) const;
    [[nodiscard]] CivilDateTime utc_from_bdt_seconds(int64_t bdt_seconds) const;
    [[nodiscard]] WeekSecond bdt_week_second_from_seconds(int64_t bdt_seconds) const;    [[nodiscard]] TimeScales scales_from_utc(const CivilDateTime& utc) const;
    [[nodiscard]] double bdt_gpst_offset_seconds() const noexcept { return bdt_gpst_offset_seconds_; }

private:
    double tai_minus_gps_seconds_ = 19.0;
    std::map<std::string, int> leap_seconds_table_;
    double bdt_epoch_tai_minus_utc_seconds_ = 33.0;
    double bdt_gpst_offset_seconds_ = 14.0;
};

}  // namespace sis_eval::time



