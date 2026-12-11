#include "core/date.hpp"

#include <chrono>
#include <cstdio>

#include "util/error.hpp"

namespace bond {

using std::chrono::sys_days;

int Date::days_in_month(int year, int month) {
  static constexpr int kDays[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  return month == 2 && is_leap(year) ? 29 : kDays[month - 1];
}

Date Date::from_ymd(int year, int month, int day) {
  if (year < kMinYear || year > kMaxYear || month < 1 || month > 12 || day < 1 ||
      day > days_in_month(year, month)) {
    char buf[48];
    std::snprintf(buf, sizeof buf, "%d-%d-%d", year, month, day);
    throw Diag("INVALID_DATE",
               std::string("not a supported Gregorian date (years 1900-2299): ") + buf);
  }
  const std::chrono::year_month_day ymd{std::chrono::year{year},
                                        std::chrono::month{static_cast<unsigned>(month)},
                                        std::chrono::day{static_cast<unsigned>(day)}};
  return Date{static_cast<int32_t>(sys_days{ymd}.time_since_epoch().count())};
}

Date Date::parse(std::string_view iso) {
  auto digits = [&](size_t pos, size_t n) {
    int v = 0;
    for (size_t i = pos; i < pos + n; ++i) {
      if (iso[i] < '0' || iso[i] > '9')
        throw Diag("INVALID_DATE", "expected YYYY-MM-DD, got '" + std::string(iso) + "'");
      v = v * 10 + (iso[i] - '0');
    }
    return v;
  };
  if (iso.size() != 10 || iso[4] != '-' || iso[7] != '-')
    throw Diag("INVALID_DATE", "expected YYYY-MM-DD, got '" + std::string(iso) + "'");
  return from_ymd(digits(0, 4), digits(5, 2), digits(8, 2));
}

Ymd Date::ymd() const {
  const std::chrono::year_month_day d{sys_days{std::chrono::days{serial}}};
  return Ymd{static_cast<int>(d.year()), static_cast<int>(static_cast<unsigned>(d.month())),
             static_cast<int>(static_cast<unsigned>(d.day()))};
}

std::string Date::str() const {
  const Ymd d = ymd();
  char buf[48];
  std::snprintf(buf, sizeof buf, "%04d-%02d-%02d", d.year, d.month, d.day);
  return buf;
}

int Date::weekday() const {
  // 1970-01-01 was a Thursday (index 3).
  const int w = static_cast<int>((static_cast<int64_t>(serial) + 3) % 7);
  return w < 0 ? w + 7 : w;
}

bool Date::is_end_of_month() const {
  const Ymd d = ymd();
  return d.day == days_in_month(d.year, d.month);
}

Date Date::add_months(int months, bool end_of_month) const {
  const Ymd d = ymd();
  const int total = d.year * 12 + (d.month - 1) + months;
  const int year = total / 12;
  const int month = total % 12 + 1;
  const int last = days_in_month(year, month);
  const int day = end_of_month ? last : (d.day < last ? d.day : last);
  return from_ymd(year, month, day);
}

}  // namespace bond
