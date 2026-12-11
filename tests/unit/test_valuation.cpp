// F3-F6: entitlement, pricing, inverses and rate risk.
#include "test.hpp"

using namespace bond;
using test::curve;
using test::D;
using test::terms;
using test::weekends;

namespace {

Schedule make(const BondTerms& t) { return build_schedule(t, weekends()); }

// A seeded mix of instruments for property tests.
BondTerms random_terms(test::Rng& rng) {
  const int frequency = std::vector<int>{1, 2, 4, 12}[static_cast<size_t>(rng.range(0, 3))];
  const DayCount dc = static_cast<DayCount>(rng.range(0, 5));
  const Date issue = Date::from_ymd(rng.range(2020, 2026), rng.range(1, 12), rng.range(1, 28));
  const int years = rng.range(1, 40);
  const Date maturity = issue.add_months(12 * years, false);
  BondTerms t = terms("2020-01-01", "2021-01-01", rng.uniform(0.0, 0.14), frequency, dc);
  t.issue = issue;
  t.maturity = maturity;
  t.day_count_eom = rng.range(0, 1) == 1;
  t.coupon_roll = static_cast<Roll>(rng.range(0, 4));
  t.redemption_roll = static_cast<Roll>(rng.range(0, 4));
  if (rng.range(0, 5) == 0) {
    t.type = BondType::Zero;
    t.coupon_rate = 0;
  } else if (rng.range(0, 3) == 0) {
    t.type = BondType::Amortizing;
    t.amortization = {{maturity.add_months(-12 / frequency, false), 40}, {maturity, 60}};
    if (years == 1 && frequency == 1) {
      t.type = BondType::Fixed;
      t.amortization.clear();
    }
  } else if (rng.range(0, 3) == 0) {
    t.ex_coupon = ExCoupon{rng.range(0, 20), rng.range(0, 1) == 1};
  }
  return t;
}

}  // namespace

TEST(hand_calculated_reference_bond) {
  // Two annual 5% coupons, settled on issue, 6% yield.
  const Schedule s = make(terms("2024-01-15", "2026-01-15", 0.05, 1));
  const Settled st = settle(s, D("2024-01-15"));
  const Valuation v = value_from_yield(st, 0.06);
  const double expected = 5.0 / 1.06 + 105.0 / (1.06 * 1.06);
  CHECK_NEAR(v.dirty, expected, 1e-12);
  CHECK_NEAR(v.dirty, 98.16660733357067, 1e-11);
  CHECK_NEAR(v.accrued, 0.0, 0.0);
  CHECK_NEAR(v.risk.macaulay_duration, (5.0 / 1.06 + 2 * 105.0 / 1.1236) / expected, 1e-12);
}

TEST(par_when_yield_equals_coupon) {
  for (const DayCount dc : {DayCount::Thirty360E, DayCount::Thirty360US, DayCount::ActActIcma})
    for (const int f : {1, 2, 4, 12}) {
      const Schedule s = make(terms("2025-03-15", "2032-03-15", 0.0825, f, dc));
      for (const CouponPeriod& c : s.coupons) {
        const Valuation v = value_from_yield(settle(s, c.start), 0.0825);
        CHECK_NEAR(v.dirty, 100.0, 1e-10);
        CHECK_NEAR(v.clean, 100.0, 1e-10);
      }
    }
}

TEST(zero_coupon_and_one_period_prices) {
  BondTerms z = terms("2026-01-15", "2031-01-15", 0.0);
  z.type = BondType::Zero;
  const Schedule s = make(z);
  CHECK_NEAR(value_from_yield(settle(s, D("2026-01-15")), 0.08).dirty, 100 / std::pow(1.04, 10),
             1e-12);
  const Schedule one = make(terms("2026-01-15", "2026-07-15", 0.08));
  CHECK_NEAR(value_from_yield(settle(one, D("2026-04-15")), 0.08).dirty, 104 / std::pow(1.04, 0.5),
             1e-12);
}

