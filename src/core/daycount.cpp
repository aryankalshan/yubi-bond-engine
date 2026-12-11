#include "core/daycount.hpp"

#include <algorithm>

#include "util/error.hpp"

namespace bond {

const char* day_count_name(DayCount dc) {
  switch (dc) {
    case DayCount::Act360: return "ACT/360";
    case DayCount::Act365F: return "ACT/365F";
    case DayCount::ActActIsda: return "ACT/ACT ISDA";
    case DayCount::ActActIcma: return "ACT/ACT ICMA";
    case DayCount::Thirty360US: return "30U/360";
    case DayCount::Thirty360E: return "30E/360";
  }
  return "?";
}

DayCount parse_day_count(const std::string& s, const std::string& field) {
  if (s == "ACT/360") return DayCount::Act360;
  if (s == "ACT/365F" || s == "ACT/365 FIXED") return DayCount::Act365F;
  if (s == "ACT/ACT ISDA") return DayCount::ActActIsda;
  if (s == "ACT/ACT ICMA" || s == "ACT/ACT ISMA") return DayCount::ActActIcma;
  if (s == "30U/360" || s == "30/360 US") return DayCount::Thirty360US;
  if (s == "30E/360" || s == "EUROBOND") return DayCount::Thirty360E;
  const bool ambiguous = s == "30/360" || s == "ACT/ACT" || s == "ACT/365";
  throw Diag(ambiguous ? "AMBIGUOUS_CONVENTION" : "UNSUPPORTED_CONVENTION",
             "day count '" + s + "' is " + (ambiguous ? "ambiguous" : "not supported") +
                 " (use ACT/360, ACT/365F, ACT/ACT ISDA, ACT/ACT ICMA, 30U/360 or 30E/360)",
             field);
}

bool is_thirty360(DayCount dc) {
  return dc == DayCount::Thirty360US || dc == DayCount::Thirty360E;
}

int thirty360_days(DayCount dc, Date a, Date b, bool eom) {
  const Ymd x = a.ymd();
  const Ymd y = b.ymd();
  int d1 = x.day;
  int d2 = y.day;
  if (dc == DayCount::Thirty360E) {
    d1 = std::min(d1, 30);
    d2 = std::min(d2, 30);
  } else {
    // SIFMA order: February rules first, then the 31st rules.
    if (eom) {
      const bool a_feb_end = x.month == 2 && a.is_end_of_month();
      const bool b_feb_end = y.month == 2 && b.is_end_of_month();
      if (a_feb_end && b_feb_end) d2 = 30;
      if (a_feb_end) d1 = 30;
    }
    if (d2 == 31 && d1 >= 30) d2 = 30;
    if (d1 == 31) d1 = 30;
  }
  return 360 * (y.year - x.year) + 30 * (y.month - x.month) + (d2 - d1);
}

double year_fraction(DayCount dc, Date a, Date b, bool eom, const ReferenceGrid& grid) {
  if (b < a) throw Diag("INVALID_INTERVAL", "day-count interval ends before it starts");
  switch (dc) {
    case DayCount::Act360:
      return (b - a) / 360.0;
    case DayCount::Act365F:
      return (b - a) / 365.0;
    case DayCount::Thirty360US:
    case DayCount::Thirty360E:
      return thirty360_days(dc, a, b, eom) / 360.0;
    case DayCount::ActActIsda: {
      const int ya = a.ymd().year;
      const int yb = b.ymd().year;
      if (ya == yb) return (b - a) / (Date::is_leap(ya) ? 366.0 : 365.0);
      const double head = (Date::from_ymd(ya + 1, 1, 1) - a) / (Date::is_leap(ya) ? 366.0 : 365.0);
      const double tail = (b - Date::from_ymd(yb, 1, 1)) / (Date::is_leap(yb) ? 366.0 : 365.0);
      return head + static_cast<double>(yb - ya - 1) + tail;
    }
    case DayCount::ActActIcma: {
      if (grid.dates == nullptr || grid.dates->size() < 2 || grid.frequency <= 0)
        throw Diag("MISSING_REFERENCE_PERIOD",
                   "ACT/ACT ICMA needs coupon reference periods and a frequency");
      const auto& g = *grid.dates;
      if (a < g.front() || b > g.back())
        throw Diag("MISSING_REFERENCE_PERIOD",
                   "reference periods do not cover " + a.str() + " to " + b.str());
      auto it = std::upper_bound(g.begin(), g.end(), a);
      size_t k = static_cast<size_t>(it - g.begin()) - 1;
      double sum = 0.0;
      for (; k + 1 < g.size() && g[k] < b; ++k) {
        const Date lo = std::max(a, g[k]);
        const Date hi = std::min(b, g[k + 1]);
        sum += static_cast<double>(hi - lo) /
               (static_cast<double>(grid.frequency) * (g[k + 1] - g[k]));
      }
      return sum;
    }
  }
  throw Diag("UNSUPPORTED_CONVENTION", "unsupported day count");
}

}  // namespace bond
