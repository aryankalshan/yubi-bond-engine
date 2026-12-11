// F2, F3: dates, rolls, day counts, stubs, principal and ex-coupon schedules.
#include "test.hpp"

using namespace bond;
using test::D;
using test::terms;
using test::weekends;

TEST(dates_are_strict) {
  CHECK_DIAG(Date::parse("2023-02-29"), "INVALID_DATE");
  CHECK_DIAG(Date::parse("2023-13-01"), "INVALID_DATE");
  CHECK_DIAG(Date::parse("2023-1-01"), "INVALID_DATE");
  CHECK_DIAG(Date::parse("2023/01/01"), "INVALID_DATE");
  CHECK_DIAG(Date::parse("1899-12-31"), "INVALID_DATE");
  CHECK(D("2024-02-29").str() == "2024-02-29");
  CHECK(D("2000-02-29").str() == "2000-02-29");
  CHECK_DIAG(Date::parse("2100-02-29"), "INVALID_DATE");
  CHECK(D("2026-12-11").weekday() == 4);  // Friday
}

TEST(month_arithmetic_keeps_the_anchor) {
  const Date jan31 = D("2024-01-31");
  CHECK(jan31.add_months(1, false) == D("2024-02-29"));
  CHECK(jan31.add_months(2, false) == D("2024-03-31"));
  CHECK(jan31.add_months(13, false) == D("2025-02-28"));
  CHECK(D("2023-02-28").add_months(6, false) == D("2023-08-28"));
  CHECK(D("2023-02-28").add_months(6, true) == D("2023-08-31"));
}

TEST(roll_rules) {
  const Calendar c = weekends({"2025-12-31", "2026-01-01", "2026-01-02"});
  CHECK(c.adjust(D("2025-12-31"), Roll::Following) == D("2026-01-05"));
  CHECK(c.adjust(D("2025-12-31"), Roll::ModifiedFollowing) == D("2025-12-30"));
  CHECK(c.adjust(D("2026-01-02"), Roll::Preceding) == D("2025-12-30"));
  CHECK(c.adjust(D("2026-01-02"), Roll::ModifiedPreceding) == D("2026-01-05"));
  CHECK(c.adjust(D("2026-01-03"), Roll::Unadjusted) == D("2026-01-03"));
  CHECK(c.minus_business_days(D("2026-01-05"), 1) == D("2025-12-30"));
}

TEST(calendar_coverage_is_enforced) {
  Calendar c = weekends();
  c.coverage_end = D("2027-12-31");
  CHECK_DIAG(c.adjust(D("2028-01-03"), Roll::Following), "CALENDAR_COVERAGE");
  BondTerms t = terms("2026-01-15", "2029-01-15", 0.07);
  CHECK(build_schedule(t, c).coupons.size() == 6);  // Unadjusted never consults the calendar
  t.coupon_roll = Roll::Following;
  CHECK_DIAG(build_schedule(t, c), "CALENDAR_COVERAGE");
}

TEST(modified_roll_reverses_before_leaving_covered_month) {
  Calendar c = weekends();
  c.coverage_start = D("2026-01-01");
  c.coverage_end = D("2026-01-31");
  CHECK(c.adjust(D("2026-01-31"), Roll::ModifiedFollowing) == D("2026-01-30"));
  CHECK_DIAG(c.adjust(D("2026-01-31"), Roll::Following), "CALENDAR_COVERAGE");
  c.coverage_start = D("2026-02-01");
  c.coverage_end = D("2026-02-28");
  CHECK(c.adjust(D("2026-02-01"), Roll::ModifiedPreceding) == D("2026-02-02"));
  CHECK_DIAG(c.adjust(D("2026-02-01"), Roll::Preceding), "CALENDAR_COVERAGE");
  // Coverage must still be enforced when the original date itself is absent.
  CHECK_DIAG(c.adjust(D("2026-01-31"), Roll::ModifiedFollowing), "CALENDAR_COVERAGE");
}

TEST(day_count_fixtures) {
  CHECK_NEAR(year_fraction(DayCount::Act360, D("2024-01-01"), D("2024-07-01")), 182.0 / 360, 1e-15);
  CHECK_NEAR(year_fraction(DayCount::Act365F, D("2024-01-01"), D("2024-07-01")), 182.0 / 365,
             1e-15);
  // Cross-year ISDA: 61 days in 2023, 60 days in leap 2024.
  CHECK_NEAR(year_fraction(DayCount::ActActIsda, D("2023-11-01"), D("2024-03-01")),
             61.0 / 365 + 60.0 / 366, 1e-15);
  // End-of-February treatment, with and without the end-of-month rule.
  const Date feb = D("2025-02-28"), aug = D("2025-08-31");
  CHECK(thirty360_days(DayCount::Thirty360US, feb, aug, true) == 180);
  CHECK(thirty360_days(DayCount::Thirty360US, feb, aug, false) == 183);
  CHECK(thirty360_days(DayCount::Thirty360E, feb, aug, false) == 182);
  CHECK(thirty360_days(DayCount::Thirty360US, feb, D("2026-02-28"), true) == 360);
  CHECK(thirty360_days(DayCount::Thirty360US, D("2025-01-31"), D("2025-03-31"), false) == 60);
}

