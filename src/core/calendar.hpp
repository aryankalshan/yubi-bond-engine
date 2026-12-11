#pragma once
#include <array>
#include <string>
#include <vector>

#include "core/date.hpp"

namespace bond {

enum class Roll { Unadjusted, Following, ModifiedFollowing, Preceding, ModifiedPreceding };

const char* roll_name(Roll r);
Roll parse_roll(const std::string& s, const std::string& field);

// Weekend rule plus holidays, valid only inside [coverage_start, coverage_end].
struct Calendar {
  std::string id;
  std::string source;
  std::array<bool, 7> weekend{};  // Monday = 0
  Date coverage_start;
  Date coverage_end;
  std::vector<Date> holidays;  // sorted, unique

  bool is_business_day(Date d) const;  // throws CALENDAR_COVERAGE outside coverage
  Date adjust(Date d, Roll roll) const;
  Date minus_business_days(Date d, int n) const;
};

}  // namespace bond
