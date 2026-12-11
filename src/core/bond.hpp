// Contract terms and the dated schedule derived from them.
#pragma once
#include <optional>
#include <string>
#include <vector>

#include "core/calendar.hpp"
#include "core/date.hpp"
#include "core/daycount.hpp"

namespace bond {

enum class BondType { Fixed, Zero, Step, Amortizing };

const char* bond_type_name(BondType t);

struct Step {
  Date from;  // start of the first coupon period paying `rate`
  double rate;
};

struct Paydown {
  Date date;      // contractual coupon date
  double amount;  // in units of contract face
};

struct ExCoupon {
  int days = 0;
  bool business_days = false;
};

struct BondTerms {
  std::string id;
  BondType type = BondType::Fixed;
  std::string currency;
  double face = 100.0;
  Date issue;
  Date maturity;
  double coupon_rate = 0.0;
  int frequency = 2;  // coupons per year; for zero-coupon bonds, the yield compounding basis
  DayCount day_count = DayCount::Act365F;
  bool day_count_eom = false;
  std::string calendar_id;
  Roll coupon_roll = Roll::Unadjusted;
  Roll redemption_roll = Roll::Unadjusted;
  bool end_of_month = false;
  std::optional<Date> first_coupon_date;
  std::optional<Date> penultimate_coupon_date;
  std::vector<Step> steps;
  std::vector<Paydown> amortization;
  std::optional<ExCoupon> ex_coupon;
};

struct CouponPeriod {
  Date start;  // contractual (unadjusted) accrual dates
  Date end;
  Date payment;
  std::optional<Date> ex_start;
  double rate = 0.0;
  double outstanding = 0.0;  // per 100 original face
  double accrual_fraction = 0.0;
  double amount = 0.0;  // per 100 original face
  bool irregular = false;
};

struct PrincipalFlow {
  Date contractual;
  Date payment;
  double amount = 0.0;  // per 100 original face
};

struct Schedule {
  BondTerms terms;
  std::vector<Date> grid;  // quasi-coupon dates enclosing issue and maturity
  std::vector<CouponPeriod> coupons;
  std::vector<PrincipalFlow> principal;
  Date last_payment;

  ReferenceGrid reference() const { return ReferenceGrid{&grid, terms.frequency}; }
};

// Validates the terms against the calendar and builds all dated cash flows.
Schedule build_schedule(const BondTerms& terms, const Calendar& calendar);

}  // namespace bond