TEST(accrued_interest_mid_period) {
  const Schedule s = make(terms("2026-01-15", "2028-01-15", 0.08));
  CHECK_NEAR(settle(s, D("2026-04-15")).accrued, 2.0, 1e-12);
  CHECK_NEAR(settle(s, D("2026-07-15")).accrued, 0.0, 0.0);  // coupon day: cash excluded
  CHECK_NEAR(settle(s, D("2026-07-14")).accrued, 8.0 * 179 / 360, 1e-12);
}

TEST(settlement_boundaries) {
  const Schedule s = make(terms("2026-01-15", "2027-01-15", 0.08));
  CHECK_DIAG(settle(s, D("2026-01-14")), "SETTLEMENT_BEFORE_ISSUE");
  CHECK(!settle(s, D("2026-01-15")).closed);
  const Settled last = settle(s, D("2027-01-14"));
  CHECK(!last.closed);
  const Settled done = settle(s, D("2027-01-15"));
  CHECK(done.closed);
  CHECK_NEAR(done.accrued, 0, 0);
  CHECK(settle(s, D("2040-01-01")).closed);
  CHECK_DIAG(value_from_yield(done, 0.05), "CLOSED");
  CHECK_DIAG(implied_yield(done, 100), "CLOSED");
}

TEST(pending_payment_after_accrual_boundary) {
  // 15 Aug 2026 is a Saturday: the coupon is paid on Monday the 17th.
  BondTerms t = terms("2026-02-15", "2028-02-15", 0.08);
  t.coupon_roll = Roll::Following;
  const Schedule s = make(t);
  const Settled weekend = settle(s, D("2026-08-16"));
  CHECK(weekend.flows.front().eligible());
  CHECK_NEAR(weekend.accrued, 4.0 + 8.0 * 1 / 360, 1e-12);
  const Settled paid = settle(s, D("2026-08-17"));
  CHECK(!paid.flows.front().eligible());
  // Clean price does not jump by a whole coupon when the cash is paid.
  const double before = value_from_yield(weekend, 0.08).clean;
  const double after = value_from_yield(paid, 0.08).clean;
  CHECK_NEAR(before, after, 0.01);
}

TEST(shifted_redemption_after_maturity_stays_pending) {
  BondTerms t = terms("2025-08-15", "2026-08-15", 0.08);  // matures on a Saturday
  t.coupon_roll = t.redemption_roll = Roll::Following;
  const Schedule s = make(t);
  const Settled pending = settle(s, D("2026-08-15"));
  CHECK(!pending.closed);
  CHECK_NEAR(pending.accrued, 4.0, 1e-12);
  const Valuation v = value_from_yield(pending, 0.08);
  CHECK_NEAR(v.dirty, 104 / std::pow(1.04, 2.0 / 180), 1e-10);
  CHECK(settle(s, D("2026-08-17")).closed);
}

TEST(ex_coupon_entitlement_and_negative_accrued) {
  BondTerms t = terms("2026-01-15", "2028-01-15", 0.072);
  t.ex_coupon = ExCoupon{10, false};
  const Schedule s = make(t);
  const Settled before = settle(s, D("2026-07-04"));
  CHECK(before.flows.front().eligibility == Eligibility::Eligible);
  CHECK(before.accrued > 0);
  const Settled at = settle(s, D("2026-07-05"));  // the ex date is inclusive
  CHECK(at.flows.front().eligibility == Eligibility::ExCoupon);
  CHECK_NEAR(at.accrued, -7.2 * 10 / 360, 1e-12);
  const Valuation v = value_from_yield(at, 0.07);
  CHECK_NEAR(v.dirty, v.clean + v.accrued, 1e-12);
  CHECK(v.dirty < v.clean);
}