TEST(icma_needs_reference_periods) {
  CHECK_DIAG(year_fraction(DayCount::ActActIcma, D("2025-01-01"), D("2025-03-01")),
             "MISSING_REFERENCE_PERIOD");
  const std::vector<Date> g = {D("2024-11-15"), D("2025-05-15"), D("2025-11-15")};
  // Long period spanning two quasi periods: each is weighted by its own length.
  CHECK_NEAR(year_fraction(DayCount::ActActIcma, D("2025-02-15"), D("2025-11-15"), false, {&g, 2}),
             89.0 / (2 * 181) + 0.5, 1e-15);
}

TEST(ambiguous_conventions_are_rejected) {
  CHECK_DIAG(parse_day_count("30/360", "x"), "AMBIGUOUS_CONVENTION");
  CHECK_DIAG(parse_day_count("ACT/ACT", "x"), "AMBIGUOUS_CONVENTION");
  CHECK_DIAG(parse_day_count("ACT/364", "x"), "UNSUPPORTED_CONVENTION");
  CHECK(parse_day_count("EUROBOND", "x") == DayCount::Thirty360E);
  CHECK_DIAG(parse_roll("Nearest", "x"), "UNSUPPORTED_CONVENTION");
}

TEST(end_of_month_schedule_across_leap_february) {
  BondTerms t = terms("2023-08-31", "2025-08-31", 0.06);
  t.end_of_month = true;
  const Schedule s = build_schedule(t, weekends());
  CHECK(s.coupons.size() == 4);
  CHECK(s.coupons[0].end == D("2024-02-29"));
  CHECK(s.coupons[1].end == D("2024-08-31"));
  CHECK(s.coupons[2].end == D("2025-02-28"));
  CHECK(s.coupons[3].end == D("2025-08-31"));
}

TEST(short_and_long_stubs) {
  const Calendar c = weekends();
  auto build = [&](const char* issue, const char* maturity, const char* first,
                   const char* penultimate) {
    BondTerms t = terms(issue, maturity, 0.07, 2, DayCount::ActActIcma);
    if (first) t.first_coupon_date = D(first);
    if (penultimate) t.penultimate_coupon_date = D(penultimate);
    return build_schedule(t, c);
  };
  const Schedule short_front = build("2026-02-10", "2028-05-15", "2026-05-15", nullptr);
  CHECK(short_front.coupons.front().irregular);
  CHECK(short_front.coupons.front().accrual_fraction < 0.5);
  const Schedule long_front = build("2026-01-10", "2028-09-15", "2026-09-15", nullptr);
  CHECK(long_front.coupons.front().irregular);
  CHECK(long_front.coupons.front().accrual_fraction > 0.5);
  const Schedule short_back = build("2026-03-15", "2028-05-15", nullptr, "2028-03-15");
  CHECK(short_back.coupons.back().irregular);
  CHECK(short_back.coupons.back().accrual_fraction < 0.5);
  const Schedule long_back = build("2026-03-15", "2028-06-15", nullptr, "2027-09-15");
  CHECK(long_back.coupons.back().irregular);
  CHECK(long_back.coupons.back().start == D("2027-09-15"));
  CHECK(long_back.coupons.back().accrual_fraction > 0.5);
  const Schedule both = build("2026-01-10", "2030-06-15", "2026-09-15", "2029-09-15");
  CHECK(both.coupons.front().irregular && both.coupons.back().irregular);
  for (size_t i = 1; i + 1 < both.coupons.size(); ++i) CHECK(!both.coupons[i].irregular);
}

TEST(unsupported_stubs_are_rejected) {
  const Calendar c = weekends();
  CHECK_DIAG(build_schedule(terms("2026-02-10", "2028-05-15", 0.07), c), "AMBIGUOUS_STUB");
  BondTerms off_grid = terms("2026-01-10", "2028-09-15", 0.07);
  off_grid.first_coupon_date = D("2026-08-01");
  CHECK_DIAG(build_schedule(off_grid, c), "UNSUPPORTED_STUB");
  BondTerms too_long = terms("2026-01-10", "2029-09-15", 0.07);
  too_long.first_coupon_date = D("2027-03-15");
  CHECK_DIAG(build_schedule(too_long, c), "UNSUPPORTED_STUB");
  BondTerms long_back = terms("2026-03-15", "2029-04-15", 0.07);
  long_back.penultimate_coupon_date = D("2027-09-15");
  CHECK_DIAG(build_schedule(long_back, c), "UNSUPPORTED_STUB");
}

