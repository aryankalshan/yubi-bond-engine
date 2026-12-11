#include <limits>
#include <utility>

#include "test.hpp"
#include "util/json.hpp"

using namespace bond;
using test::D;
using test::terms;
using test::weekends;

TEST(schedules_work_at_supported_year_boundaries) {
  for (const auto& dates : {std::pair{"1900-01-15", "1902-01-15"},
                           std::pair{"2297-01-15", "2299-01-15"}})
    for (const int frequency : {1, 2, 4, 12})
      for (const DayCount dc : {DayCount::Act360, DayCount::Act365F, DayCount::ActActIsda,
                               DayCount::ActActIcma, DayCount::Thirty360US,
                               DayCount::Thirty360E}) {
        const Schedule s = build_schedule(terms(dates.first, dates.second, 0.08, frequency, dc),
                                           weekends());
        CHECK(s.coupons.size() == static_cast<size_t>(2 * frequency));
        double cash = 100.0;
        for (const auto& c : s.coupons) cash += c.amount;
        const Settled at_issue = settle(s, D(dates.first));
        CHECK_NEAR(value_from_yield(at_issue, 0).dirty, cash, 1e-10);
        CHECK_NEAR(at_issue.accrued, 0, 0);
        CHECK(settle(s, D(dates.second)).closed);
      }
  // Public input dates stay restricted even though internal reference dates pad
  // the grid outside that range.
  CHECK_DIAG(Date::parse("1899-12-31"), "INVALID_DATE");
  CHECK_DIAG(Date::parse("2300-01-01"), "INVALID_DATE");
}

TEST(zero_coupon_reference_grid_supports_boundary_years) {
  for (const auto& dates : {std::pair{"1900-01-01", "1901-07-23"},
                           std::pair{"2298-01-15", "2299-12-31"}}) {
    BondTerms t = terms(dates.first, dates.second, 0, 2, DayCount::ActActIcma);
    t.type = BondType::Zero;
    const Schedule s = build_schedule(t, weekends());
    CHECK(s.coupons.empty());
    CHECK(s.principal.size() == 1);
    CHECK_NEAR(value_from_yield(settle(s, t.issue), 0).dirty, 100, 0);
    CHECK(settle(s, t.maturity).closed);
  }
}

TEST(amortization_is_scale_invariant_at_extreme_face_values) {
  auto make = [](double face) {
    BondTerms t = terms("2025-01-15", "2028-01-15", 0.08);
    t.type = BondType::Amortizing;
    t.face = face;
    t.amortization = {{D("2026-01-15"), face * .25},
                      {D("2027-01-15"), face * .25},
                      {D("2028-01-15"), face * .5}};
    return build_schedule(t, weekends());
  };
  const Schedule reference = make(1000);
  const double price = value_from_yield(settle(reference, D("2025-01-15")), .07).dirty;
  for (const double face : {1e-308, 1e-250, 1e308, std::numeric_limits<double>::max()}) {
    const Schedule s = make(face);
    double total = 0;
    for (size_t i = 0; i < s.principal.size(); ++i) {
      CHECK(std::isfinite(s.principal[i].amount));
      CHECK_NEAR(s.principal[i].amount, reference.principal[i].amount, 1e-10);
      total += s.principal[i].amount;
    }
    CHECK_NEAR(total, 100, 1e-10);
    CHECK_NEAR(value_from_yield(settle(s, D("2025-01-15")), .07).dirty, price, 1e-10);
  }
}

TEST(json_rejects_malformed_raw_utf8) {
  for (const std::string invalid : {"\x80", "\xC0\xAF", "\xC2", "\xE0\x80\x80",
                                    "\xED\xA0\x80", "\xF4\x90\x80\x80", "\xFF"})
    CHECK_DIAG(json::parse("\"" + invalid + "\"", "utf8-fixture"), "INVALID_JSON");
}

TEST(json_accepts_valid_utf8_and_escaped_surrogate_pairs) {
  const std::string unicode = "\xC3\xA9\xE6\x97\xA5\xF0\x9F\x98\x80";
  CHECK(json::parse("\"" + unicode + "\"", "utf8-fixture").string == unicode);
  CHECK(json::parse("\"\\uD83D\\uDE00\"", "utf8-fixture").string == "\xF0\x9F\x98\x80");
}