TEST(price_falls_and_is_convex_in_yield) {
  test::Rng rng{11};
  int checked = 0;
  for (int i = 0; i < 1500; ++i) {
    const Schedule s = make(random_terms(rng));
    const Date settlement = s.terms.issue.plus_days(rng.range(0, 300));
    const Settled st = settle(s, settlement);
    if (st.closed || st.flows.back().yield_years < 0.1) continue;
    const double y = rng.uniform(-0.05, 0.25), h = 0.002;
    const double lo = value_from_yield(st, y - h).dirty;
    const Valuation mid = value_from_yield(st, y);
    const double hi = value_from_yield(st, y + h).dirty;
    CHECK_MSG(lo > mid.dirty && mid.dirty > hi, "seed 11 case " << i);
    CHECK_MSG(lo - 2 * mid.dirty + hi > 0, "seed 11 case " << i);
    CHECK_MSG(mid.risk.convexity > 0 && mid.risk.dv01 > 0, "seed 11 case " << i);
    CHECK_MSG(std::fabs(mid.dirty - mid.clean - mid.accrued) < 1e-9, "seed 11 case " << i);
    ++checked;
  }
  CHECK(checked > 1000);
}

TEST(yield_and_spread_round_trips) {
  test::Rng rng{22};
  const Curve c = curve("2019-12-31", 0.065, 0.0002);
  int checked = 0;
  for (int i = 0; i < 2000; ++i) {
    const Schedule s = make(random_terms(rng));
    const Settled st = settle(s, s.terms.issue.plus_days(rng.range(0, 300)));
    if (st.closed || st.flows.back().yield_years < 0.1) continue;
    const double y = rng.uniform(-0.08, 0.40);
    const double target = value_from_yield(st, y).dirty;
    if (target <= 0) continue;
    const Solve r = implied_yield(st, target);
    const double tolerance = std::max(1e-9, 1e-11 * target);
    CHECK_MSG(r.ok(), "seed 22 case " << i << " status " << r.status);
    if (r.ok())
      CHECK_MSG(std::fabs(value_from_yield(st, r.value).dirty - target) <= tolerance,
                "seed 22 case " << i);
    const double z = rng.uniform(-0.05, 0.20);
    const double spread_price = value_from_curve(st, c, z).dirty;
    const Solve q = implied_z_spread(st, c, spread_price);
    CHECK_MSG(q.ok(), "seed 22 z case " << i << " status " << q.status);
    if (q.ok())
      CHECK_MSG(std::fabs(value_from_curve(st, c, q.value).dirty - spread_price) <=
                    std::max(1e-9, 1e-11 * spread_price),
                "seed 22 z case " << i);
    ++checked;
  }
  CHECK(checked > 1500);
}

TEST(extreme_but_valid_inverses) {
  BondTerms z = terms("2026-01-15", "2076-01-15", 0.0);
  z.type = BondType::Zero;
  const Schedule s = make(z);
  const Settled st = settle(s, D("2026-01-15"));
  for (const double y : {-1.5, -0.5, 0.0, 0.5, 3.0, 9.9}) {
    const double price = value_from_yield(st, y).dirty;
    const Solve r = implied_yield(st, price);
    CHECK_MSG(r.ok(), "y " << y << " " << r.status);
    CHECK_NEAR(r.value, y, 1e-9 * (1 + std::fabs(y)));
  }
  const Schedule low = make(terms("2026-01-15", "2076-01-15", 0.0001, 12));
  const Settled sl = settle(low, D("2026-01-15"));
  CHECK(implied_yield(sl, 1e-3).ok());
  CHECK(implied_yield(sl, 1e6).ok());
}

TEST(no_admissible_inverse_is_a_status) {
  const Schedule s = make(terms("2026-01-15", "2027-01-15", 0.08));
  const Settled st = settle(s, D("2026-01-15"));
  CHECK(implied_yield(st, 0).status == "NON_POSITIVE_PRICE");
  CHECK(implied_yield(st, -5).status == "NON_POSITIVE_PRICE");
  CHECK(implied_yield(st, 1e9).status == "PRICE_ABOVE_DOMAIN");
  CHECK(implied_yield(st, 1e-9).status == "PRICE_BELOW_DOMAIN");
  CHECK_DIAG(value_from_yield(st, -2.0), "YIELD_OUT_OF_DOMAIN");
  CHECK_DIAG(value_from_yield(st, 11.0), "YIELD_OUT_OF_DOMAIN");
  CHECK_DIAG(value_from_yield(st, std::nan("")), "YIELD_OUT_OF_DOMAIN");
  // Only cash left is one day away yet zero 30E/360 days: price does not depend on yield.
  const Schedule e = make(terms("2025-07-31", "2026-07-31", 0.08, 2));
  const Settled flat = settle(e, D("2026-07-30"));
  CHECK(implied_yield(flat, 104).status == "NOT_UNIQUE");
}