TEST(coupon_and_redemption_roll_independently) {
  BondTerms t = terms("2025-08-15", "2027-08-15", 0.07);
  t.coupon_roll = Roll::Following;
  t.redemption_roll = Roll::Preceding;
  const Schedule s = build_schedule(t, weekends());
  CHECK(s.coupons.back().payment == D("2027-08-16"));
  CHECK(s.principal.back().payment == D("2027-08-13"));
  // The contractual grid does not move.
  CHECK(s.coupons.back().end == D("2027-08-15"));
  CHECK_NEAR(s.coupons.back().amount, 3.5, 1e-12);
}

TEST(amortization_conserves_principal) {
  BondTerms t = terms("2025-01-15", "2028-01-15", 0.08);
  t.type = BondType::Amortizing;
  t.face = 1000;
  t.amortization = {{D("2026-01-15"), 300}, {D("2027-01-15"), 300}, {D("2028-01-15"), 400}};
  const Schedule s = build_schedule(t, weekends());
  double total = 0;
  for (const auto& p : s.principal) total += p.amount;
  CHECK_NEAR(total, 100.0, 1e-12);
  CHECK_NEAR(s.coupons[0].outstanding, 100, 1e-12);
  CHECK_NEAR(s.coupons[2].outstanding, 70, 1e-12);
  CHECK_NEAR(s.coupons[2].amount, 70 * 0.04, 1e-12);
  CHECK_NEAR(s.coupons.back().outstanding, 40, 1e-12);

  BondTerms over = t;
  over.amortization[2].amount = 500;
  CHECK_DIAG(build_schedule(over, weekends()), "OVER_REDEMPTION");
  BondTerms under = t;
  under.amortization[2].amount = 100;
  CHECK_DIAG(build_schedule(under, weekends()), "INVALID_TERMS");
  BondTerms off_date = t;
  off_date.amortization[0].date = D("2026-02-15");
  CHECK_DIAG(build_schedule(off_date, weekends()), "UNSUPPORTED_TERMS");
  BondTerms negative = t;
  negative.amortization[0].amount = -300;
  CHECK_DIAG(build_schedule(negative, weekends()), "INVALID_TERMS");
}

TEST(step_coupons_change_on_period_boundaries) {
  BondTerms t = terms("2025-01-15", "2029-01-15", 0.05, 1);
  t.type = BondType::Step;
  t.steps = {{D("2027-01-15"), 0.07}, {D("2028-01-15"), 0.04}};
  const Schedule s = build_schedule(t, weekends());
  CHECK_NEAR(s.coupons[0].amount, 5, 1e-12);
  CHECK_NEAR(s.coupons[1].amount, 5, 1e-12);
  CHECK_NEAR(s.coupons[2].amount, 7, 1e-12);
  CHECK_NEAR(s.coupons[3].amount, 4, 1e-12);
  t.steps = {{D("2027-02-01"), 0.07}};
  CHECK_DIAG(build_schedule(t, weekends()), "UNSUPPORTED_TERMS");
}

TEST(invalid_terms) {
  const Calendar c = weekends();
  CHECK_DIAG(build_schedule(terms("2026-01-15", "2025-01-15", 0.07), c), "CONFLICTING_DATES");
  CHECK_DIAG(build_schedule(terms("2026-01-15", "2028-01-15", 0.07, 3), c), "UNSUPPORTED_TERMS");
  CHECK_DIAG(build_schedule(terms("2026-01-15", "2028-01-15", -0.01), c), "INVALID_TERMS");
  BondTerms face = terms("2026-01-15", "2028-01-15", 0.07);
  face.face = -100;
  CHECK_DIAG(build_schedule(face, c), "INVALID_TERMS");
  BondTerms zero = terms("2026-01-15", "2028-01-15", 0.07);
  zero.type = BondType::Zero;
  CHECK_DIAG(build_schedule(zero, c), "INVALID_TERMS");
}

TEST(zero_coupon_generates_principal_only) {
  BondTerms t = terms("2026-02-10", "2031-07-23", 0.0);
  t.type = BondType::Zero;
  const Schedule s = build_schedule(t, weekends());
  CHECK(s.coupons.empty());
  CHECK(s.principal.size() == 1);
}

TEST(ex_coupon_dates_calendar_and_business_days) {
  BondTerms t = terms("2026-01-15", "2028-01-15", 0.07);
  t.coupon_roll = Roll::Following;
  t.ex_coupon = ExCoupon{7, false};
  const Schedule a = build_schedule(t, weekends());
  CHECK(a.coupons[0].payment == D("2026-07-15"));
  CHECK(*a.coupons[0].ex_start == D("2026-07-08"));
  t.ex_coupon = ExCoupon{7, true};
  const Schedule b = build_schedule(t, weekends());
  CHECK(*b.coupons[0].ex_start == D("2026-07-06"));
}
