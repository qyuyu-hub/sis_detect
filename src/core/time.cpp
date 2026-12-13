#include "sis_eval/time.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <iomanip>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace sis_eval::time {
namespace {

constexpr std::int64_t kSecondsPerDay = 86400;
constexpr std::int64_t kSecondsPerWeek = 604800;

std::int64_t floor_div(std::int64_t numerator, std::int64_t denominator) {
    std::int64_t quotient = numerator / denominator;
    const std::int64_t remainder = numerator % denominator;
    if (remainder != 0 && ((remainder < 0) != (denominator < 0))) {
        --quotient;
    }
    return quotient;
}

std::int64_t days_from_civil(int year, unsigned month, unsigned day) {
    year -= month <= 2U ? 1 : 0;
    const int era = (year >= 0 ? year : year - 399) / 400;
    const unsigned year_of_era = static_cast<unsigned>(year - era * 400);
    const int adjusted_month = static_cast<int>(month) + (month > 2U ? -3 : 9);
    const unsigned day_of_year = static_cast<unsigned>((153 * adjusted_month + 2) / 5) + day - 1U;
    const unsigned day_of_era = year_of_era * 365U + year_of_era / 4U - year_of_era / 100U + day_of_year;
    return static_cast<std::int64_t>(era) * 146097 + static_cast<std::int64_t>(day_of_era) - 719468;
}

bool is_leap_year(int year) {
    return (year % 4 == 0 && year % 100 != 0) || (year % 400 == 0);
}

int days_in_month(int year, int month) {
    static constexpr std::array<int, 12> days{31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (month == 2 && is_leap_year(year)) {
        return 29;
    }
    return days[static_cast<std::size_t>(month - 1)];
}

std::string format_fixed_date(const CivilDate& date) {
    std::ostringstream out;
    out << std::setfill('0') << std::setw(4) << date.year << '-' << std::setw(2) << date.month << '-' << std::setw(2) << date.day;
    return out.str();
}

}  // namespace

CivilDate parse_date(std::string_view text, const std::string& context) {
    if (text.size() != 10 || text[4] != '-' || text[7] != '-') {
        throw std::runtime_error(context + ": expected YYYY-MM-DD, got '" + std::string(text) + "'");
    }
    auto parse_component = [&](std::size_t begin, std::size_t length) -> int {
        int value = 0;
        for (std::size_t i = begin; i < begin + length; ++i) {
            const char ch = text[i];
            if (ch < '0' || ch > '9') {
                throw std::runtime_error(context + ": expected numeric date component in '" + std::string(text) + "'");
            }
            value = value * 10 + (ch - '0');
        }
        return value;
    };
    CivilDate date{parse_component(0, 4), parse_component(5, 2), parse_component(8, 2)};
    if (!is_valid_date(date)) {
        throw std::runtime_error(context + ": invalid calendar date '" + std::string(text) + "'");
    }
    return date;
}

bool is_valid_date(const CivilDate& date) {
    if (date.year < 1980 || date.year > 2200 || date.month < 1 || date.month > 12 || date.day < 1) {
        return false;
    }
    return date.day <= days_in_month(date.year, date.month);
}

namespace {
CivilDate civil_from_days(std::int64_t days) {
    days += 719468;
    const std::int64_t era = (days >= 0 ? days : days - 146096) / 146097;
    const unsigned day_of_era = static_cast<unsigned>(days - era * 146097);
    const unsigned year_of_era =
        (day_of_era - day_of_era / 1460U + day_of_era / 36524U - day_of_era / 146096U) / 365U;
    int year = static_cast<int>(year_of_era) + static_cast<int>(era * 400);
    const unsigned day_of_year =
        day_of_era - (365U * year_of_era + year_of_era / 4U - year_of_era / 100U);
    const unsigned month_prime = (5U * day_of_year + 2U) / 153U;
    const unsigned day = day_of_year - (153U * month_prime + 2U) / 5U + 1U;
    const unsigned month =
        static_cast<unsigned>(static_cast<int>(month_prime) + (month_prime < 10U ? 3 : -9));
    year += month <= 2U ? 1 : 0;
    return CivilDate{year, static_cast<int>(month), static_cast<int>(day)};
}
}  // namespace

WeekRange week_containing(const CivilDate& date) {
    if (!is_valid_date(date)) {
        throw std::runtime_error("week_containing: invalid date");
    }
    const std::int64_t day = days_from_civil(date.year, static_cast<unsigned>(date.month),
                                             static_cast<unsigned>(date.day));
    int sunday_offset = static_cast<int>((day + 4) % 7);
    if (sunday_offset < 0) {
        sunday_offset += 7;
    }
    const CivilDate start = civil_from_days(day - sunday_offset);
    const CivilDate end = civil_from_days(day - sunday_offset + 6);
    return WeekRange{start, end};
}
CivilDate date_from_year_doy(int year, int doy) {
    if (year < 1980 || year > 2200 || doy < 1 || doy > (is_leap_year(year) ? 366 : 365)) {
        throw std::runtime_error("date_from_year_doy: year/DOY out of range");
    }
    for (int month = 1; month <= 12; ++month) {
        const int month_days = days_in_month(year, month);
        if (doy <= month_days) {
            return CivilDate{year, month, doy};
        }
        doy -= month_days;
    }
    throw std::runtime_error("date_from_year_doy: unreachable");
}
int day_of_year(const CivilDate& date) {
    if (!is_valid_date(date)) {
        throw std::runtime_error("day_of_year: invalid date");
    }
    const std::int64_t current = days_from_civil(date.year, static_cast<unsigned>(date.month), static_cast<unsigned>(date.day));
    const std::int64_t first = days_from_civil(date.year, 1, 1);
    return static_cast<int>(current - first) + 1;
}

CivilDate add_days(const CivilDate& date, int days) {
    if (!is_valid_date(date)) {
        throw std::runtime_error("add_days: invalid date");
    }
    const std::int64_t base =
        days_from_civil(date.year, static_cast<unsigned>(date.month), static_cast<unsigned>(date.day));
    const CivilDate result = civil_from_days(base + days);
    if (!is_valid_date(result)) {
        throw std::runtime_error("add_days: resulting date is out of supported range");
    }
    return result;
}

std::string format_date(const CivilDate& date) {
    return format_fixed_date(date);
}

std::string format_utc(const CivilDateTime& date_time, int fractional_digits) {
    std::ostringstream out;
    out << format_fixed_date(date_time.date) << ' ' << std::setfill('0') << std::setw(2) << date_time.hour << ':' << std::setw(2)
        << date_time.minute << ':';
    if (fractional_digits <= 0) {
        out << std::setw(2) << static_cast<int>(std::floor(date_time.second + 0.5));
    } else {
        out << std::fixed << std::setprecision(fractional_digits) << std::setw(3 + fractional_digits)
            << date_time.second;
    }
    out << " UTC";
    return out.str();
}

std::string now_utc_iso8601() {
    const auto now = std::chrono::system_clock::now();
    const std::time_t value = std::chrono::system_clock::to_time_t(now);
    std::tm utc{};
#if defined(_WIN32)
    gmtime_s(&utc, &value);
#else
    gmtime_r(&value, &utc);
#endif
    std::ostringstream out;
    out << std::put_time(&utc, "%Y-%m-%dT%H:%M:%SZ");
    return out.str();
}

std::string compact_date(const CivilDate& date) {
    std::ostringstream out;
    out << std::setfill('0') << std::setw(4) << date.year << std::setw(2) << date.month << std::setw(2) << date.day;
    return out.str();
}

std::string year_doy_text(const CivilDate& date) {
    std::ostringstream out;
    out << std::setfill('0') << std::setw(4) << date.year << '-' << std::setw(3) << day_of_year(date);
    return out.str();
}

std::int64_t unix_seconds_utc(const CivilDateTime& date_time) {
    const std::int64_t days = days_from_civil(date_time.date.year, static_cast<unsigned>(date_time.date.month),
                                              static_cast<unsigned>(date_time.date.day));
    return days * kSecondsPerDay + static_cast<std::int64_t>(date_time.hour) * 3600 +
           static_cast<std::int64_t>(date_time.minute) * 60 + static_cast<std::int64_t>(std::floor(date_time.second));
}

TimeConverter::TimeConverter(double tai_minus_gps_seconds,
                             std::map<std::string, int> leap_seconds_table,
                             double bdt_epoch_tai_minus_utc_seconds,
                             double bdt_gpst_offset_seconds)
    : tai_minus_gps_seconds_(tai_minus_gps_seconds),
      leap_seconds_table_(std::move(leap_seconds_table)),
      bdt_epoch_tai_minus_utc_seconds_(bdt_epoch_tai_minus_utc_seconds),
      bdt_gpst_offset_seconds_(bdt_gpst_offset_seconds) {
    if (leap_seconds_table_.empty()) {
        throw std::runtime_error("time.leap_seconds_table must not be empty");
    }
    for (const auto& [date_text, seconds] : leap_seconds_table_) {
        (void)seconds;
        (void)parse_date(date_text, "time.leap_seconds_table key");
    }
    if (tai_minus_gps_seconds_ <= 0.0 || bdt_epoch_tai_minus_utc_seconds_ <= 0.0 || bdt_gpst_offset_seconds_ < 0.0) {
        throw std::runtime_error("time offsets must be positive");
    }
}

int TimeConverter::tai_minus_utc(const CivilDate& utc_date) const {
    const std::string key = format_date(utc_date);
    int value = 0;
    bool found = false;
    for (const auto& [date_text, seconds] : leap_seconds_table_) {
        if (date_text <= key) {
            value = seconds;
            found = true;
        } else {
            break;
        }
    }
    if (!found) {
        throw std::runtime_error("time.leap_seconds_table does not cover UTC date " + key);
    }
    return value;
}

double TimeConverter::utc_to_gpst_offset_seconds(const CivilDate& utc_date) const {
    return static_cast<double>(tai_minus_utc(utc_date)) - tai_minus_gps_seconds_;
}

double TimeConverter::utc_to_bdt_offset_seconds(const CivilDate& utc_date) const {
    return static_cast<double>(tai_minus_utc(utc_date)) - bdt_epoch_tai_minus_utc_seconds_;
}

std::int64_t TimeConverter::bdt_seconds_from_utc(const CivilDateTime& utc) const {
    const CivilDateTime bdt_epoch{CivilDate{2006, 1, 1}, 0, 0, 0.0};
    const double offset = utc_to_bdt_offset_seconds(utc.date);
    return unix_seconds_utc(utc) - unix_seconds_utc(bdt_epoch) + static_cast<std::int64_t>(std::llround(offset));
}

std::int64_t TimeConverter::gpst_seconds_from_utc(const CivilDateTime& utc) const {
    const CivilDateTime gps_epoch{CivilDate{1980, 1, 6}, 0, 0, 0.0};
    const double offset = utc_to_gpst_offset_seconds(utc.date);
    return unix_seconds_utc(utc) - unix_seconds_utc(gps_epoch) + static_cast<std::int64_t>(std::llround(offset));
}

std::int64_t TimeConverter::bdt_seconds_from_gpst_week_sow(const WeekSecond& gpst) const {
    const std::int64_t gpst_absolute = gpst.week * kSecondsPerWeek + static_cast<std::int64_t>(std::llround(gpst.sow));
    const CivilDateTime bdt_epoch{CivilDate{2006, 1, 1}, 0, 0, 0.0};
    const std::int64_t gpst_at_bdt_epoch = gpst_seconds_from_utc(bdt_epoch);
    return gpst_absolute - gpst_at_bdt_epoch;
}

CivilDateTime TimeConverter::utc_from_bdt_seconds(std::int64_t bdt_seconds) const {
    const CivilDateTime bdt_epoch{CivilDate{2006, 1, 1}, 0, 0, 0.0};
    const std::int64_t epoch_unix = unix_seconds_utc(bdt_epoch);
    std::int64_t utc_unix = bdt_seconds + epoch_unix;
    for (int iteration = 0; iteration < 3; ++iteration) {
        const std::int64_t days = floor_div(utc_unix, kSecondsPerDay);
        const CivilDate utc_date = civil_from_days(days);
        const std::int64_t offset =
            static_cast<std::int64_t>(tai_minus_utc(utc_date)) -
            static_cast<std::int64_t>(std::llround(bdt_epoch_tai_minus_utc_seconds_));
        utc_unix = bdt_seconds + epoch_unix - offset;
    }
    const std::int64_t days = floor_div(utc_unix, kSecondsPerDay);
    const std::int64_t seconds_of_day = utc_unix - days * kSecondsPerDay;
    return CivilDateTime{civil_from_days(days), static_cast<int>(seconds_of_day / 3600),
                         static_cast<int>((seconds_of_day % 3600) / 60),
                         static_cast<double>(seconds_of_day % 60)};
}

WeekSecond TimeConverter::bdt_week_second_from_seconds(std::int64_t bdt_seconds) const {
    const std::int64_t week = floor_div(bdt_seconds, kSecondsPerWeek);
    return WeekSecond{week, static_cast<double>(bdt_seconds - week * kSecondsPerWeek)};
}
TimeScales TimeConverter::scales_from_utc(const CivilDateTime& utc) const {
    const std::int64_t bdt_seconds = bdt_seconds_from_utc(utc);
    const std::int64_t gpst_seconds = gpst_seconds_from_utc(utc);
    return TimeScales{
        WeekSecond{floor_div(bdt_seconds, kSecondsPerWeek), static_cast<double>(bdt_seconds % kSecondsPerWeek)},
        WeekSecond{floor_div(gpst_seconds, kSecondsPerWeek), static_cast<double>(gpst_seconds % kSecondsPerWeek)},
        utc};
}

}  // namespace sis_eval::time






