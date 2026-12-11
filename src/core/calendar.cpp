#include "core/calendar.hpp"

#include <algorithm>

#include "util/error.hpp"

namespace bond {

const char* roll_name(Roll r) {
  switch (r) {
    case Roll::Unadjusted: return "Unadjusted";
    case Roll::Following: return "Following";
    case Roll::ModifiedFollowing: return "ModifiedFollowing";
    case Roll::Preceding: return "Preceding";
    case Roll::ModifiedPreceding: return "ModifiedPreceding";
  }
  return "?";
}

Roll parse_roll(const std::string& s, const std::string& field) {
  for (Roll r : {Roll::Unadjusted, Roll::Following, Roll::ModifiedFollowing, Roll::Preceding,
                 Roll::ModifiedPreceding})
    if (s == roll_name(r)) return r;
  throw Diag("UNSUPPORTED_CONVENTION",
             "unknown roll rule '" + s +
                 "' (use Unadjusted, Following, ModifiedFollowing, Preceding or "
                 "ModifiedPreceding)",
             field);
}

bool Calendar::is_business_day(Date d) const {
  if (d < coverage_start || d > coverage_end)
    throw Diag("CALENDAR_COVERAGE",
               "date " + d.str() + " is outside the calendar coverage " + coverage_start.str() +
                   " to " + coverage_end.str(),
               "calendar", id);
  if (weekend[static_cast<size_t>(d.weekday())]) return false;
  return !std::binary_search(holidays.begin(), holidays.end(), d);
}

Date Calendar::adjust(Date d, Roll roll) const {
  if (roll == Roll::Unadjusted) return d;
  const bool forward = roll == Roll::Following || roll == Roll::ModifiedFollowing;
  const int step = forward ? 1 : -1;
  const bool modified = roll == Roll::ModifiedFollowing || roll == Roll::ModifiedPreceding;
  const int month = d.ymd().month;
  Date out = d;
  while (!is_business_day(out)) {
    out = out.plus_days(step);
    // The opposite direction is required as soon as the month changes. Do not
    // consult coverage for a date whose business-day status cannot affect it.
    if (modified && out.ymd().month != month) {
      out = d;
      while (!is_business_day(out)) out = out.plus_days(-step);
      break;
    }
  }
  return out;
}

Date Calendar::minus_business_days(Date d, int n) const {
  Date out = d;
  while (n > 0) {
    out = out.plus_days(-1);
    if (is_business_day(out)) --n;
  }
  return out;
}

}  // namespace bond
