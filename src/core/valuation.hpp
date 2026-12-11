// Entitlement, accrued interest, yield and curve pricing, implied metrics and risk.
#pragma once
#include <string>
#include <vector>

#include "core/bond.hpp"
#include "core/curve.hpp"

namespace bond {

inline constexpr double kMinYieldRatio = -0.99;  // y >= -0.99 * frequency
inline constexpr double kMaxYield = 10.0;
inline constexpr double kMinSpread = -0.99;
inline constexpr double kMaxSpread = 10.0;

enum class FlowKind { Coupon, Principal };

enum class Eligibility { Eligible, PaidOnOrBeforeSettlement, ExCoupon };

const char* eligibility_name(Eligibility e);

struct Cashflow {
  FlowKind kind;
  const CouponPeriod* period = nullptr;  // coupons only
  Date contractual;
  Date payment;
  double amount = 0.0;  // per 100 original face
  Eligibility eligibility = Eligibility::Eligible;
  double yield_years = 0.0;  // eligible flows only
  bool eligible() const { return eligibility == Eligibility::Eligible; }
};

struct Settled {
  Date settlement;
  bool closed = false;
  double accrued = 0.0;
  int frequency = 2;
  std::vector<Cashflow> flows;  // every contractual flow, ordered by payment date
};

// Position of a date on the coupon grid, in quasi-coupon periods.
double grid_position(const Schedule& s, Date d);

// Throws SETTLEMENT_BEFORE_ISSUE. The result refers into `s`, which must outlive it.
Settled settle(const Schedule& s, Date settlement);

struct Risk {
  double macaulay_duration = 0;
  double modified_duration = 0;  // curve risk: effective duration
  double convexity = 0;
  double dv01 = 0;  // price fall per 100 face for +1bp
};

struct Valuation {
  double dirty = 0;
  double clean = 0;
  double accrued = 0;
  Risk risk;
  std::vector<double> flow_pv;        // aligned with Settled::flows (0 if not eligible)
  std::vector<double> flow_discount;  // discount factor to settlement (0 if not eligible)
  std::vector<double> flow_time;      // years used for discounting
};

Valuation value_from_yield(const Settled& s, double yield);
Valuation value_from_curve(const Settled& s, const Curve& curve, double z_spread);

struct Solve {
  std::string status = "OK";  // OK or the reason no inverse is available
  double value = 0;           // yield or spread
  double residual = 0;        // |reprice - target|, per 100 face
  int iterations = 0;
  bool ok() const { return status == "OK"; }
};

// Solves sum_i exp(log_coef[i] - x * exponent[i]) = target for x in [lo, hi].
Solve solve_exponential_sum(const std::vector<double>& log_coef, const std::vector<double>& exponent,
                            double target, double lo, double hi);

Solve implied_yield(const Settled& s, double dirty);
Solve implied_z_spread(const Settled& s, const Curve& curve, double dirty);

}  // namespace bond
