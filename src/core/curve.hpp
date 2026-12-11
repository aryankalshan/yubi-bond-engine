// Benchmark curve: log-linear discount factors, no extrapolation.
#pragma once
#include <string>
#include <vector>

#include "core/date.hpp"
#include "core/daycount.hpp"

namespace bond {

struct Interp {
  size_t k;  // segment [k, k+1]
  double w;  // weight of node k+1
};

struct Curve {
  std::string id;
  std::string currency;
  Date as_of;
  DayCount time_basis = DayCount::Act365F;
  bool is_default = false;
  std::string quote_type;  // "spot" or "discount", as supplied
  std::vector<double> times;   // times[0] = 0 at as_of
  std::vector<double> log_df;  // log_df[0] = 0
  Date last_date;

  double time(Date d) const;
  Interp locate(Date d) const;  // throws CURVE_COVERAGE outside [as_of, last_date]
  double log_discount(Date d) const;
};

}  // namespace bond
