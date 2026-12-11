// Small test harness plus fixtures shared by the unit tests.
#pragma once
#include <cmath>
#include <functional>
#include <sstream>
#include <string>
#include <vector>

#include "core/bond.hpp"
#include "core/valuation.hpp"
#include "util/error.hpp"

namespace test {

struct Case {
  const char* name;
  void (*run)();
};
std::vector<Case>& registry();
void fail(const char* file, int line, const std::string& message);

struct Register {
  Register(const char* name, void (*run)()) { registry().push_back({name, run}); }
};

#define TEST(name)                                         \
  static void name();                                      \
  static const test::Register name##_registered(#name, name); \
  static void name()

#define CHECK(cond)                                    \
  do {                                                 \
    if (!(cond)) test::fail(__FILE__, __LINE__, #cond); \
  } while (0)

#define CHECK_MSG(cond, msg)                                                   \
  do {                                                                         \
    if (!(cond)) {                                                             \
      std::ostringstream os_;                                                  \
      os_ << #cond << " | " << msg;                                            \
      test::fail(__FILE__, __LINE__, os_.str());                               \
    }                                                                          \
  } while (0)

#define CHECK_NEAR(a, b, tol)                                                  \
  do {                                                                         \
    const double a_ = (a), b_ = (b);                                           \
    if (!(std::fabs(a_ - b_) <= (tol))) {                                      \
      std::ostringstream os_;                                                  \
      os_.precision(17);                                                       \
      os_ << #a << " = " << a_ << ", expected " << b_;                         \
      test::fail(__FILE__, __LINE__, os_.str());                               \
    }                                                                          \
  } while (0)

#define CHECK_DIAG(expr, expected_code)                                        \
  do {                                                                         \
    std::string got_ = "no error";                                             \
    try {                                                                      \
      (void)(expr);                                                            \
    } catch (const bond::Diag& d_) {                                           \
      got_ = d_.code;                                                          \
    }                                                                          \
    if (got_ != (expected_code))                                               \
      test::fail(__FILE__, __LINE__, std::string(#expr) + " gave " + got_);    \
  } while (0)

inline bond::Date D(const char* s) { return bond::Date::parse(s); }

inline bond::Calendar weekends(std::vector<const char*> holidays = {}) {
  bond::Calendar c;
  c.id = "T";
  c.weekend[5] = c.weekend[6] = true;
  c.coverage_start = D("1990-01-01");
  c.coverage_end = D("2120-12-31");
  for (const char* h : holidays) c.holidays.push_back(D(h));
  return c;
}

inline bond::BondTerms terms(const char* issue, const char* maturity, double coupon,
                             int frequency = 2,
                             bond::DayCount dc = bond::DayCount::Thirty360E) {
  bond::BondTerms t;
  t.id = "T";
  t.currency = "INR";
  t.issue = D(issue);
  t.maturity = D(maturity);
  t.coupon_rate = coupon;
  t.frequency = frequency;
  t.day_count = dc;
  return t;
}

// Deterministic generator for property tests.
struct Rng {
  uint64_t state;
  uint64_t next() {
    uint64_t z = (state += 0x9E3779B97F4A7C15ULL);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31);
  }
  int range(int lo, int hi) {
    return lo + static_cast<int>(next() % static_cast<uint64_t>(hi - lo + 1));
  }
  double uniform(double lo, double hi) {
    return lo + (hi - lo) * static_cast<double>(next() >> 11) * 0x1.0p-53;
  }
};

// A flat or sloped continuously compounded curve with yearly pillars.
inline bond::Curve curve(const char* as_of, double rate, double slope = 0.0, int years = 80) {
  bond::Curve c;
  c.id = "C";
  c.currency = "INR";
  c.as_of = D(as_of);
  c.times = {0.0};
  c.log_df = {0.0};
  for (int y = 1; y <= years; ++y) {
    const bond::Date d = c.as_of.add_months(12 * y, false);
    const double t = c.time(d);
    c.times.push_back(t);
    c.log_df.push_back(-(rate + slope * t) * t);
    c.last_date = d;
  }
  return c;
}

}  // namespace test
