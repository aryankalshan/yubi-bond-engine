#include "core/curve.hpp"

#include <algorithm>

#include "util/error.hpp"

namespace bond {

double Curve::time(Date d) const { return year_fraction(time_basis, as_of, d); }

Interp Curve::locate(Date d) const {
  if (d < as_of)
    throw Diag("CURVE_COVERAGE",
               "date " + d.str() + " is before the curve as-of date " + as_of.str(), "curve", id);
  if (d > last_date)
    throw Diag("CURVE_COVERAGE",
               "missing horizon: " + d.str() + " is beyond the last pillar " + last_date.str(),
               "curve", id);
  const double t = time(d);
  auto it = std::upper_bound(times.begin(), times.end(), t);
  size_t k = static_cast<size_t>(it - times.begin());
  k = k == 0 ? 0 : k - 1;
  if (k + 1 >= times.size()) k = times.size() - 2;
  return Interp{k, (t - times[k]) / (times[k + 1] - times[k])};
}

double Curve::log_discount(Date d) const {
  const Interp i = locate(d);
  return (1.0 - i.w) * log_df[i.k] + i.w * log_df[i.k + 1];
}

}  // namespace bond
