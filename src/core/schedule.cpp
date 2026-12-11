#include <algorithm>
#include <cmath>
#include <chrono>

#include "core/bond.hpp"
#include "util/error.hpp"

namespace bond {

const char* bond_type_name(BondType t) {
  switch (t) {
    case BondType::Fixed: return "fixed";
    case BondType::Zero: return "zero";
    case BondType::Step: return "step";
    case BondType::Amortizing: return "amortizing";
  }
  return "?";
}

namespace {

// Quasi-coupon dates anchor + k*months, from the last one <= issue (minus a spare period)
// to the first one >= maturity (plus a spare period for rolled payment dates).
std::vector<Date> build_grid(Date anchor, int months, bool eom, Date issue, Date maturity) {
  const bool force_eom = eom && anchor.is_end_of_month();
  auto at = [&](int k) {
    // Quasi-coupon reference periods need padding beyond the first/last supported
    // input year. These internal dates are not contractual or payment dates.
    const Ymd a = anchor.ymd();
    const int total = a.year * 12 + a.month - 1 + k * months;
    const int year = total / 12, month = total % 12 + 1;
    const int last = Date::days_in_month(year, month);
    const int day = force_eom ? last : std::min(a.day, last);
    const std::chrono::year_month_day d{std::chrono::year{year},
        std::chrono::month{static_cast<unsigned>(month)},
        std::chrono::day{static_cast<unsigned>(day)}};
    return Date{static_cast<int32_t>(std::chrono::sys_days{d}.time_since_epoch().count())};
  };
  int lo = 0;
  while (at(lo) > issue) --lo;
  while (at(lo) <= issue && at(lo + 1) <= issue) ++lo;
  int hi = 0;
  while (at(hi) < maturity) ++hi;
  while (hi - 1 >= lo && at(hi - 1) >= maturity) --hi;
  std::vector<Date> grid;
  for (int k = lo - 2; k <= hi + 2; ++k) grid.push_back(at(k));
  return grid;
}

bool contains(const std::vector<Date>& v, Date d) {
  return std::binary_search(v.begin(), v.end(), d);
}

size_t index_of(const std::vector<Date>& v, Date d) {
  return static_cast<size_t>(std::lower_bound(v.begin(), v.end(), d) - v.begin());
}

}  // namespace

Schedule build_schedule(const BondTerms& t, const Calendar& cal) {
  const auto bad = [&](const std::string& code, const std::string& msg, const std::string& field) {
    return Diag(code, msg, field, t.id);
  };

  if (!std::isfinite(t.face) || t.face <= 0)
    throw bad("INVALID_TERMS", "face must be positive", "face");
  if (t.maturity <= t.issue)
    throw bad("CONFLICTING_DATES", "maturity_date must be after issue_date", "maturity_date");
  if (t.frequency != 1 && t.frequency != 2 && t.frequency != 4 && t.frequency != 12)
    throw bad("UNSUPPORTED_TERMS", "frequency must be 1, 2, 4 or 12", "frequency");
  if (!std::isfinite(t.coupon_rate) || t.coupon_rate < 0 || t.coupon_rate > 10)
    throw bad("INVALID_TERMS", "coupon_rate must be a decimal between 0 and 10", "coupon_rate");
  if (t.type == BondType::Zero) {
    if (t.coupon_rate != 0)
      throw bad("INVALID_TERMS", "a zero-coupon bond cannot have a coupon rate", "coupon_rate");
    if (!t.steps.empty() || !t.amortization.empty() || t.ex_coupon || t.first_coupon_date ||
        t.penultimate_coupon_date)
      throw bad("UNSUPPORTED_TERMS",
                "zero-coupon bonds take no steps, amortization, ex-coupon or stub dates", "type");
  }
  if (t.type == BondType::Step && t.steps.empty())
    throw bad("INVALID_TERMS", "step bonds need a non-empty step_schedule", "step_schedule");
  if (t.type != BondType::Step && !t.steps.empty())
    throw bad("UNSUPPORTED_TERMS", "step_schedule is only valid for type 'step'", "step_schedule");
  if (t.type == BondType::Amortizing && t.amortization.empty())
    throw bad("INVALID_TERMS", "amortizing bonds need a non-empty amortization", "amortization");
  if (t.type != BondType::Amortizing && !t.amortization.empty())
    throw bad("UNSUPPORTED_TERMS", "amortization is only valid for type 'amortizing'",
              "amortization");

  Schedule s;
  s.terms = t;
  const int months = 12 / t.frequency;
  const Date anchor = t.penultimate_coupon_date.value_or(t.maturity);
  s.grid = build_grid(anchor, months, t.end_of_month, t.issue, t.maturity);

  std::vector<Date> boundaries;  // issue, coupon dates..., maturity
  if (t.type == BondType::Zero) {
    boundaries = {t.issue, t.maturity};
  } else {
    Date first;
    if (t.first_coupon_date) {
      first = *t.first_coupon_date;
      if (first <= t.issue || first > t.maturity)
        throw bad("CONFLICTING_DATES", "first_coupon_date must be after issue and not after maturity",
                  "first_coupon_date");
      if (first != t.maturity && !contains(s.grid, first))
        throw bad("UNSUPPORTED_STUB",
                  "first_coupon_date " + first.str() + " is not on the regular coupon grid",
                  "first_coupon_date");
    } else {
      if (!contains(s.grid, t.issue))
        throw bad("AMBIGUOUS_STUB",
                  "issue_date " + t.issue.str() +
                      " is not a regular coupon boundary; give first_coupon_date",
                  "issue_date");
      first = s.grid[index_of(s.grid, t.issue) + 1];
    }
    Date penultimate = t.maturity;
    if (t.penultimate_coupon_date) {
      penultimate = *t.penultimate_coupon_date;
      if (penultimate >= t.maturity || penultimate < first)
        throw bad("CONFLICTING_DATES",
                  "penultimate_coupon_date must lie between the first coupon and maturity",
                  "penultimate_coupon_date");
    } else if (first < t.maturity && !contains(s.grid, t.maturity)) {
      throw bad("AMBIGUOUS_STUB", "maturity_date is not on the coupon grid",
                "penultimate_coupon_date");
    }

    // Stub length: strictly less than two regular periods.
    if (first < t.maturity || t.first_coupon_date) {
      const size_t i = static_cast<size_t>(
          std::lower_bound(s.grid.begin(), s.grid.end(), first) - s.grid.begin());
      if (i >= 2 && t.issue <= s.grid[i - 2] && contains(s.grid, first))
        throw bad("UNSUPPORTED_STUB", "first period spans two or more regular periods",
                  "first_coupon_date");
    }
    if (t.penultimate_coupon_date) {
      const size_t i = index_of(s.grid, penultimate);
      if (i + 2 < s.grid.size() && t.maturity >= s.grid[i + 2])
        throw bad("UNSUPPORTED_STUB", "last period spans two or more regular periods",
                  "penultimate_coupon_date");
    }

    boundaries.push_back(t.issue);
    boundaries.push_back(first);
    if (first < penultimate) {
      for (size_t i = index_of(s.grid, first) + 1; i < s.grid.size() && s.grid[i] < penultimate; ++i)
        boundaries.push_back(s.grid[i]);
      boundaries.push_back(penultimate);
    }
    if (boundaries.back() < t.maturity) boundaries.push_back(t.maturity);
  }

  std::vector<Date> coupon_ends(boundaries.begin() + 1, boundaries.end());

  // Principal schedule.
  if (t.type == BondType::Amortizing) {
    double total = 0;
    Date previous = t.issue;
    for (size_t i = 0; i < t.amortization.size(); ++i) {
      const Paydown& p = t.amortization[i];
      const std::string field = "amortization[" + std::to_string(i) + "]";
      if (!(p.amount > 0) || !std::isfinite(p.amount))
        throw bad("INVALID_TERMS", "paydown amount must be positive", field);
      if (p.date <= previous)
        throw bad("CONFLICTING_DATES", "paydown dates must be strictly increasing", field);
      if (!contains(coupon_ends, p.date))
        throw bad("UNSUPPORTED_TERMS", "paydown date " + p.date.str() + " is not a coupon date",
                  field);
      previous = p.date;
      total += p.amount;
      if (total > t.face * (1 + 1e-12))
        throw bad("OVER_REDEMPTION", "scheduled principal exceeds face", field);
      // Divide first: 100/face can overflow for a positive subnormal face even
      // though the normalized principal fraction is finite and at most one.
      s.principal.push_back({p.date, cal.adjust(p.date, t.redemption_roll),
                             (p.amount / t.face) * 100.0});
    }
    if (std::fabs(total - t.face) > t.face * 1e-10)
      throw bad("INVALID_TERMS", "scheduled principal must sum to face", "amortization");
    if (previous != t.maturity)
      throw bad("CONFLICTING_DATES", "the last paydown must be on maturity_date", "amortization");
  } else {
    s.principal.push_back({t.maturity, cal.adjust(t.maturity, t.redemption_roll), 100.0});
  }

  // Step dates must start a coupon period.
  for (size_t i = 0; i < t.steps.size(); ++i) {
    const Step& step = t.steps[i];
    const std::string field = "step_schedule[" + std::to_string(i) + "]";
    if (!std::isfinite(step.rate) || step.rate < 0 || step.rate > 10)
      throw bad("INVALID_TERMS", "step rate must be a decimal between 0 and 10", field);
    if (i > 0 && step.from <= t.steps[i - 1].from)
      throw bad("CONFLICTING_DATES", "step dates must be strictly increasing", field);
    if (step.from == t.maturity || !contains(boundaries, step.from))
      throw bad("UNSUPPORTED_TERMS",
                "step date " + step.from.str() + " is not the start of a coupon period", field);
  }

  if (t.type != BondType::Zero) {
    int shortest = 100000;
    for (size_t i = 0; i + 1 < boundaries.size(); ++i) {
      CouponPeriod c;
      c.start = boundaries[i];
      c.end = boundaries[i + 1];
      shortest = std::min(shortest, c.end - c.start);
      c.payment = cal.adjust(c.end, t.coupon_roll);
      c.rate = t.coupon_rate;
      for (const Step& step : t.steps)
        if (step.from <= c.start) c.rate = step.rate;
      double outstanding = 100.0;
      for (const PrincipalFlow& p : s.principal)
        if (p.contractual <= c.start) outstanding -= p.amount;
      c.outstanding = std::max(outstanding, 0.0);
      c.accrual_fraction =
          year_fraction(t.day_count, c.start, c.end, t.day_count_eom, s.reference());
      c.amount = c.rate * c.outstanding * c.accrual_fraction;
      c.irregular = !(contains(s.grid, c.start) && contains(s.grid, c.end) &&
                      index_of(s.grid, c.end) == index_of(s.grid, c.start) + 1);
      s.coupons.push_back(c);
    }
    if (t.ex_coupon) {
      const int n = t.ex_coupon->days;
      if (n < 0 || n > 60 || n >= shortest)
        throw bad("UNSUPPORTED_TERMS",
                  "ex_coupon.days must be between 0 and 60 and shorter than every coupon period",
                  "ex_coupon");
      for (CouponPeriod& c : s.coupons)
        c.ex_start = t.ex_coupon->business_days ? cal.minus_business_days(c.payment, n)
                                                : c.payment.plus_days(-n);
    }
  }

  s.last_payment = s.principal.back().payment;
  for (const auto& c : s.coupons) s.last_payment = std::max(s.last_payment, c.payment);
  return s;
}

}  // namespace bond
