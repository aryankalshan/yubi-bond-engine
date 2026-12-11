#pragma once
#include <string>
#include <vector>

#include "core/date.hpp"

namespace bond {

enum class DayCount { Act360, Act365F, ActActIsda, ActActIcma, Thirty360US, Thirty360E };

const char* day_count_name(DayCount dc);
DayCount parse_day_count(const std::string& s, const std::string& field);
bool is_thirty360(DayCount dc);

// Day numerator under a 30/360 rule. `eom` selects the SIFMA end-of-February rules (30U only).
int thirty360_days(DayCount dc, Date a, Date b, bool eom);

// Quasi-coupon boundaries (strictly increasing) and the coupon frequency, for Act/Act ICMA.
struct ReferenceGrid {
  const std::vector<Date>* dates = nullptr;
  int frequency = 0;
};

// Accrual fraction for a <= b. Act/Act ICMA requires a reference grid covering [a, b].
double year_fraction(DayCount dc, Date a, Date b, bool eom = false,
                     const ReferenceGrid& grid = {});

}  // namespace bond
