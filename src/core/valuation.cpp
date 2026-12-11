#include "core/valuation.hpp"

#include <algorithm>
#include <cmath>

#include "util/error.hpp"

namespace bond {

const char* eligibility_name(Eligibility e) {
  switch (e) {
    case Eligibility::Eligible: return "ELIGIBLE";
    case Eligibility::PaidOnOrBeforeSettlement: return "PAID_ON_OR_BEFORE_SETTLEMENT";
    case Eligibility::ExCoupon: return "EX_COUPON";
  }
  return "?";
}

double grid_position(const Schedule& s, Date d) {
  const auto& g = s.grid;
  auto it = std::upper_bound(g.begin(), g.end(), d);
  if (it == g.begin() || it == g.end())
    throw Diag("MISSING_REFERENCE_PERIOD", "date " + d.str() + " is outside the coupon grid", "",
               s.terms.id);
  const size_t k = static_cast<size_t>(it - g.begin()) - 1;
  double fraction;
  if (is_thirty360(s.terms.day_count)) {
    fraction = thirty360_days(s.terms.day_count, g[k], d, s.terms.day_count_eom) /
               (360.0 / s.terms.frequency);
    fraction = std::clamp(fraction, 0.0, 1.0);
  } else {
    fraction = static_cast<double>(d - g[k]) / (g[k + 1] - g[k]);
  }
  return static_cast<double>(k) + fraction;
}

Settled settle(const Schedule& s, Date settlement) {
  const BondTerms& t = s.terms;
  if (settlement < t.issue)
    throw Diag("SETTLEMENT_BEFORE_ISSUE",
               "settlement " + settlement.str() + " is before issue " + t.issue.str(),
               "settlement", t.id);
  Settled out;
  out.settlement = settlement;
  out.frequency = t.frequency;
  out.flows.reserve(s.coupons.size() + s.principal.size());

  for (const CouponPeriod& c : s.coupons) {
    Cashflow f{FlowKind::Coupon, &c, c.end, c.payment, c.amount};
    if (c.payment <= settlement)
      f.eligibility = Eligibility::PaidOnOrBeforeSettlement;
    else if (c.ex_start && settlement >= *c.ex_start)
      f.eligibility = Eligibility::ExCoupon;

    // Accrued: full coupons still owed for finished periods, plus the running period.
    if (c.end <= settlement) {
      if (f.eligible()) out.accrued += c.amount;
    } else if (c.start <= settlement) {
      const double per_year = c.rate * c.outstanding;
      if (f.eligible())
        out.accrued += per_year * year_fraction(t.day_count, c.start, settlement, t.day_count_eom,
                                                s.reference());
      else
        out.accrued -= per_year * year_fraction(t.day_count, settlement, c.end, t.day_count_eom,
                                                s.reference());
    }
    out.flows.push_back(f);
  }
  for (const PrincipalFlow& p : s.principal) {
    Cashflow f{FlowKind::Principal, nullptr, p.contractual, p.payment, p.amount};
    if (p.payment <= settlement) f.eligibility = Eligibility::PaidOnOrBeforeSettlement;
    out.flows.push_back(f);
  }
  std::stable_sort(out.flows.begin(), out.flows.end(), [](const Cashflow& a, const Cashflow& b) {
    if (a.payment != b.payment) return a.payment < b.payment;
    if (a.contractual != b.contractual) return a.contractual < b.contractual;
    return a.kind < b.kind;
  });

  const double start = grid_position(s, settlement < s.last_payment ? settlement : s.last_payment);
  bool any = false;
  for (Cashflow& f : out.flows) {
    if (!f.eligible()) continue;
    any = true;
    f.yield_years = (grid_position(s, f.payment) - start) / t.frequency;
  }
  // Closed means this buyer is owed nothing more, so there is nothing to accrue either.
  out.closed = !any;
  if (out.closed) out.accrued = 0.0;
  return out;
}

namespace {

void require_cash(const Settled& s) {
  if (s.closed) throw Diag("CLOSED", "no payments remain after settlement");
}

void require_finite(double v) {
  if (!std::isfinite(v))
    throw Diag("NON_FINITE_RESULT", "valuation is outside the representable numerical range");
}

Valuation blank(const Settled& s) {
  Valuation v;
  v.accrued = s.accrued;
  v.flow_pv.assign(s.flows.size(), 0.0);
  v.flow_discount.assign(s.flows.size(), 0.0);
  v.flow_time.assign(s.flows.size(), 0.0);
  return v;
}

}  // namespace

Valuation value_from_yield(const Settled& s, double yield) {
  require_cash(s);
  const double f = s.frequency;
  if (!std::isfinite(yield) || yield < kMinYieldRatio * f || yield > kMaxYield)
    throw Diag("YIELD_OUT_OF_DOMAIN", "yield must be between -0.99 x frequency and 10 (1000%)",
               "yield");
  Valuation v = blank(s);
  const double u = std::log1p(yield / f);
  double first = 0, second = 0;
  for (size_t i = 0; i < s.flows.size(); ++i) {
    const Cashflow& c = s.flows[i];
    if (!c.eligible()) continue;
    const double t = c.yield_years;
    const double df = std::exp(-u * f * t);
    const double pv = c.amount * df;
    v.flow_time[i] = t;
    v.flow_discount[i] = df;
    v.flow_pv[i] = pv;
    v.dirty += pv;
    first += t * pv;
    second += t * (t + 1.0 / f) * pv;
  }
  require_finite(v.dirty);
  v.clean = v.dirty - v.accrued;
  if (v.dirty > 0) {
    const double g = 1.0 + yield / f;
    v.risk.macaulay_duration = first / v.dirty;
    v.risk.modified_duration = v.risk.macaulay_duration / g;
    v.risk.convexity = second / v.dirty / (g * g);
    v.risk.dv01 = v.risk.modified_duration * v.dirty * 1e-4;
    require_finite(v.risk.convexity);
  }
  return v;
}

Valuation value_from_curve(const Settled& s, const Curve& curve, double z_spread) {
  require_cash(s);
  if (!std::isfinite(z_spread) || z_spread < kMinSpread || z_spread > kMaxSpread)
    throw Diag("SPREAD_OUT_OF_DOMAIN", "z-spread must be between -0.99 and 10", "z_spread");
  Valuation v = blank(s);
  const double base = curve.log_discount(s.settlement);
  const double t0 = curve.time(s.settlement);
  double first = 0, second = 0;
  for (size_t i = 0; i < s.flows.size(); ++i) {
    const Cashflow& c = s.flows[i];
    if (!c.eligible()) continue;
    const double tau = curve.time(c.payment) - t0;
    const double df = std::exp(curve.log_discount(c.payment) - base - z_spread * tau);
    const double pv = c.amount * df;
    v.flow_time[i] = tau;
    v.flow_discount[i] = df;
    v.flow_pv[i] = pv;
    v.dirty += pv;
    first += tau * pv;
    second += tau * tau * pv;
  }
  require_finite(v.dirty);
  v.clean = v.dirty - v.accrued;
  if (v.dirty > 0) {
    v.risk.macaulay_duration = first / v.dirty;
    v.risk.modified_duration = v.risk.macaulay_duration;
    v.risk.convexity = second / v.dirty;
    v.risk.dv01 = v.risk.modified_duration * v.dirty * 1e-4;
    require_finite(v.risk.convexity);
  }
  return v;
}

Solve solve_exponential_sum(const std::vector<double>& log_coef, const std::vector<double>& exponent,
                            double target, double lo, double hi) {
  Solve out;
  if (!std::isfinite(target) || target <= 0) {
    out.status = "NON_POSITIVE_PRICE";
    return out;
  }
  if (log_coef.empty()) {
    out.status = "NO_CASHFLOWS";
    return out;
  }
  if (std::all_of(exponent.begin(), exponent.end(), [](double n) { return n == 0.0; })) {
    out.status = "NOT_UNIQUE";  // price does not depend on the unknown
    return out;
  }
  const double log_target = std::log(target);

  // h(x) = ln price(x) - ln target, convex and non-increasing; log-sum-exp avoids overflow.
  auto eval = [&](double x, double& slope) {
    double peak = -HUGE_VAL;
    for (size_t i = 0; i < log_coef.size(); ++i)
      peak = std::max(peak, log_coef[i] - x * exponent[i]);
    double sum = 0, weighted = 0;
    for (size_t i = 0; i < log_coef.size(); ++i) {
      const double e = std::exp(log_coef[i] - x * exponent[i] - peak);
      sum += e;
      weighted += e * exponent[i];
    }
    slope = -weighted / sum;
    return peak + std::log(sum) - log_target;
  };

  double slope = 0;
  if (eval(lo, slope) < 0) {
    out.status = "PRICE_ABOVE_DOMAIN";
    return out;
  }
  if (eval(hi, slope) > 0) {
    out.status = "PRICE_BELOW_DOMAIN";
    return out;
  }
  double x = std::clamp(0.0, lo, hi);
  for (out.iterations = 0; out.iterations < 200; ++out.iterations) {
    const double h = eval(x, slope);
    if (h > 0)
      lo = x;
    else if (h < 0)
      hi = x;
    else
      break;
    double next = slope < 0 ? x - h / slope : 0.5 * (lo + hi);
    if (!(next > lo && next < hi)) next = 0.5 * (lo + hi);
    if (std::fabs(next - x) <= 1e-16 * (1.0 + std::fabs(x))) {
      x = next;
      break;
    }
    x = next;
  }
  out.value = x;
  double price = 0;
  for (size_t i = 0; i < log_coef.size(); ++i) price += std::exp(log_coef[i] - x * exponent[i]);
  out.residual = std::fabs(price - target);
  // 1e-9 per 100 face for ordinary prices; relative 1e-11 for very large ones.
  if (!(out.residual <= std::max(1e-9, 1e-11 * target))) out.status = "NOT_CONVERGED";
  return out;
}

Solve implied_yield(const Settled& s, double dirty) {
  require_cash(s);
  std::vector<double> a, n;
  for (const Cashflow& c : s.flows)
    if (c.eligible() && c.amount > 0) {
      a.push_back(std::log(c.amount));
      n.push_back(c.yield_years * s.frequency);
    }
  const double f = s.frequency;
  Solve r = solve_exponential_sum(a, n, dirty, std::log1p(kMinYieldRatio),
                                  std::log1p(kMaxYield / f));
  if (r.ok()) r.value = f * std::expm1(r.value);  // from continuous to periodic yield
  return r;
}

Solve implied_z_spread(const Settled& s, const Curve& curve, double dirty) {
  require_cash(s);
  std::vector<double> a, n;
  const double base = curve.log_discount(s.settlement);
  const double t0 = curve.time(s.settlement);
  for (const Cashflow& c : s.flows)
    if (c.eligible() && c.amount > 0) {
      a.push_back(std::log(c.amount) + curve.log_discount(c.payment) - base);
      n.push_back(curve.time(c.payment) - t0);
    }
  return solve_exponential_sum(a, n, dirty, kMinSpread, kMaxSpread);
}

}  // namespace bond
