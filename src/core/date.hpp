#pragma once
#include <compare>
#include <cstdint>
#include <string>
#include <string_view>

namespace bond {

struct Ymd {
  int year;
  int month;
  int day;
};

// Proleptic Gregorian date stored as days since 1970-01-01.
struct Date {
  int32_t serial = 0;

  static constexpr int kMinYear = 1900;
  static constexpr int kMaxYear = 2299;

  static Date from_ymd(int year, int month, int day);
  static Date parse(std::string_view iso);  // strict YYYY-MM-DD
  static bool is_leap(int year) { return (year % 4 == 0 && year % 100 != 0) || year % 400 == 0; }
  static int days_in_month(int year, int month);

  Ymd ymd() const;
  std::string str() const;
  int weekday() const;  // 0 = Monday ... 6 = Sunday
  bool is_end_of_month() const;
  Date plus_days(int n) const { return Date{serial + n}; }

  // Calendar-month shift; the day is clamped to the month length, or forced to month-end.
  Date add_months(int months, bool end_of_month) const;

  auto operator<=>(const Date&) const = default;
  int operator-(const Date& other) const { return serial - other.serial; }
};

}  // namespace bond