TEST(yield_risk_matches_bump_and_reprice) {
  const Schedule s = make(terms("2025-03-15", "2040-03-15", 0.075, 2, DayCount::Act365F));
  const Settled st = settle(s, D("2026-12-14"));
  const double y = 0.071, h = 1e-5;
  const Valuation v = value_from_yield(st, y);
  const double down = value_from_yield(st, y - h).dirty, up = value_from_yield(st, y + h).dirty;
  CHECK_NEAR(v.risk.modified_duration, (down - up) / (2 * h) / v.dirty, 1e-7);
  CHECK_NEAR(v.risk.convexity, (down - 2 * v.dirty + up) / (h * h) / v.dirty, 1e-3);
  CHECK_NEAR(v.risk.dv01, v.dirty - value_from_yield(st, y + 1e-4).dirty, 1e-4);
}

TEST(curve_risk_matches_bump_and_reprice) {
  const Schedule s = make(terms("2025-03-15", "2040-03-15", 0.075));
  const Settled st = settle(s, D("2026-12-14"));
  const Curve c = curve("2026-12-11", 0.065);
  const double h = 1e-5;
  const Valuation v = value_from_curve(st, c, 0);
  const double down = value_from_curve(st, c, -h).dirty, up = value_from_curve(st, c, h).dirty;
  CHECK_NEAR(v.risk.modified_duration, (down - up) / (2 * h) / v.dirty, 1e-7);
  CHECK_NEAR(v.risk.convexity, (down - 2 * v.dirty + up) / (h * h) / v.dirty, 1e-3);
}

TEST(log_linear_interpolation_and_coverage) {
  Curve c;
  c.id = "C";
  c.as_of = D("2026-01-01");
  c.times = {0.0, 1.0, 3.0};
  c.log_df = {0.0, std::log(0.9), std::log(0.7)};
  c.last_date = c.as_of.plus_days(3 * 365);
  CHECK_NEAR(std::exp(c.log_discount(c.as_of.plus_days(2 * 365))), std::sqrt(0.9 * 0.7), 1e-15);
  CHECK_NEAR(std::exp(c.log_discount(c.as_of.plus_days(365))), 0.9, 1e-15);
  CHECK_NEAR(std::exp(c.log_discount(c.last_date)), 0.7, 1e-15);
  CHECK_DIAG(c.log_discount(c.last_date.plus_days(1)), "CURVE_COVERAGE");
  CHECK_DIAG(c.log_discount(c.as_of.plus_days(-1)), "CURVE_COVERAGE");
}

TEST(negative_rates_and_spreads) {
  const Schedule s = make(terms("2026-01-15", "2031-01-15", 0.01));
  const Settled st = settle(s, D("2026-01-15"));
  const Curve c = curve("2026-01-15", -0.01);
  CHECK(std::exp(c.log_df[5]) > 1.0);
  const Valuation v = value_from_curve(st, c, 0);
  CHECK(v.dirty > 105);
  const Solve y = implied_yield(st, v.dirty);
  CHECK(y.ok() && y.value < 0);
  const Solve z = implied_z_spread(st, curve("2026-01-15", 0.07), v.dirty);
  CHECK(z.ok() && z.value < 0);
}

TEST(curve_prices_are_stated_at_settlement) {
  const Schedule s = make(terms("2026-01-15", "2027-01-15", 0.08));
  const Settled st = settle(s, D("2026-03-16"));
  const Curve c = curve("2026-01-15", 0.05);
  double expected = 0;
  for (const Cashflow& f : st.flows)
    expected += f.amount * std::exp(-0.05 * (c.time(f.payment) - c.time(st.settlement)));
  CHECK_NEAR(value_from_curve(st, c, 0).dirty, expected, 1e-12);
}
